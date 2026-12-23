// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/engine.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <vector>

#include "flutter/fml/log_settings.h"
#include "flutter/fml/logging.h"
#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/embedder/test_utils/proc_table_replacement.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/core/vsync_scheduler.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_window_surface.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "flutter/shell/platform/windows/testing/view_modifier.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
#include "flutter/shell/platform/windows/windowing/window_manager.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {
class EngineV2Test : public flutter::testing::WindowsTest {};
}  // namespace

TEST_F(EngineV2Test, RunHeadlessWithMockProcTable) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();

  EngineModifier modifier(engine.get());
  modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };

  ASSERT_TRUE(engine->Run());
  EXPECT_TRUE(engine->running());
  EXPECT_EQ(engine->view(kImplicitViewId), nullptr);
  EXPECT_EQ(engine->view(123), nullptr);
  EXPECT_EQ(Engine::FromId(reinterpret_cast<int64_t>(engine.get())),
            engine.get());
  EXPECT_EQ(Engine::FromId(0), nullptr);
}

TEST_F(EngineV2Test, SetNextFrameCallbackPostsToPlatformThread) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();

  VoidCallback captured_callback = nullptr;
  void* captured_user_data = nullptr;

  EngineModifier modifier(engine.get());
  modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
  modifier.embedder_api().SetNextFrameCallback =
      [](FLUTTER_API_SYMBOL(FlutterEngine) engine, VoidCallback callback,
         void* user_data) -> FlutterEngineResult { return kSuccess; };

  // Directly verify EmbedderBridge SetNextFrameCallback wiring via mock.
  static VoidCallback s_cb = nullptr;
  static void* s_ud = nullptr;
  modifier.embedder_api().SetNextFrameCallback =
      [](FLUTTER_API_SYMBOL(FlutterEngine) engine, VoidCallback callback,
         void* user_data) -> FlutterEngineResult {
    s_cb = callback;
    s_ud = user_data;
    return kSuccess;
  };
  modifier.embedder_api().Run =
      [](size_t version, const FlutterRendererConfig* config,
         const FlutterProjectArgs* args, void* user_data,
         FLUTTER_API_SYMBOL(FlutterEngine)* engine_out) -> FlutterEngineResult {
    *engine_out = reinterpret_cast<FLUTTER_API_SYMBOL(FlutterEngine)>(0x1);
    return kSuccess;
  };
  modifier.embedder_api().Shutdown = [](FLUTTER_API_SYMBOL(FlutterEngine)
                                            engine) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().NotifyDisplayUpdate =
      [](FLUTTER_API_SYMBOL(FlutterEngine), FlutterEngineDisplaysUpdateType,
         const FlutterEngineDisplay*,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().UpdateLocales =
      [](FLUTTER_API_SYMBOL(FlutterEngine), const FlutterLocale**,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().SendPlatformMessage =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterPlatformMessage*) -> FlutterEngineResult {
    return kSuccess;
  };

  ASSERT_TRUE(engine->Run());

  bool next_frame_called = false;
  engine->SetNextFrameCallback([&]() { next_frame_called = true; });
  ASSERT_NE(s_cb, nullptr);

  // Simulate raster thread invoking the embedder callback.
  s_cb(s_ud);
  EXPECT_FALSE(next_frame_called);

  ::MSG msg;
  while (!next_frame_called && ::GetMessage(&msg, nullptr, 0, 0)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
  EXPECT_TRUE(next_frame_called);
  (void)captured_callback;
  (void)captured_user_data;
}

TEST_F(EngineV2Test, ShutdownOrderKeepsMessengerAvailableForCallbacks) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();

  static std::vector<std::string> s_events;
  s_events.clear();

  EngineModifier modifier(engine.get());
  modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
  modifier.embedder_api().Run =
      [](size_t, const FlutterRendererConfig*, const FlutterProjectArgs*, void*,
         FLUTTER_API_SYMBOL(FlutterEngine)* engine_out) -> FlutterEngineResult {
    *engine_out = reinterpret_cast<FLUTTER_API_SYMBOL(FlutterEngine)>(0x1);
    return kSuccess;
  };
  modifier.embedder_api().Shutdown =
      [](FLUTTER_API_SYMBOL(FlutterEngine)) -> FlutterEngineResult {
    s_events.push_back("embedder_shutdown");
    return kSuccess;
  };
  modifier.embedder_api().NotifyDisplayUpdate =
      [](FLUTTER_API_SYMBOL(FlutterEngine), FlutterEngineDisplaysUpdateType,
         const FlutterEngineDisplay*,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().UpdateLocales =
      [](FLUTTER_API_SYMBOL(FlutterEngine), const FlutterLocale**,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().SendPlatformMessage =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterPlatformMessage*) -> FlutterEngineResult {
    return kSuccess;
  };

  ASSERT_TRUE(engine->Run());

  FlutterDesktopMessengerRef messenger = engine->messenger();
  FlutterDesktopMessengerAddRef(messenger);

  engine->AddPluginRegistrarDestructionCallback(
      [](FlutterDesktopPluginRegistrarRef registrar) {
        FlutterDesktopMessengerRef m =
            FlutterDesktopPluginRegistrarGetMessenger(registrar);
        if (FlutterDesktopMessengerIsAvailable(m)) {
          s_events.push_back("registrar_destroyed_messenger_available");
        }
      },
      engine->GetRegistrar());

  bool task_canceled = false;
  struct TaskGuard {
    explicit TaskGuard(bool* c) : canceled(c) {}
    bool* canceled;
    ~TaskGuard() {
      *canceled = true;
      s_events.push_back("task_canceled");
    }
  };
  auto guard = std::make_shared<TaskGuard>(&task_canceled);
  engine->task_runner()->PostTask([guard]() {});
  guard.reset();

  EXPECT_TRUE(engine->Stop());
  EXPECT_FALSE(FlutterDesktopMessengerIsAvailable(messenger));
  FlutterDesktopMessengerRelease(messenger);

  ASSERT_EQ(s_events.size(), 3u);
  EXPECT_EQ(s_events[0], "embedder_shutdown");
  EXPECT_EQ(s_events[1], "registrar_destroyed_messenger_available");
  EXPECT_EQ(s_events[2], "task_canceled");
  EXPECT_TRUE(task_canceled);
}

TEST(ViewRegistryTest, AllocateAndRegisterViews) {
  ViewRegistry registry;
  EXPECT_EQ(registry.AllocateViewId(/*allow_implicit_view=*/false), 1);
  EXPECT_EQ(registry.AllocateViewId(/*allow_implicit_view=*/false), 2);

  registry.SetNextViewId(kImplicitViewId);
  EXPECT_EQ(registry.AllocateViewId(/*allow_implicit_view=*/true),
            kImplicitViewId);

  auto* fake_view = reinterpret_cast<FlutterView*>(0x1234);
  registry.RegisterView(0, fake_view);
  EXPECT_EQ(registry.FindView(0), fake_view);
  EXPECT_TRUE(registry.WithViewShared(
      0, [&](FlutterView* view) { return view == fake_view; }));
  registry.UnregisterView(0);
  EXPECT_EQ(registry.FindView(0), nullptr);
}

TEST(VsyncSchedulerTest, ComputeNextFrameTimesAlignsToInterval) {
  auto proc_table = std::make_shared<WindowsProcTable>();
  VsyncScheduler scheduler(proc_table);
  scheduler.SetStartTime(std::chrono::nanoseconds(1000));
  scheduler.SetFrameIntervalOverride(std::chrono::nanoseconds(16000));

  auto [start, target] = scheduler.ComputeNextFrameTimes(5000);
  EXPECT_EQ(start, 17000);
  EXPECT_EQ(target, 33000);
}

#ifndef FLUTTER_RELEASE
TEST_F(EngineV2Test, MaxD3DFeatureLevelCapsANGLEDevice) {
  fml::ScopedSetLogSettings log_settings({.min_log_level = fml::kLogInfo});
  fml::testing::LogCapture log_capture;
  _putenv_s("FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL", "10_0");
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();
  _putenv_s("FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL", "");

  EXPECT_THAT(
      log_capture.str(),
      ::testing::HasSubstr("Capping ANGLE's D3D11 feature level to 10_0."));

  ASSERT_NE(engine->egl_manager(), nullptr);
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  ASSERT_TRUE(engine->egl_manager()->GetDevice(device.GetAddressOf()));
  EXPECT_EQ(device->GetFeatureLevel(), D3D_FEATURE_LEVEL_10_0);
}
#endif  // !FLUTTER_RELEASE

namespace {

void ConfigureHeadlessMockEngine(EngineModifier& modifier) {
  modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
  modifier.embedder_api().Run =
      [](size_t, const FlutterRendererConfig*, const FlutterProjectArgs*, void*,
         FLUTTER_API_SYMBOL(FlutterEngine)* engine_out) -> FlutterEngineResult {
    *engine_out = reinterpret_cast<FLUTTER_API_SYMBOL(FlutterEngine)>(0x1);
    return kSuccess;
  };
  modifier.embedder_api().Shutdown =
      [](FLUTTER_API_SYMBOL(FlutterEngine)) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().NotifyDisplayUpdate =
      [](FLUTTER_API_SYMBOL(FlutterEngine), FlutterEngineDisplaysUpdateType,
         const FlutterEngineDisplay*,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().UpdateLocales =
      [](FLUTTER_API_SYMBOL(FlutterEngine), const FlutterLocale**,
         size_t) -> FlutterEngineResult { return kSuccess; };
  modifier.embedder_api().SendPlatformMessage =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterPlatformMessage*) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().SendWindowMetricsEvent =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterWindowMetricsEvent*) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().RegisterExternalTexture =
      [](FLUTTER_API_SYMBOL(FlutterEngine), int64_t) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().UnregisterExternalTexture =
      [](FLUTTER_API_SYMBOL(FlutterEngine), int64_t) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().AddView =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterAddViewInfo* info) -> FlutterEngineResult {
    FlutterAddViewResult res = {};
    res.struct_size = sizeof(res);
    res.added = true;
    res.user_data = info->user_data;
    info->add_view_callback(&res);
    return kSuccess;
  };
  modifier.embedder_api().RemoveView =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         const FlutterRemoveViewInfo* info) -> FlutterEngineResult {
    FlutterRemoveViewResult res = {};
    res.struct_size = sizeof(res);
    res.removed = true;
    res.user_data = info->user_data;
    info->remove_view_callback(&res);
    return kSuccess;
  };
  modifier.embedder_api().PostRenderThreadTask =
      [](FLUTTER_API_SYMBOL(FlutterEngine), VoidCallback callback,
         void* user_data) -> FlutterEngineResult {
    callback(user_data);
    return kSuccess;
  };
  modifier.embedder_api().UpdateAccessibilityFeatures =
      [](FLUTTER_API_SYMBOL(FlutterEngine),
         FlutterAccessibilityFeature) -> FlutterEngineResult {
    return kSuccess;
  };
  modifier.embedder_api().UpdateSemanticsEnabled =
      [](FLUTTER_API_SYMBOL(FlutterEngine), bool) -> FlutterEngineResult {
    return kSuccess;
  };
}

}  // namespace

TEST_F(EngineV2Test, StopShutdownRacesAndRegistrarCleanup) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();
  EngineModifier modifier(engine.get());
  ConfigureHeadlessMockEngine(modifier);
  ASSERT_TRUE(engine->Run());

  FlutterDesktopEngineRef engine_ref =
      reinterpret_cast<FlutterDesktopEngineRef>(engine.get());
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine_ref);
  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine_ref, "race_plugin");
  FlutterDesktopTextureRegistrarRef tex_registrar =
      FlutterDesktopEngineGetTextureRegistrar(engine_ref);
  FlutterDesktopMessengerAddRef(messenger);

  // Register a messenger callback and an external texture.
  FlutterDesktopMessengerSetCallback(
      messenger, "test/shutdown_race",
      [](FlutterDesktopMessengerRef, const FlutterDesktopMessage*, void*) {},
      nullptr);

  FlutterDesktopTextureInfo tex_info = {};
  tex_info.type = kFlutterDesktopPixelBufferTexture;
  tex_info.pixel_buffer_config.callback =
      [](size_t, size_t, void*) -> const FlutterDesktopPixelBuffer* {
    return nullptr;
  };
  int64_t texture_id = FlutterDesktopTextureRegistrarRegisterExternalTexture(
      tex_registrar, &tex_info);
  ASSERT_NE(texture_id, -1);

  // Create a HostWindow so Stop() tears it down while messenger_ is live.
  struct State {
    FlutterDesktopEngineRef engine_ref = nullptr;
    FlutterDesktopMessengerRef messenger = nullptr;
    FlutterDesktopTextureRegistrarRef tex_registrar = nullptr;
    int64_t texture_id = -1;
    std::thread::id platform_thread_id;
    bool wm_destroy_messenger_live = false;
    bool registrar_unregistered_callback = false;
    bool texture_unregistered_callback = false;
    bool pending_task_executed = false;
    bool pending_task_canceled_on_platform = false;
    bool nested_cancel_called = false;
  };
  static State s_state;
  s_state = State{};
  s_state.engine_ref = engine_ref;
  s_state.messenger = messenger;
  s_state.tex_registrar = tex_registrar;
  s_state.texture_id = texture_id;
  s_state.platform_thread_id = std::this_thread::get_id();

  flutter::WindowingInitRequest init_req{
      .on_message =
          [](flutter::WindowsMessage* message) {
            if (message->message == WM_DESTROY) {
              s_state.wm_destroy_messenger_live =
                  FlutterDesktopMessengerIsAvailable(s_state.messenger);
            }
          },
  };
  InternalFlutterWindows_WindowManager_Initialize(
      reinterpret_cast<int64_t>(engine.get()), &init_req);
  flutter::RegularWindowCreationRequest reg_req{
      .preferred_size = {.has_preferred_view_size = true,
                         .preferred_view_width = 320,
                         .preferred_view_height = 240},
      .preferred_constraints = {.has_view_constraints = false},
      .title = L"ShutdownRaceWindow",
      .sized_to_content = false,
      .resizable = true,
  };
  ASSERT_GE(InternalFlutterWindows_WindowManager_CreateRegularWindow(
                reinterpret_cast<int64_t>(engine.get()), &reg_req),
            1);

  // During OnPluginRegistrarDestroyed:
  // 1) messenger_ must still be live so SetCallback(..., nullptr, nullptr)
  // works. 2) UnregisterTexture during teardown must invoke its completion
  // callback.
  FlutterDesktopPluginRegistrarSetDestructionHandler(
      registrar, [](FlutterDesktopPluginRegistrarRef) {
        if (FlutterDesktopMessengerIsAvailable(s_state.messenger)) {
          FlutterDesktopMessengerSetCallback(
              s_state.messenger, "test/shutdown_race", nullptr, nullptr);
          s_state.registrar_unregistered_callback = true;
        }
        FlutterDesktopTextureRegistrarUnregisterExternalTexture(
            s_state.tex_registrar, s_state.texture_id,
            [](void*) { s_state.texture_unregistered_callback = true; },
            nullptr);
      });

  // Pending PostPlatformThreadTask must run on_cancel on platform thread
  // without deadlocking even if on_cancel posts another task.
  FlutterDesktopEnginePostPlatformThreadTask(
      engine_ref, [](void*) { s_state.pending_task_executed = true; },
      [](void*) {
        s_state.pending_task_canceled_on_platform =
            (std::this_thread::get_id() == s_state.platform_thread_id);
        FlutterDesktopEnginePostPlatformThreadTask(
            s_state.engine_ref, [](void*) {},
            [](void*) { s_state.nested_cancel_called = true; }, nullptr);
      },
      nullptr);

  EXPECT_TRUE(engine->Stop());

  EXPECT_TRUE(s_state.wm_destroy_messenger_live);
  EXPECT_TRUE(s_state.registrar_unregistered_callback);
  EXPECT_TRUE(s_state.texture_unregistered_callback);
  EXPECT_FALSE(s_state.pending_task_executed);
  EXPECT_TRUE(s_state.pending_task_canceled_on_platform);
  EXPECT_TRUE(s_state.nested_cancel_called);
  EXPECT_FALSE(FlutterDesktopMessengerIsAvailable(messenger));

  FlutterDesktopMessengerRelease(messenger);
  engine.reset();
}

TEST_F(EngineV2Test, DestroyWithoutRunCancelsTasksAndFiresDestructionCallback) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();
  FlutterDesktopEngineRef engine_ref =
      reinterpret_cast<FlutterDesktopEngineRef>(engine.get());
  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine_ref, "unstarted_plugin");

  static bool destroyed_cb = false;
  static bool canceled_cb = false;
  static bool executed_cb = false;
  destroyed_cb = false;
  canceled_cb = false;
  executed_cb = false;

  FlutterDesktopPluginRegistrarSetDestructionHandler(
      registrar, [](FlutterDesktopPluginRegistrarRef) { destroyed_cb = true; });
  FlutterDesktopEnginePostPlatformThreadTask(
      engine_ref, [](void*) { executed_cb = true; },
      [](void*) { canceled_cb = true; }, nullptr);

  EXPECT_TRUE(FlutterDesktopEngineDestroy(
      reinterpret_cast<FlutterDesktopEngineRef>(engine.release())));
  EXPECT_TRUE(destroyed_cb);
  EXPECT_TRUE(canceled_cb);
  EXPECT_FALSE(executed_cb);
}

TEST_F(EngineV2Test,
       StopRemovesRemainingNonImplicitViewsAndDestroysSurfacesAfterShutdown) {
  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<Engine> engine = builder.Build();
  EngineModifier modifier(engine.get());
  ConfigureHeadlessMockEngine(modifier);

  std::vector<std::string> events;
  std::vector<FlutterViewId> removed_views;
  modifier.SetEGLManager(
      std::make_unique<::testing::NiceMock<egl::MockManager>>());
  modifier.embedder_api().RemoveView = MOCK_ENGINE_PROC(
      RemoveView,
      ([&events, &removed_views](auto, const FlutterRemoveViewInfo* info) {
        events.push_back("remove_view");
        removed_views.push_back(info->view_id);
        FlutterRemoveViewResult res = {};
        res.struct_size = sizeof(res);
        res.removed = true;
        res.user_data = info->user_data;
        info->remove_view_callback(&res);
        return kSuccess;
      }));
  modifier.embedder_api().Shutdown =
      MOCK_ENGINE_PROC(Shutdown, ([&events](auto) {
                         events.push_back("shutdown");
                         return kSuccess;
                       }));
  modifier.embedder_api().SetNextFrameCallback =
      MOCK_ENGINE_PROC(SetNextFrameCallback,
                       ([](auto, VoidCallback, void*) { return kSuccess; }));

  ASSERT_TRUE(engine->Run());

  // Repeated SetNextFrameCallback calls must not leak when never fired.
  engine->SetNextFrameCallback([]() {});
  engine->SetNextFrameCallback([]() {});

  auto implicit_surface = std::make_unique<egl::MockWindowSurface>();
  auto child_surface = std::make_unique<egl::MockWindowSurface>();
  EXPECT_CALL(*implicit_surface, Destroy()).WillOnce([&events]() {
    events.push_back("destroy_implicit_surface");
    return true;
  });
  EXPECT_CALL(*child_surface, Destroy()).WillOnce([&events]() {
    events.push_back("destroy_child_surface");
    return true;
  });

  {
    FlutterView implicit_view(
        kImplicitViewId, engine.get(),
        std::make_unique<::testing::NiceMock<MockWindow>>());
    FlutterView child_view(1, engine.get(),
                           std::make_unique<::testing::NiceMock<MockWindow>>());
    ViewModifier(&implicit_view).SetSurface(std::move(implicit_surface));
    ViewModifier(&child_view).SetSurface(std::move(child_surface));

    engine->view_registry()->RegisterView(kImplicitViewId, &implicit_view);
    engine->view_registry()->RegisterView(1, &child_view);

    EXPECT_TRUE(engine->Stop());

    ASSERT_EQ(removed_views.size(), 1u);
    EXPECT_EQ(removed_views[0], 1);
    EXPECT_EQ(engine->view(1), nullptr);

    auto it_remove = std::find(events.begin(), events.end(), "remove_view");
    auto it_shutdown = std::find(events.begin(), events.end(), "shutdown");
    auto it_implicit_destroy =
        std::find(events.begin(), events.end(), "destroy_implicit_surface");
    auto it_child_destroy =
        std::find(events.begin(), events.end(), "destroy_child_surface");
    ASSERT_NE(it_remove, events.end());
    ASSERT_NE(it_shutdown, events.end());
    ASSERT_NE(it_implicit_destroy, events.end());
    ASSERT_NE(it_child_destroy, events.end());
    EXPECT_LT(it_remove, it_shutdown);
    EXPECT_LT(it_shutdown, it_implicit_destroy);
    EXPECT_LT(it_shutdown, it_child_destroy);

    engine->view_registry()->UnregisterViewIfPresent(kImplicitViewId);
  }
  engine.reset();
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
