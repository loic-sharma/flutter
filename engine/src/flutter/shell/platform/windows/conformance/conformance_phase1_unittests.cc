// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/testing/windows_test_config_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test_context.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {
namespace {

void PumpMessage() {
  ::MSG msg;
  if (::GetMessage(&msg, nullptr, 0, 0)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
}

class ConformancePhase1Test : public WindowsTest {};

}  // namespace

TEST_F(ConformancePhase1Test, CreateAndDestroyWithoutRun) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.InitializeEngine()};
  ASSERT_NE(engine, nullptr);

  EXPECT_NE(FlutterDesktopEngineGetMessenger(engine.get()), nullptr);
  EXPECT_NE(FlutterDesktopEngineGetTextureRegistrar(engine.get()), nullptr);
  EXPECT_NE(FlutterDesktopEngineGetPluginRegistrar(engine.get(), "test_plugin"),
            nullptr);

  EXPECT_TRUE(FlutterDesktopEngineDestroy(engine.release()));
}

TEST_F(ConformancePhase1Test,
       HeadlessEngineRunCustomAndConflictingEntrypoints) {
  auto& context = GetContext();
  {
    WindowsConfigBuilder builder(context);
    EnginePtr engine{builder.InitializeEngine()};
    ASSERT_NE(engine, nullptr);
    EXPECT_TRUE(FlutterDesktopEngineRun(engine.get(), "customEntrypoint"));

    FlutterDesktopPluginRegistrarRef registrar =
        FlutterDesktopEngineGetPluginRegistrar(engine.get(), "headless_plugin");
    EXPECT_EQ(FlutterDesktopPluginRegistrarGetView(registrar), nullptr);
    EXPECT_EQ(FlutterDesktopPluginRegistrarGetViewById(registrar, 0), nullptr);
  }

  {
    WindowsConfigBuilder builder(context);
    builder.SetDartEntrypoint("customEntrypoint");
    EnginePtr engine{builder.InitializeEngine()};
    ASSERT_NE(engine, nullptr);
    EXPECT_FALSE(
        FlutterDesktopEngineRun(engine.get(), "conflictingEntrypoint"));
  }
}

TEST_F(ConformancePhase1Test, EngineForIdMatchesActiveEngine) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("testEngineId");

  std::optional<int64_t> reported_engine_id;
  context.AddFfiNativeFunction(
      "NotifyEngineId", CREATE_FFI_LAMBDA([&](Dart_Handle argument) {
        if (!Dart_IsNull(argument)) {
          int64_t id = 0;
          ASSERT_FALSE(Dart_IsError(Dart_IntegerToInt64(argument, &id)));
          reported_engine_id = id;
        }
      }));

  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  while (!reported_engine_id.has_value()) {
    PumpMessage();
  }

  EXPECT_EQ(FlutterDesktopEngineForId(*reported_engine_id), engine.get());
}

TEST_F(ConformancePhase1Test, IsPlatformThreadChecksEngineAndRegistrar) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine.get(), "thread_plugin");
  ASSERT_NE(registrar, nullptr);

  EXPECT_TRUE(FlutterDesktopEngineIsPlatformThread(engine.get()));
  EXPECT_TRUE(FlutterDesktopPluginRegistrarIsPlatformThread(registrar));

  bool bg_engine_result = true;
  bool bg_registrar_result = true;
  std::thread background([&]() {
    bg_engine_result = FlutterDesktopEngineIsPlatformThread(engine.get());
    bg_registrar_result =
        FlutterDesktopPluginRegistrarIsPlatformThread(registrar);
  });
  background.join();

  EXPECT_FALSE(bg_engine_result);
  EXPECT_FALSE(bg_registrar_result);
}

TEST_F(ConformancePhase1Test, PostPlatformThreadTaskExecutionAndCancel) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);

  // 1. Normal execution from background thread and no cancel on shutdown.
  {
    EnginePtr engine{builder.RunHeadless()};
    ASSERT_NE(engine, nullptr);

    struct Captures {
      std::thread::id task_thread_id;
      bool executed = false;
      bool canceled = false;
    } captures;

    std::thread bg([&]() {
      FlutterDesktopEnginePostPlatformThreadTask(
          engine.get(),
          [](void* user_data) {
            auto* c = static_cast<Captures*>(user_data);
            c->task_thread_id = std::this_thread::get_id();
            c->executed = true;
          },
          [](void* user_data) {
            static_cast<Captures*>(user_data)->canceled = true;
          },
          &captures);
    });
    bg.join();

    while (!captures.executed) {
      PumpMessage();
    }
    engine.reset();

    EXPECT_EQ(captures.task_thread_id, std::this_thread::get_id());
    EXPECT_FALSE(captures.canceled);
  }

  // 2. Posted task discarded on shutdown fires on_cancel instead of callback.
  {
    EnginePtr engine{builder.RunHeadless()};
    ASSERT_NE(engine, nullptr);

    struct Captures {
      bool executed = false;
      bool canceled = false;
    } captures;

    FlutterDesktopEnginePostPlatformThreadTask(
        engine.get(),
        [](void* user_data) {
          static_cast<Captures*>(user_data)->executed = true;
        },
        [](void* user_data) {
          static_cast<Captures*>(user_data)->canceled = true;
        },
        &captures);

    engine.reset();

    EXPECT_FALSE(captures.executed);
    EXPECT_TRUE(captures.canceled);
  }

  // 3. Registrar PostPlatformThreadTask normal execution & cancel.
  {
    EnginePtr engine{builder.RunHeadless()};
    ASSERT_NE(engine, nullptr);
    FlutterDesktopPluginRegistrarRef registrar =
        FlutterDesktopEngineGetPluginRegistrar(engine.get(), "task_plugin");

    struct Captures {
      bool executed = false;
      bool canceled = false;
    } run_captures, cancel_captures;

    FlutterDesktopPluginRegistrarPostPlatformThreadTask(
        registrar,
        [](void* user_data) {
          static_cast<Captures*>(user_data)->executed = true;
        },
        [](void* user_data) {
          static_cast<Captures*>(user_data)->canceled = true;
        },
        &run_captures);

    while (!run_captures.executed) {
      PumpMessage();
    }

    FlutterDesktopPluginRegistrarPostPlatformThreadTask(
        registrar,
        [](void* user_data) {
          static_cast<Captures*>(user_data)->executed = true;
        },
        [](void* user_data) {
          static_cast<Captures*>(user_data)->canceled = true;
        },
        &cancel_captures);

    engine.reset();

    EXPECT_TRUE(run_captures.executed);
    EXPECT_FALSE(run_captures.canceled);
    EXPECT_FALSE(cancel_captures.executed);
    EXPECT_TRUE(cancel_captures.canceled);
  }
}

TEST_F(ConformancePhase1Test, SetNextFrameCallbackHeadlessRegistrationSmoke) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  bool first_called = false;
  bool second_called = false;
  FlutterDesktopEngineSetNextFrameCallback(
      engine.get(),
      [](void* user_data) { *static_cast<bool*>(user_data) = true; },
      &first_called);
  FlutterDesktopEngineSetNextFrameCallback(
      engine.get(),
      [](void* user_data) { *static_cast<bool*>(user_data) = true; },
      &second_called);

  EXPECT_FALSE(first_called);
  EXPECT_FALSE(second_called);
}

TEST_F(ConformancePhase1Test, ReloadSystemFontsAndProcessMessages) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopEngineReloadSystemFonts(engine.get());
  EXPECT_EQ(FlutterDesktopEngineProcessMessages(engine.get()),
            static_cast<uint64_t>(std::chrono::nanoseconds::max().count()));
}

TEST_F(ConformancePhase1Test, MessengerRefCountLockAvailabilityAndRoundTrip) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("hiPlatformChannels");

  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine.get(), "msg_plugin");
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine.get());
  ASSERT_NE(messenger, nullptr);
  EXPECT_EQ(messenger, FlutterDesktopPluginRegistrarGetMessenger(registrar));

  // AddRef keeps the messenger alive across engine destruction.
  EXPECT_EQ(FlutterDesktopMessengerAddRef(messenger), messenger);
  EXPECT_EQ(FlutterDesktopMessengerLock(messenger), messenger);
  EXPECT_TRUE(FlutterDesktopMessengerIsAvailable(messenger));
  FlutterDesktopMessengerUnlock(messenger);

  struct RoundTripState {
    bool got_hello_from_dart = false;
    bool got_bye_from_dart = false;
    bool got_reply_from_dart = false;
  } state;

  FlutterDesktopMessengerSetCallback(
      messenger, "hi",
      [](FlutterDesktopMessengerRef cb_messenger,
         const FlutterDesktopMessage* message, void* user_data) {
        auto* s = static_cast<RoundTripState*>(user_data);
        ASSERT_EQ(message->struct_size, sizeof(FlutterDesktopMessage));
        ASSERT_STREQ(message->channel, "hi");
        if (message->message_size == 5 &&
            std::memcmp(message->message, "hello", 5) == 0) {
          s->got_hello_from_dart = true;
          const uint8_t reply[] = {'b', 'y', 'e'};
          FlutterDesktopMessengerSendResponse(
              cb_messenger, message->response_handle, reply, sizeof(reply));
        } else if (message->message_size == 3 &&
                   std::memcmp(message->message, "bye", 3) == 0) {
          s->got_bye_from_dart = true;
          if (message->response_handle != nullptr) {
            FlutterDesktopMessengerSendResponse(
                cb_messenger, message->response_handle, nullptr, 0);
          }
        }
      },
      &state);

  const uint8_t hello[] = {'h', 'e', 'l', 'l', 'o'};
  EXPECT_TRUE(FlutterDesktopMessengerSendWithReply(
      messenger, "hi", hello, sizeof(hello),
      [](const uint8_t* data, size_t data_size, void* user_data) {
        auto* s = static_cast<RoundTripState*>(user_data);
        EXPECT_EQ(data_size, 5u);
        if (data_size == 5) {
          EXPECT_EQ(std::memcmp(data, "hello", 5), 0);
        }
        s->got_reply_from_dart = true;
      },
      &state));

  while (!state.got_hello_from_dart || !state.got_bye_from_dart ||
         !state.got_reply_from_dart) {
    PumpMessage();
  }

  // Also exercise fire-and-forget Send and callback unregistration.
  FlutterDesktopMessengerSetCallback(messenger, "hi", nullptr, nullptr);
  EXPECT_TRUE(
      FlutterDesktopMessengerSend(messenger, "hi", hello, sizeof(hello)));

  // Destroy engine and verify messenger becomes unavailable under lock.
  engine.reset();
  EXPECT_EQ(FlutterDesktopMessengerLock(messenger), messenger);
  EXPECT_FALSE(FlutterDesktopMessengerIsAvailable(messenger));
  FlutterDesktopMessengerUnlock(messenger);
  FlutterDesktopMessengerRelease(messenger);
}

namespace {
int g_destruction_callback_count = 0;
void OnPluginRegistrarDestroyedA(FlutterDesktopPluginRegistrarRef registrar) {
  ++g_destruction_callback_count;
}
void OnPluginRegistrarDestroyedB(FlutterDesktopPluginRegistrarRef registrar) {
  g_destruction_callback_count += 10;
}
}  // namespace

TEST_F(ConformancePhase1Test, PluginRegistrarSetDestructionHandlerFires) {
  g_destruction_callback_count = 0;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine.get(), "destruct_plugin");
  FlutterDesktopPluginRegistrarSetDestructionHandler(
      registrar, OnPluginRegistrarDestroyedA);
  FlutterDesktopPluginRegistrarSetDestructionHandler(
      registrar, OnPluginRegistrarDestroyedB);

  EXPECT_EQ(g_destruction_callback_count, 0);
  engine.reset();
  EXPECT_EQ(g_destruction_callback_count, 11);
}

}  // namespace testing
}  // namespace flutter
