// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "flutter/shell/platform/common/public/flutter_messenger.h"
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
  if (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
    return;
  }
  ::MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
  while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
}

void DrainPendingMessages() {
  ::MSG msg;
  while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
}

std::string DartStringToUtf8(Dart_Handle handle) {
  const char* str = nullptr;
  Dart_Handle result = Dart_StringToCString(handle, &str);
  if (Dart_IsError(result) || str == nullptr) {
    return "";
  }
  return std::string(str);
}

struct InputHarnessState {
  std::mutex mutex;
  std::atomic<bool> ready{false};
  std::vector<std::string> signals;

  void RegisterNativeCallbacks(WindowsTestContext& context) {
    context.AddFfiNativeFunction("Signal",
                                 CREATE_FFI_LAMBDA([&]() { ready = true; }));
    context.AddFfiNativeFunction("SignalStringValue",
                                 CREATE_FFI_LAMBDA([&](Dart_Handle handle) {
                                   ASSERT_FALSE(Dart_IsError(handle));
                                   std::scoped_lock lock{mutex};
                                   signals.push_back(DartStringToUtf8(handle));
                                 }));
  }

  void WaitUntilReady() {
    while (!ready.load()) {
      PumpMessage();
    }
  }

  std::string WaitForSignalWithPrefix(const std::string& prefix) {
    while (true) {
      {
        std::scoped_lock lock{mutex};
        for (auto it = signals.begin(); it != signals.end(); ++it) {
          if (it->rfind(prefix, 0) == 0) {
            std::string payload = it->substr(prefix.size());
            signals.erase(it);
            return payload;
          }
        }
      }
      PumpMessage();
    }
  }
};

void SendHarnessCommand(FlutterDesktopMessengerRef messenger,
                        const std::string& command) {
  ASSERT_TRUE(FlutterDesktopMessengerSend(
      messenger, "flutter/unittest",
      reinterpret_cast<const uint8_t*>(command.data()), command.size()));
}

class ConformancePhase3Test : public WindowsTest {};

}  // namespace

TEST_F(ConformancePhase3Test, SyntheticMouseAndSetCursorMessages) {
  InputHarnessState harness;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("conformanceInputChannelHarness");
  harness.RegisterNativeCallbacks(context);

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);
  harness.WaitUntilReady();

  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  ASSERT_NE(view, nullptr);
  HWND hwnd = FlutterDesktopViewGetHWND(view);
  ASSERT_NE(hwnd, nullptr);
  FlutterDesktopMessengerRef messenger = FlutterDesktopEngineGetMessenger(
      FlutterDesktopViewControllerGetEngine(controller.get()));
  ASSERT_NE(messenger, nullptr);

  // Set baseline thread cursor to IDC_ARROW, then activate "click" (IDC_HAND)
  // via flutter/mousecursor and verify both the success reply and WM_SETCURSOR.
  HCURSOR arrow_cursor = ::LoadCursor(nullptr, IDC_ARROW);
  HCURSOR hand_cursor = ::LoadCursor(nullptr, IDC_HAND);
  HCURSOR initial_cursor = nullptr;
  if (arrow_cursor != nullptr) {
    ::SetCursor(arrow_cursor);
    initial_cursor = ::GetCursor();
  }

  SendHarnessCommand(messenger, "activateSystemCursor");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("cursor:"), "ok");
  if (initial_cursor != nullptr && hand_cursor != nullptr) {
    EXPECT_EQ(::GetCursor(), hand_cursor);
  }

  // WM_SETCURSOR in client area must return TRUE so DefWindowProc does not
  // overwrite Flutter's cursor; non-client hit tests fall through.
  EXPECT_EQ(::SendMessage(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd),
                          MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)),
            TRUE);
  if (initial_cursor != nullptr && hand_cursor != nullptr) {
    EXPECT_EQ(::GetCursor(), hand_cursor);
  }
  EXPECT_EQ(::SendMessage(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(hwnd),
                          MAKELPARAM(HTCAPTION, WM_MOUSEMOVE)),
            0);

  // Missing "kind" argument must return an error envelope.
  SendHarnessCommand(messenger, "activateSystemCursorMissingKind");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("cursor_err:"), "ok");

  // Hover move, mid-drag move without capture, button down/up, and mouse leave.
  EXPECT_EQ(::SendMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 20)), 0);
  EXPECT_EQ(::SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(15, 25)),
            0);
  EXPECT_EQ(::SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(20, 30)),
            0);
  EXPECT_EQ(::SendMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(25, 35)),
            0);
  EXPECT_EQ(::SendMessage(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(25, 35)), 0);
  EXPECT_EQ(::SendMessage(hwnd, WM_MOUSELEAVE, 0, 0), 0);

  DrainPendingMessages();
}

TEST_F(ConformancePhase3Test, SyntheticKeyboardAndCharMessages) {
  InputHarnessState harness;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("conformanceInputChannelHarness");
  harness.RegisterNativeCallbacks(context);

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);
  harness.WaitUntilReady();

  HWND hwnd = FlutterDesktopViewGetHWND(
      FlutterDesktopViewControllerGetView(controller.get()));
  ASSERT_NE(hwnd, nullptr);
  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine);
  ASSERT_NE(messenger, nullptr);

  // VK_PACKET must be ignored (falls through to DefWindowProc -> 0).
  EXPECT_EQ(::SendMessage(hwnd, WM_KEYDOWN, VK_PACKET, 1), 0);

  // Normal key down/up must emit flutter/keyevent messages and update
  // flutter/keyboard getKeyboardState for physical/logical key 'A'.
  constexpr LPARAM kKeyDownLParam = 1 | (0x1E << 16);
  constexpr LPARAM kKeyUpLParam = 1 | (0x1E << 16) | (1 << 30) | (1 << 31);
  EXPECT_EQ(::SendMessage(hwnd, WM_KEYDOWN, 'A', kKeyDownLParam), 0);

  std::string keydown_event = harness.WaitForSignalWithPrefix("keyevent:");
  EXPECT_NE(keydown_event.find("\"keyCode\":65"), std::string::npos);
  EXPECT_NE(keydown_event.find("\"scanCode\":30"), std::string::npos);
  EXPECT_NE(keydown_event.find("\"keymap\":\"windows\""), std::string::npos);
  EXPECT_NE(keydown_event.find("\"type\":\"keydown\""), std::string::npos);

  SendHarnessCommand(messenger, "getKeyboardState");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("kbd:"), "hasA=true");

  EXPECT_EQ(::SendMessage(hwnd, WM_KEYUP, 'A', kKeyUpLParam), 0);
  std::string keyup_event = harness.WaitForSignalWithPrefix("keyevent:");
  EXPECT_NE(keyup_event.find("\"keyCode\":65"), std::string::npos);
  EXPECT_NE(keyup_event.find("\"type\":\"keyup\""), std::string::npos);

  SendHarnessCommand(messenger, "getKeyboardState");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("kbd:"), "hasA=false");

  // Activate a TextInput client and verify WM_CHAR produces updateEditingState
  // and unhandled VK_RETURN produces performAction.
  SendHarnessCommand(messenger, "setTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_ready"), "");

  EXPECT_EQ(::SendMessage(hwnd, WM_CHAR, 'a', kKeyDownLParam), 0);
  std::string editing_msg = harness.WaitForSignalWithPrefix("textinput:");
  EXPECT_NE(editing_msg.find("TextInputClient.updateEditingState"),
            std::string::npos);
  EXPECT_NE(editing_msg.find("\"text\":\"a\""), std::string::npos);

  constexpr LPARAM kReturnDownLParam = 1 | (0x1C << 16);
  EXPECT_EQ(::SendMessage(hwnd, WM_KEYDOWN, VK_RETURN, kReturnDownLParam), 0);
  std::string return_event = harness.WaitForSignalWithPrefix("keyevent:");
  EXPECT_NE(return_event.find("\"keyCode\":13"), std::string::npos);
  std::string action_msg = harness.WaitForSignalWithPrefix("textinput:");
  EXPECT_NE(action_msg.find("TextInputClient.performAction"),
            std::string::npos);
  EXPECT_NE(action_msg.find("\"TextInputAction.done\""), std::string::npos);

  SendHarnessCommand(messenger, "clearTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_cleared"), "");
  DrainPendingMessages();
}

TEST_F(ConformancePhase3Test, SyntheticImeCompositionMessages) {
  InputHarnessState harness;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("conformanceInputChannelHarness");
  harness.RegisterNativeCallbacks(context);

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);
  harness.WaitUntilReady();

  HWND hwnd = FlutterDesktopViewGetHWND(
      FlutterDesktopViewControllerGetView(controller.get()));
  ASSERT_NE(hwnd, nullptr);
  FlutterDesktopMessengerRef messenger = FlutterDesktopEngineGetMessenger(
      FlutterDesktopViewControllerGetEngine(controller.get()));
  ASSERT_NE(messenger, nullptr);

  SendHarnessCommand(messenger, "setTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_ready"), "");

  ::SendMessage(hwnd, WM_SETFOCUS, 0, 0);
  ::SendMessage(hwnd, WM_IME_SETCONTEXT, TRUE, ISC_SHOWUIALL);
  EXPECT_EQ(::SendMessage(hwnd, WM_IME_STARTCOMPOSITION, 0, 0), TRUE);
  std::string begin_msg = harness.WaitForSignalWithPrefix("textinput:");
  EXPECT_NE(begin_msg.find("TextInputClient.updateEditingState"),
            std::string::npos);

  EXPECT_EQ(::SendMessage(hwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR), TRUE);
  EXPECT_EQ(::SendMessage(hwnd, WM_IME_COMPOSITION, 0, GCS_RESULTSTR), TRUE);
  EXPECT_EQ(::SendMessage(hwnd, WM_IME_ENDCOMPOSITION, 0, 0), TRUE);
  std::string end_msg;
  while (true) {
    end_msg = harness.WaitForSignalWithPrefix("textinput:");
    if (end_msg.find("\"composingBase\":-1") != std::string::npos) {
      break;
    }
  }
  EXPECT_NE(end_msg.find("TextInputClient.updateEditingState"),
            std::string::npos);
  EXPECT_NE(end_msg.find("\"composingBase\":-1"), std::string::npos);

  ::SendMessage(hwnd, WM_KILLFOCUS, 0, 0);
  SendHarnessCommand(messenger, "clearTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_cleared"), "");
  DrainPendingMessages();
}

TEST_F(ConformancePhase3Test, KeyboardChannelGetKeyboardStateRoundTrip) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("sendGetKeyboardState");

  std::atomic<bool> done = false;
  std::string result_value;
  context.AddFfiNativeFunction("SignalStringValue",
                               CREATE_FFI_LAMBDA([&](Dart_Handle handle) {
                                 ASSERT_FALSE(Dart_IsError(handle));
                                 result_value = DartStringToUtf8(handle);
                                 done = true;
                               }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  while (!done) {
    PumpMessage();
  }
  EXPECT_EQ(result_value, "Success");
}

TEST_F(ConformancePhase3Test,
       KeyEventTextInputAndMouseCursorChannelsAvailableOnMessenger) {
  InputHarnessState harness;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("conformanceInputChannelHarness");
  harness.RegisterNativeCallbacks(context);

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);
  harness.WaitUntilReady();

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine);
  ASSERT_NE(messenger, nullptr);
  EXPECT_TRUE(FlutterDesktopMessengerIsAvailable(messenger));

  // Verify E->D delivery reaches Dart listeners on flutter/keyevent and
  // flutter/textinput, and D->E round-trips succeed on flutter/mousecursor,
  // flutter/keyboard, and flutter/textinput.
  const char keyevent_json[] =
      "{\"keyCode\":65,\"scanCode\":30,\"characterCodePoint\":97,"
      "\"keymap\":\"windows\",\"modifiers\":0,\"type\":\"keydown\"}";
  EXPECT_TRUE(FlutterDesktopMessengerSend(
      messenger, "flutter/keyevent",
      reinterpret_cast<const uint8_t*>(keyevent_json),
      sizeof(keyevent_json) - 1));
  EXPECT_NE(harness.WaitForSignalWithPrefix("keyevent:").find("\"keyCode\":65"),
            std::string::npos);

  const char textinput_json[] =
      "{\"method\":\"TextInputClient.performAction\","
      "\"args\":[1,\"TextInputAction.done\"]}";
  EXPECT_TRUE(FlutterDesktopMessengerSend(
      messenger, "flutter/textinput",
      reinterpret_cast<const uint8_t*>(textinput_json),
      sizeof(textinput_json) - 1));
  EXPECT_NE(harness.WaitForSignalWithPrefix("textinput:")
                .find("\"TextInputAction.done\""),
            std::string::npos);

  SendHarnessCommand(messenger, "activateSystemCursor");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("cursor:"), "ok");

  SendHarnessCommand(messenger, "getKeyboardState");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("kbd:"), "hasA=false");

  SendHarnessCommand(messenger, "setTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_ready"), "");

  SendHarnessCommand(messenger, "clearTextInputClient");
  EXPECT_EQ(harness.WaitForSignalWithPrefix("textinput_cleared"), "");
  DrainPendingMessages();
}

}  // namespace testing
}  // namespace flutter
