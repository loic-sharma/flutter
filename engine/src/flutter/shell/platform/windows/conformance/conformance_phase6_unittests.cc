// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/testing/windows_test_config_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test_context.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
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

class ScopedDartIsolate {
 public:
  explicit ScopedDartIsolate(Dart_Isolate isolate) : isolate_(isolate) {
    previous_ = Dart_CurrentIsolate();
    if (previous_ != isolate_) {
      if (previous_ != nullptr) {
        Dart_ExitIsolate();
      }
      Dart_EnterIsolate(isolate_);
    }
  }

  ~ScopedDartIsolate() {
    if (previous_ != isolate_) {
      Dart_ExitIsolate();
      if (previous_ != nullptr) {
        Dart_EnterIsolate(previous_);
      }
    }
  }

 private:
  Dart_Isolate isolate_;
  Dart_Isolate previous_;
};

class ConformancePhase6Test : public WindowsTest {
 protected:
  void SetUp() override {
    auto& context = GetContext();
    WindowsConfigBuilder builder(context);
    builder.SetDartEntrypoint("testEngineId");

    context.AddFfiNativeFunction(
        "NotifyEngineId", CREATE_FFI_LAMBDA([&](Dart_Handle argument) {
          isolate_ = Dart_CurrentIsolate();
          if (!Dart_IsNull(argument)) {
            int64_t id = 0;
            ASSERT_FALSE(Dart_IsError(Dart_IntegerToInt64(argument, &id)));
            engine_id_ = id;
          }
        }));

    engine_ = builder.RunHeadless();
    ASSERT_NE(engine_, nullptr);

    while (!engine_id_.has_value()) {
      PumpMessage();
    }
    ASSERT_NE(isolate_, nullptr);
    ASSERT_EQ(FlutterDesktopEngineForId(*engine_id_), engine_.get());
  }

  void TearDown() override { engine_.reset(); }

  int64_t engine_id() const { return *engine_id_; }
  Dart_Isolate isolate() const { return isolate_; }
  FlutterDesktopEngineRef engine() const { return engine_.get(); }

  static RegularWindowCreationRequest DefaultRegularRequest() {
    return RegularWindowCreationRequest{
        .preferred_size =
            {
                .has_preferred_view_size = true,
                .preferred_view_width = 800,
                .preferred_view_height = 600,
            },
        .preferred_constraints = {.has_view_constraints = false},
        .title = L"Conformance Regular",
        .sized_to_content = false,
        .resizable = true,
    };
  }

 private:
  EnginePtr engine_;
  std::optional<int64_t> engine_id_;
  Dart_Isolate isolate_ = nullptr;
};

}  // namespace

TEST_F(ConformancePhase6Test, InitializeRegularWindowAndDestroyLifecycle) {
  ScopedDartIsolate scope(isolate());

  static std::vector<UINT> messages;
  static FlutterViewId last_view_id = -1;
  messages.clear();
  last_view_id = -1;

  WindowingInitRequest init_request{.on_message = [](WindowsMessage* message) {
    messages.push_back(message->message);
    last_view_id = message->view_id;
  }};
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  EXPECT_EQ(InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
                engine_id(), 999999),
            nullptr);

  RegularWindowCreationRequest req = DefaultRegularRequest();
  FlutterViewId view_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &req);
  EXPECT_GE(view_id, 1);

  HWND hwnd = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), view_id);
  ASSERT_NE(hwnd, nullptr);
  EXPECT_TRUE(::IsWindow(hwnd));

  ActualWindowSize initial_size =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(initial_size.width, 800.0);
  EXPECT_EQ(initial_size.height, 600.0);

  messages.clear();
  InternalFlutterWindows_WindowManager_OnDestroyWindow(hwnd);

  EXPECT_FALSE(::IsWindow(hwnd));
  EXPECT_EQ(InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
                engine_id(), view_id),
            nullptr);
  EXPECT_NE(std::find(messages.begin(), messages.end(),
                      static_cast<UINT>(WM_DESTROY)),
            messages.end());
  EXPECT_EQ(last_view_id, view_id);
}

TEST_F(ConformancePhase6Test, SetWindowSizeConstraintsAndFullscreen) {
  ScopedDartIsolate scope(isolate());

  RegularWindowCreationRequest req = DefaultRegularRequest();
  FlutterViewId view_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &req);
  HWND hwnd = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), view_id);
  ASSERT_NE(hwnd, nullptr);

  WindowSizeRequest size_req{
      .has_preferred_view_size = true,
      .preferred_view_width = 640,
      .preferred_view_height = 480,
  };
  InternalFlutterWindows_WindowManager_SetWindowSize(hwnd, &size_req);
  ActualWindowSize size =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(size.width, 640.0);
  EXPECT_EQ(size.height, 480.0);

  WindowConstraints min_constraints{
      .has_view_constraints = true,
      .view_min_width = 900,
      .view_min_height = 700,
      .view_max_width = 10000,
      .view_max_height = 10000,
  };
  InternalFlutterWindows_WindowManager_SetWindowConstraints(hwnd,
                                                            &min_constraints);
  size = InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(size.width, 900.0);
  EXPECT_EQ(size.height, 700.0);

  WindowConstraints max_constraints{
      .has_view_constraints = true,
      .view_min_width = 0,
      .view_min_height = 0,
      .view_max_width = 500,
      .view_max_height = 500,
  };
  InternalFlutterWindows_WindowManager_SetWindowConstraints(hwnd,
                                                            &max_constraints);
  size = InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(size.width, 500.0);
  EXPECT_EQ(size.height, 500.0);

  WindowConstraints clear_constraints{.has_view_constraints = false};
  InternalFlutterWindows_WindowManager_SetWindowConstraints(hwnd,
                                                            &clear_constraints);

  EXPECT_FALSE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));
  FullscreenRequest fs_req{.fullscreen = true, .has_display_id = false};
  InternalFlutterWindows_WindowManager_SetFullscreen(hwnd, &fs_req);
  EXPECT_TRUE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));
  size = InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(size.width, static_cast<double>(::GetSystemMetrics(SM_CXSCREEN)));
  EXPECT_EQ(size.height, static_cast<double>(::GetSystemMetrics(SM_CYSCREEN)));

  InternalFlutterWindows_WindowManager_SetWindowConstraints(hwnd,
                                                            &max_constraints);
  fs_req.fullscreen = false;
  InternalFlutterWindows_WindowManager_SetFullscreen(hwnd, &fs_req);
  EXPECT_FALSE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));
  size = InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_EQ(size.width, 500.0);
  EXPECT_EQ(size.height, 500.0);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(hwnd);
}

TEST_F(ConformancePhase6Test, DialogWindowModelessModalAndFullscreenDisabled) {
  ScopedDartIsolate scope(isolate());

  RegularWindowCreationRequest parent_req = DefaultRegularRequest();
  FlutterViewId parent_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &parent_req);
  HWND parent_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   parent_id);
  ASSERT_NE(parent_hwnd, nullptr);
  EXPECT_TRUE(::IsWindowEnabled(parent_hwnd));

  // Modal dialog disables owner and cannot become fullscreen.
  DialogWindowCreationRequest modal_req{
      .preferred_size =
          {
              .has_preferred_view_size = true,
              .preferred_view_width = 400,
              .preferred_view_height = 300,
          },
      .preferred_constraints = {.has_view_constraints = false},
      .title = L"Modal Dialog",
      .parent_or_null = parent_hwnd,
      .sized_to_content = false,
      .resizable = true,
  };
  FlutterViewId modal_id =
      InternalFlutterWindows_WindowManager_CreateDialogWindow(engine_id(),
                                                              &modal_req);
  EXPECT_GE(modal_id, 1);
  HWND modal_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   modal_id);
  ASSERT_NE(modal_hwnd, nullptr);
  EXPECT_EQ(::GetWindow(modal_hwnd, GW_OWNER), parent_hwnd);
  EXPECT_FALSE(::IsWindowEnabled(parent_hwnd));

  FullscreenRequest fs_req{.fullscreen = true, .has_display_id = false};
  InternalFlutterWindows_WindowManager_SetFullscreen(modal_hwnd, &fs_req);
  EXPECT_FALSE(InternalFlutterWindows_WindowManager_GetFullscreen(modal_hwnd));

  InternalFlutterWindows_WindowManager_OnDestroyWindow(modal_hwnd);
  EXPECT_TRUE(::IsWindowEnabled(parent_hwnd));

  // Modeless dialog.
  DialogWindowCreationRequest modeless_req = modal_req;
  modeless_req.parent_or_null = nullptr;
  FlutterViewId modeless_id =
      InternalFlutterWindows_WindowManager_CreateDialogWindow(engine_id(),
                                                              &modeless_req);
  EXPECT_GE(modeless_id, 1);
  HWND modeless_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   modeless_id);
  ASSERT_NE(modeless_hwnd, nullptr);
  EXPECT_EQ(::GetWindow(modeless_hwnd, GW_OWNER), nullptr);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(modeless_hwnd);
  InternalFlutterWindows_WindowManager_OnDestroyWindow(parent_hwnd);
}

TEST_F(ConformancePhase6Test, TooltipAndPopupCreationAndPositionUpdates) {
  ScopedDartIsolate scope(isolate());

  RegularWindowCreationRequest parent_req = DefaultRegularRequest();
  FlutterViewId parent_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &parent_req);
  HWND parent_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   parent_id);
  ASSERT_NE(parent_hwnd, nullptr);

  static int tooltip_pos_calls = 0;
  tooltip_pos_calls = 0;
  TooltipWindowCreationRequest tooltip_req{
      .preferred_constraints =
          {
              .has_view_constraints = true,
              .view_min_width = 100,
              .view_min_height = 40,
              .view_max_width = 300,
              .view_max_height = 200,
          },
      .parent = parent_hwnd,
      .get_position_callback =
          [](const WindowSize& child_size, const WindowRect& parent_rect,
             const WindowRect& display_rect, WindowRect& output_rect) {
            ++tooltip_pos_calls;
            output_rect.left = parent_rect.left + 12;
            output_rect.top = parent_rect.top + 16;
            output_rect.width = std::max(child_size.width, 100);
            output_rect.height = std::max(child_size.height, 40);
          },
  };
  FlutterViewId tooltip_id =
      InternalFlutterWindows_WindowManager_CreateTooltipWindow(engine_id(),
                                                               &tooltip_req);
  EXPECT_GE(tooltip_id, 1);
  HWND tooltip_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   tooltip_id);
  ASSERT_NE(tooltip_hwnd, nullptr);
  EXPECT_TRUE(
      (::GetWindowLongPtr(tooltip_hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0);

  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(tooltip_hwnd);
  EXPECT_GE(tooltip_pos_calls, 1);

  static int popup_pos_calls = 0;
  popup_pos_calls = 0;
  PopupWindowCreationRequest popup_req{
      .preferred_constraints =
          {
              .has_view_constraints = true,
              .view_min_width = 120,
              .view_min_height = 60,
              .view_max_width = 320,
              .view_max_height = 240,
          },
      .parent = parent_hwnd,
      .get_position_callback =
          [](const WindowSize& child_size, const WindowRect& parent_rect,
             const WindowRect& display_rect, WindowRect& output_rect) {
            ++popup_pos_calls;
            output_rect.left = parent_rect.left + 20;
            output_rect.top = parent_rect.top + 24;
            output_rect.width = std::max(child_size.width, 120);
            output_rect.height = std::max(child_size.height, 60);
          },
  };
  FlutterViewId popup_id =
      InternalFlutterWindows_WindowManager_CreatePopupWindow(engine_id(),
                                                             &popup_req);
  EXPECT_GE(popup_id, 1);
  HWND popup_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   popup_id);
  ASSERT_NE(popup_hwnd, nullptr);
  EXPECT_TRUE(
      (::GetWindowLongPtr(popup_hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0);

  InternalFlutterWindows_WindowManager_UpdatePopupPosition(popup_hwnd);
  EXPECT_GE(popup_pos_calls, 1);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(popup_hwnd);
  InternalFlutterWindows_WindowManager_OnDestroyWindow(tooltip_hwnd);
  InternalFlutterWindows_WindowManager_OnDestroyWindow(parent_hwnd);
}

TEST_F(ConformancePhase6Test, SatelliteWindowCreationFollowsAndReparents) {
  ScopedDartIsolate scope(isolate());

  WindowingInitRequest init_request{
      .on_message = [](WindowsMessage* message) {}};
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  RegularWindowCreationRequest parent_req = DefaultRegularRequest();
  HWND parent1 = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), InternalFlutterWindows_WindowManager_CreateRegularWindow(
                       engine_id(), &parent_req));
  HWND parent2 = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), InternalFlutterWindows_WindowManager_CreateRegularWindow(
                       engine_id(), &parent_req));
  ASSERT_NE(parent1, nullptr);
  ASSERT_NE(parent2, nullptr);

  ::SetWindowPos(parent1, nullptr, 100, 100, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  ::SetWindowPos(parent2, nullptr, 500, 500, 0, 0, SWP_NOSIZE | SWP_NOZORDER);

  SatelliteWindowCreationRequest sat_req{
      .preferred_size =
          {
              .has_preferred_view_size = true,
              .preferred_view_width = 200,
              .preferred_view_height = 150,
          },
      .preferred_constraints = {.has_view_constraints = false},
      .parent = parent1,
      .get_position_callback =
          [](const WindowSize& child_size, const WindowRect& parent_rect,
             const WindowRect& display_rect, WindowRect& output_rect) {
            output_rect.left = parent_rect.left + 20;
            output_rect.top = parent_rect.top + 30;
            output_rect.width = child_size.width;
            output_rect.height = child_size.height;
          },
      .title = L"Conformance Satellite",
      .sized_to_content = false,
      .resizable = true,
  };

  FlutterViewId sat_id =
      InternalFlutterWindows_WindowManager_CreateSatelliteWindow(engine_id(),
                                                                 &sat_req);
  EXPECT_GE(sat_id, 1);
  HWND sat_hwnd = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), sat_id);
  ASSERT_NE(sat_hwnd, nullptr);

  RECT sat_before = {};
  ::GetWindowRect(sat_hwnd, &sat_before);
  ::SetWindowPos(parent1, nullptr, 140, 160, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  RECT sat_after_move1 = {};
  ::GetWindowRect(sat_hwnd, &sat_after_move1);
  EXPECT_EQ(sat_after_move1.left, sat_before.left + 40);
  EXPECT_EQ(sat_after_move1.top, sat_before.top + 60);

  // Reparent to parent2: satellite keeps its screen coordinates and now tracks
  // parent2 instead of parent1.
  InternalFlutterWindows_WindowManager_SetSatelliteParent(sat_hwnd, parent2);
  RECT sat_after_reparent = {};
  ::GetWindowRect(sat_hwnd, &sat_after_reparent);
  EXPECT_EQ(sat_after_reparent.left, sat_after_move1.left);
  EXPECT_EQ(sat_after_reparent.top, sat_after_move1.top);

  ::SetWindowPos(parent2, nullptr, 525, 535, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  RECT sat_after_move2 = {};
  ::GetWindowRect(sat_hwnd, &sat_after_move2);
  EXPECT_EQ(sat_after_move2.left, sat_after_reparent.left + 25);
  EXPECT_EQ(sat_after_move2.top, sat_after_reparent.top + 35);

  ::SetWindowPos(parent1, nullptr, 200, 220, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  RECT sat_final = {};
  ::GetWindowRect(sat_hwnd, &sat_final);
  EXPECT_EQ(sat_final.left, sat_after_move2.left);
  EXPECT_EQ(sat_final.top, sat_after_move2.top);

  // Self-reparenting must be safely rejected.
  InternalFlutterWindows_WindowManager_SetSatelliteParent(sat_hwnd, sat_hwnd);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(sat_hwnd);
  InternalFlutterWindows_WindowManager_OnDestroyWindow(parent1);
  InternalFlutterWindows_WindowManager_OnDestroyWindow(parent2);
}

TEST_F(ConformancePhase6Test,
       ModalDialogWmDestroyReenablesOwnerEvenWhenOnMessageHandlesDestroy) {
  ScopedDartIsolate scope(isolate());

  static HWND observed_destroy_hwnd = nullptr;
  observed_destroy_hwnd = nullptr;

  WindowingInitRequest init_request{.on_message = [](WindowsMessage* message) {
    if (message->message == WM_DESTROY) {
      observed_destroy_hwnd = message->hwnd;
      message->result = 0;
      message->handled = true;
    }
  }};
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  RegularWindowCreationRequest owner_req = DefaultRegularRequest();
  FlutterViewId owner_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &owner_req);
  HWND owner_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   owner_id);
  ASSERT_NE(owner_hwnd, nullptr);
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));

  DialogWindowCreationRequest modal_req{
      .preferred_size =
          {
              .has_preferred_view_size = true,
              .preferred_view_width = 360,
              .preferred_view_height = 240,
          },
      .preferred_constraints = {.has_view_constraints = false},
      .title = L"Modal Handle Destroy",
      .parent_or_null = owner_hwnd,
      .sized_to_content = false,
      .resizable = true,
  };
  FlutterViewId modal_id =
      InternalFlutterWindows_WindowManager_CreateDialogWindow(engine_id(),
                                                              &modal_req);
  HWND modal_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   modal_id);
  ASSERT_NE(modal_hwnd, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner_hwnd));

  InternalFlutterWindows_WindowManager_OnDestroyWindow(modal_hwnd);
  EXPECT_FALSE(::IsWindow(modal_hwnd));
  EXPECT_EQ(observed_destroy_hwnd, modal_hwnd);
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));

  InternalFlutterWindows_WindowManager_OnDestroyWindow(owner_hwnd);
}

TEST_F(ConformancePhase6Test,
       TopLevelWindowProcDelegateReceivesMessagesSentToHostWindow) {
  ScopedDartIsolate scope(isolate());

  struct HostDelegateState {
    int call_count = 0;
    HWND hwnd = nullptr;
    UINT message = 0;
    WPARAM wparam = 0;
    LPARAM lparam = 0;
  } delegate_state;

  auto delegate = [](HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
                     void* user_data, LRESULT* result) -> bool {
    constexpr UINT kTargetMsg = WM_USER + 42;
    if (message != kTargetMsg) {
      return false;
    }
    auto* state = static_cast<HostDelegateState*>(user_data);
    ++state->call_count;
    state->hwnd = hwnd;
    state->message = message;
    state->wparam = wparam;
    state->lparam = lparam;
    *result = 7788;
    return true;
  };

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine(),
                                             "phase6_delegate_plugin");
  ASSERT_NE(registrar, nullptr);
  FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate(
      registrar, delegate, &delegate_state);

  RegularWindowCreationRequest req = DefaultRegularRequest();
  FlutterViewId view_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &req);
  HWND host_hwnd = InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
      engine_id(), view_id);
  ASSERT_NE(host_hwnd, nullptr);

  constexpr UINT kCustomMsg = WM_USER + 42;
  LRESULT lres = ::SendMessage(host_hwnd, kCustomMsg, 0x1234, 0x5678);
  EXPECT_EQ(lres, 7788);
  EXPECT_EQ(delegate_state.call_count, 1);
  EXPECT_EQ(delegate_state.hwnd, host_hwnd);
  EXPECT_EQ(delegate_state.message, kCustomMsg);
  EXPECT_EQ(delegate_state.wparam, 0x1234u);
  EXPECT_EQ(delegate_state.lparam, 0x5678);

  FlutterDesktopPluginRegistrarUnregisterTopLevelWindowProcDelegate(registrar,
                                                                    delegate);
  ::SendMessage(host_hwnd, kCustomMsg, 0x9999, 0xAAAA);
  EXPECT_EQ(delegate_state.call_count, 1);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(host_hwnd);
}

}  // namespace testing
}  // namespace flutter
