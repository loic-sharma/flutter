// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstring>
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
  if (::GetMessage(&msg, nullptr, 0, 0)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
}

void FlushPlatformTasks(FlutterDesktopEngineRef engine, int turns = 3) {
  for (int i = 0; i < turns; ++i) {
    bool done = false;
    FlutterDesktopEnginePostPlatformThreadTask(
        engine, [](void* user_data) { *static_cast<bool*>(user_data) = true; },
        nullptr, &done);
    while (!done) {
      PumpMessage();
    }
  }
}

struct DelegateRecord {
  int call_count = 0;
  HWND last_hwnd = nullptr;
  UINT last_msg = 0;
  WPARAM last_wparam = 0;
  LPARAM last_lparam = 0;
  bool should_handle = false;
  LRESULT return_value = 0;
};

bool WindowProcDelegateA(HWND hwnd,
                         UINT message,
                         WPARAM wparam,
                         LPARAM lparam,
                         void* user_data,
                         LRESULT* result) {
  auto* rec = static_cast<DelegateRecord*>(user_data);
  ++rec->call_count;
  rec->last_hwnd = hwnd;
  rec->last_msg = message;
  rec->last_wparam = wparam;
  rec->last_lparam = lparam;
  if (rec->should_handle) {
    *result = rec->return_value;
    return true;
  }
  return false;
}

bool WindowProcDelegateB(HWND hwnd,
                         UINT message,
                         WPARAM wparam,
                         LPARAM lparam,
                         void* user_data,
                         LRESULT* result) {
  return WindowProcDelegateA(hwnd, message, wparam, lparam, user_data, result);
}

class ConformancePhase4Test : public WindowsTest {};

}  // namespace

TEST_F(ConformancePhase4Test, TopLevelWindowProcDelegatesAndUnregister) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine, "wndproc_plugin");

  DelegateRecord rec_a;
  rec_a.should_handle = false;
  DelegateRecord rec_b;
  rec_b.should_handle = true;
  rec_b.return_value = 4242;

  FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate(
      registrar, WindowProcDelegateA, &rec_a);
  FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate(
      registrar, WindowProcDelegateB, &rec_b);

  HWND view_hwnd = FlutterDesktopViewGetHWND(
      FlutterDesktopViewControllerGetView(controller.get()));
  ASSERT_NE(view_hwnd, nullptr);
  LRESULT result = 999;
  constexpr UINT kCustomMsg = WM_APP + 7;

  // Delegate A passes through, Delegate B handles and sets *result.
  EXPECT_TRUE(FlutterDesktopViewControllerHandleTopLevelWindowProc(
      controller.get(), view_hwnd, kCustomMsg, 11, 22, &result));
  EXPECT_EQ(rec_a.call_count, 1);
  EXPECT_EQ(rec_b.call_count, 1);
  EXPECT_EQ(rec_a.last_hwnd, view_hwnd);
  EXPECT_EQ(rec_a.last_msg, kCustomMsg);
  EXPECT_EQ(rec_a.last_wparam, 11u);
  EXPECT_EQ(rec_a.last_lparam, 22);
  EXPECT_EQ(result, 4242);

  // Re-registering Delegate A replaces its user_data and moves it to the end
  // of the delegate list (after B). When B no longer handles, replacement A
  // handles.
  rec_b.should_handle = false;
  DelegateRecord rec_a_replacement;
  rec_a_replacement.should_handle = true;
  rec_a_replacement.return_value = 7777;
  FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate(
      registrar, WindowProcDelegateA, &rec_a_replacement);

  result = 0;
  EXPECT_TRUE(FlutterDesktopViewControllerHandleTopLevelWindowProc(
      controller.get(), view_hwnd, kCustomMsg + 1, 33, 44, &result));
  EXPECT_EQ(rec_a.call_count, 1);
  EXPECT_EQ(rec_a_replacement.call_count, 1);
  EXPECT_EQ(rec_b.call_count, 2);
  EXPECT_EQ(result, 7777);

  // Unregister both; HandleTopLevelWindowProc returns false and leaves result.
  FlutterDesktopPluginRegistrarUnregisterTopLevelWindowProcDelegate(
      registrar, WindowProcDelegateA);
  FlutterDesktopPluginRegistrarUnregisterTopLevelWindowProcDelegate(
      registrar, WindowProcDelegateB);

  result = 555;
  EXPECT_FALSE(FlutterDesktopViewControllerHandleTopLevelWindowProc(
      controller.get(), view_hwnd, kCustomMsg + 2, 0, 0, &result));
  EXPECT_EQ(result, 555);
}

TEST_F(ConformancePhase4Test, ExternalWindowMessagesDriveLifecycleStates) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("enableLifecycleToFrom");

  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine.get());
  ASSERT_NE(messenger, nullptr);

  std::vector<std::string> states;
  FlutterDesktopMessengerSetCallback(
      messenger, "flutter/unittest",
      [](FlutterDesktopMessengerRef cb_messenger,
         const FlutterDesktopMessage* message, void* user_data) {
        auto* list = static_cast<std::vector<std::string>*>(user_data);
        list->emplace_back(reinterpret_cast<const char*>(message->message),
                           message->message_size);
        if (message->response_handle != nullptr) {
          FlutterDesktopMessengerSendResponse(
              cb_messenger, message->response_handle, nullptr, 0);
        }
      },
      &states);

  // Allow Dart's enableLifecycleToFrom to send System.initializationComplete
  // and register its flutter/lifecycle listener.
  FlushPlatformTasks(engine.get(), 4);

  HWND ext_hwnd = reinterpret_cast<HWND>(0xCAFE);
  LRESULT lresult = 0;

  // Show -> inactive.
  EXPECT_FALSE(FlutterDesktopEngineProcessExternalWindowMessage(
      engine.get(), ext_hwnd, WM_SHOWWINDOW, TRUE, 0, &lresult));
  while (states.size() < 1) {
    PumpMessage();
  }
  EXPECT_EQ(states.back(), "AppLifecycleState.inactive");

  // Focus -> resumed.
  EXPECT_FALSE(FlutterDesktopEngineProcessExternalWindowMessage(
      engine.get(), ext_hwnd, WM_SETFOCUS, 0, 0, &lresult));
  while (states.size() < 2) {
    PumpMessage();
  }
  EXPECT_EQ(states.back(), "AppLifecycleState.resumed");

  // Minimize -> hidden.
  EXPECT_FALSE(FlutterDesktopEngineProcessExternalWindowMessage(
      engine.get(), ext_hwnd, WM_SIZE, SIZE_MINIMIZED, 0, &lresult));
  while (states.size() < 3) {
    PumpMessage();
  }
  EXPECT_EQ(states.back(), "AppLifecycleState.hidden");

  // Restore -> inactive.
  EXPECT_FALSE(FlutterDesktopEngineProcessExternalWindowMessage(
      engine.get(), ext_hwnd, WM_SIZE, SIZE_RESTORED, 0, &lresult));
  while (states.size() < 4) {
    PumpMessage();
  }
  EXPECT_EQ(states.back(), "AppLifecycleState.inactive");

  // Hide -> hidden.
  EXPECT_FALSE(FlutterDesktopEngineProcessExternalWindowMessage(
      engine.get(), ext_hwnd, WM_SHOWWINDOW, FALSE, 0, &lresult));
  while (states.size() < 5) {
    PumpMessage();
  }
  EXPECT_EQ(states.back(), "AppLifecycleState.hidden");

  FlutterDesktopMessengerSetCallback(messenger, "flutter/unittest", nullptr,
                                     nullptr);
}

TEST_F(ConformancePhase4Test, PlatformAppExitAndSettingsMessages) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("exitTestExit");

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  HWND view_hwnd = FlutterDesktopViewGetHWND(view);
  ASSERT_NE(view_hwnd, nullptr);

  // Trigger settings update path via WM_THEMECHANGED.
  ::SendMessage(view_hwnd, WM_THEMECHANGED, 0, 0);
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine);
  const char settings_json[] =
      "{\"alwaysUse24HourFormat\":false,\"textScaleFactor\":1.0,"
      "\"platformBrightness\":\"light\"}";
  EXPECT_TRUE(FlutterDesktopMessengerSend(
      messenger, "flutter/settings",
      reinterpret_cast<const uint8_t*>(settings_json),
      sizeof(settings_json) - 1));

  // Wait for Dart's exitTestExit to register its flutter/platform listener.
  FlushPlatformTasks(engine, 4);

  // Create a dummy top-level window whose WndProc forwards to
  // HandleTopLevelWindowProc so the synthesized second WM_CLOSE is observed.
  struct TopWindowState {
    FlutterDesktopViewControllerRef controller = nullptr;
    bool second_close_seen = false;
  } top_state{controller.get(), false};

  WNDCLASSW wc = {};
  wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wparam,
                      LPARAM lparam) -> LRESULT {
    auto* state = reinterpret_cast<TopWindowState*>(
        ::GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
      ::SetWindowLongPtr(hwnd, GWLP_USERDATA,
                         reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if (state != nullptr && state->controller != nullptr) {
      LRESULT res = 0;
      if (FlutterDesktopViewControllerHandleTopLevelWindowProc(
              state->controller, hwnd, msg, wparam, lparam, &res)) {
        return res;
      }
      if (msg == WM_CLOSE) {
        state->second_close_seen = true;
        return 0;
      }
    }
    return ::DefWindowProcW(hwnd, msg, wparam, lparam);
  };
  wc.hInstance = ::GetModuleHandle(nullptr);
  wc.lpszClassName = L"ConformancePhase4TopWindow";
  ::RegisterClassW(&wc);

  HWND top_hwnd =
      ::CreateWindowExW(0, wc.lpszClassName, L"Top", WS_OVERLAPPEDWINDOW, 0, 0,
                        100, 100, nullptr, nullptr, wc.hInstance, &top_state);
  ASSERT_NE(top_hwnd, nullptr);

  // Send initial WM_CLOSE: lifecycle manager intercepts it as last window,
  // queries Dart via System.requestAppExit, and upon "exit" re-posts WM_CLOSE.
  ::SendMessage(top_hwnd, WM_CLOSE, 0, 0);

  while (!top_state.second_close_seen) {
    PumpMessage();
  }

  ::DestroyWindow(top_hwnd);
  ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
}

TEST_F(ConformancePhase4Test, PlatformExitCancelThenRequiredExitPostsQuit) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("exitTestCancel");

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlushPlatformTasks(engine, 4);

  WNDCLASSW wc = {};
  wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wparam,
                      LPARAM lparam) -> LRESULT {
    auto ctrl = reinterpret_cast<FlutterDesktopViewControllerRef>(
        ::GetWindowLongPtr(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
      auto* cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
      ::SetWindowLongPtr(hwnd, GWLP_USERDATA,
                         reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return ::DefWindowProcW(hwnd, msg, wparam, lparam);
    }
    if (ctrl != nullptr) {
      LRESULT res = 0;
      if (FlutterDesktopViewControllerHandleTopLevelWindowProc(
              ctrl, hwnd, msg, wparam, lparam, &res)) {
        return res;
      }
    }
    return ::DefWindowProcW(hwnd, msg, wparam, lparam);
  };
  wc.hInstance = ::GetModuleHandle(nullptr);
  wc.lpszClassName = L"ConformancePhase4CancelTopWindow";
  ::RegisterClassW(&wc);

  HWND top_hwnd = ::CreateWindowExW(
      0, wc.lpszClassName, L"TopCancel", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100,
      nullptr, nullptr, wc.hInstance, controller.get());
  ASSERT_NE(top_hwnd, nullptr);

  // Dart's exitTestCancel replies "cancel" to System.requestAppExit and then
  // sends System.exitApplication(type: "required", exitCode: 0), which posts
  // WM_QUIT.
  ::SendMessage(top_hwnd, WM_CLOSE, 0, 0);

  ::MSG msg = {};
  while (::GetMessage(&msg, nullptr, 0, 0)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
  EXPECT_EQ(msg.message, WM_QUIT);
  EXPECT_EQ(msg.wParam, 0u);

  ::DestroyWindow(top_hwnd);
  ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
}

}  // namespace testing
}  // namespace flutter
