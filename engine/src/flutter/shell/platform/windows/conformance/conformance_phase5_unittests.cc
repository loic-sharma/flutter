// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <oleacc.h>
#include <uiautomation.h>
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "flutter/shell/platform/common/public/flutter_messenger.h"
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

std::string DartStringToUtf8(Dart_Handle handle) {
  const char* str = nullptr;
  Dart_Handle result = Dart_StringToCString(handle, &str);
  if (Dart_IsError(result) || str == nullptr) {
    return "";
  }
  return std::string(str);
}

class ConformancePhase5Test : public WindowsTest {};

}  // namespace

TEST_F(ConformancePhase5Test, WmGetObjectIAccessibleMode) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetAccessibilityMode(
      FlutterDesktopAccessibilityMode::IAccessibleMode);
  builder.SetDartEntrypoint("sendSemanticsTree");

  bool done = false;
  context.AddFfiNativeFunction("Signal",
                               CREATE_FFI_LAMBDA([&]() { done = true; }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  ASSERT_NE(view, nullptr);
  HWND hwnd = FlutterDesktopViewGetHWND(view);
  ASSERT_NE(hwnd, nullptr);

  // Trigger semantics enablement via WM_GETOBJECT.
  ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
  while (!done) {
    PumpMessage();
  }

  LRESULT lres = ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
  ASSERT_NE(lres, 0);

  IAccessible* accessible = nullptr;
  HRESULT hr = ::ObjectFromLresult(lres, IID_IAccessible, 0,
                                   reinterpret_cast<void**>(&accessible));
  ASSERT_TRUE(SUCCEEDED(hr));
  ASSERT_NE(accessible, nullptr);
  accessible->Release();

  IAccessibleEx* accessible_ex = nullptr;
  hr = ::ObjectFromLresult(lres, IID_IAccessibleEx, 0,
                           reinterpret_cast<void**>(&accessible_ex));
  EXPECT_TRUE(FAILED(hr));
  EXPECT_EQ(accessible_ex, nullptr);
}

TEST_F(ConformancePhase5Test, WmGetObjectIAccessibleExMode) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetAccessibilityMode(
      FlutterDesktopAccessibilityMode::IAccessibleExMode);
  builder.SetDartEntrypoint("sendSemanticsTree");

  bool done = false;
  context.AddFfiNativeFunction("Signal",
                               CREATE_FFI_LAMBDA([&]() { done = true; }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  ASSERT_NE(view, nullptr);
  HWND hwnd = FlutterDesktopViewGetHWND(view);
  ASSERT_NE(hwnd, nullptr);

  // Trigger semantics enablement via WM_GETOBJECT.
  ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
  while (!done) {
    PumpMessage();
  }

  LRESULT lres = ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
  ASSERT_NE(lres, 0);

  IAccessibleEx* accessible_ex = nullptr;
  HRESULT hr = ::ObjectFromLresult(lres, IID_IAccessibleEx, 0,
                                   reinterpret_cast<void**>(&accessible_ex));
  ASSERT_TRUE(SUCCEEDED(hr));
  ASSERT_NE(accessible_ex, nullptr);
  accessible_ex->Release();
}

TEST_F(ConformancePhase5Test, WmGetObjectUiaRootObjectIdMatchesBuildFlag) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetAccessibilityMode(
      FlutterDesktopAccessibilityMode::IAccessibleExMode);
  builder.SetDartEntrypoint("sendSemanticsTree");

  bool done = false;
  context.AddFfiNativeFunction("Signal",
                               CREATE_FFI_LAMBDA([&]() { done = true; }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  HWND hwnd = FlutterDesktopViewGetHWND(
      FlutterDesktopViewControllerGetView(controller.get()));
  ASSERT_NE(hwnd, nullptr);

  ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
  while (!done) {
    PumpMessage();
  }

  LRESULT uia_lres = ::SendMessage(hwnd, WM_GETOBJECT, 0, UiaRootObjectId);
#ifdef FLUTTER_ENGINE_USE_UIA
  EXPECT_NE(uia_lres, 0);
#else
  EXPECT_EQ(uia_lres, 0);
#endif
}

TEST_F(ConformancePhase5Test, AccessibilityAnnouncementAndTooltipChannel) {
  // 1. "announce" message completes with empty reply when semantics enabled.
  {
    auto& context = GetContext();
    WindowsConfigBuilder builder(context);
    builder.SetDartEntrypoint("sendAccessibilityAnnouncement");

    bool done = false;
    context.AddFfiNativeFunction("Signal",
                                 CREATE_FFI_LAMBDA([&]() { done = true; }));

    ViewControllerPtr controller{builder.Run()};
    ASSERT_NE(controller, nullptr);

    HWND hwnd = FlutterDesktopViewGetHWND(
        FlutterDesktopViewControllerGetView(controller.get()));
    ASSERT_NE(hwnd, nullptr);

    ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
    while (!done) {
      PumpMessage();
    }
  }

  // 2. Unsupported "tooltip" event does not crash and receives reply.
  {
    auto& context = GetContext();
    WindowsConfigBuilder builder(context);
    builder.SetDartEntrypoint("sendAccessibilityTooltipEvent");

    bool done = false;
    context.AddFfiNativeFunction("Signal",
                                 CREATE_FFI_LAMBDA([&]() { done = true; }));

    ViewControllerPtr controller{builder.Run()};
    ASSERT_NE(controller, nullptr);

    HWND hwnd = FlutterDesktopViewGetHWND(
        FlutterDesktopViewControllerGetView(controller.get()));
    ASSERT_NE(hwnd, nullptr);

    ::SendMessage(hwnd, WM_GETOBJECT, 0, OBJID_CLIENT);
    while (!done) {
      PumpMessage();
    }
  }
}

TEST_F(ConformancePhase5Test, RegisterPlatformViewTypeAndPlatformViewsChannel) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("conformancePlatformViewCreate");

  std::mutex mutex;
  std::atomic<bool> ready{false};
  std::atomic<bool> done{false};
  std::string result_status;

  context.AddFfiNativeFunction("Signal",
                               CREATE_FFI_LAMBDA([&]() { ready = true; }));
  context.AddFfiNativeFunction("SignalStringValue",
                               CREATE_FFI_LAMBDA([&](Dart_Handle handle) {
                                 ASSERT_FALSE(Dart_IsError(handle));
                                 std::scoped_lock lock{mutex};
                                 result_status = DartStringToUtf8(handle);
                                 done = true;
                               }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);
  while (!ready.load()) {
    PumpMessage();
  }

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  ASSERT_NE(engine, nullptr);

  FlutterPlatformViewTypeEntry entry = {};
  entry.struct_size = sizeof(FlutterPlatformViewTypeEntry);
  entry.factory =
      [](const FlutterPlatformViewCreationParameters* params) -> HWND {
    return nullptr;
  };
  entry.user_data = nullptr;
  FlutterDesktopEngineRegisterPlatformViewType(engine, "type", entry);

  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine);
  ASSERT_NE(messenger, nullptr);
  const char trigger[] = "create";
  ASSERT_TRUE(FlutterDesktopMessengerSend(
      messenger, "flutter/unittest", reinterpret_cast<const uint8_t*>(trigger),
      sizeof(trigger) - 1));

  while (!done.load()) {
    PumpMessage();
  }
  std::scoped_lock lock{mutex};
  EXPECT_EQ(result_status, "ok");
}

}  // namespace testing
}  // namespace flutter
