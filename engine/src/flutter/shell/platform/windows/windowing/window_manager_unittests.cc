// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/window_manager.h"

#include <memory>
#include <vector>

#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/platform/rect_helper.h"
#include "flutter/shell/platform/windows/testing/egl/mock_context.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_window_surface.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
#include "flutter/shell/platform/windows/windowing/host_window.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::NiceMock;
using ::testing::Return;

std::unique_ptr<egl::MockWindowSurface> CreateMockWindowSurface() {
  auto surface = std::make_unique<NiceMock<egl::MockWindowSurface>>();
  ON_CALL(*surface, IsValid).WillByDefault(Return(true));
  ON_CALL(*surface, MakeCurrent).WillByDefault(Return(true));
  ON_CALL(*surface, SetVSyncEnabled).WillByDefault(Return(true));
  ON_CALL(*surface, Destroy).WillByDefault(Return(true));
  return surface;
}

class WindowManagerV2Test : public flutter::testing::WindowsTest {
 public:
  WindowManagerV2Test() = default;
  ~WindowManagerV2Test() override = default;

 protected:
  void SetUp() override {
    ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    FlutterWindowsEngineBuilder builder{GetContext()};
    engine_ = builder.Build();
    ASSERT_NE(engine_, nullptr);

    EngineModifier modifier(engine_.get());
    modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
    modifier.embedder_api().Run =
        [](size_t version, const FlutterRendererConfig* config,
           const FlutterProjectArgs* args, void* user_data,
           FLUTTER_API_SYMBOL(
               FlutterEngine)* engine_out) -> FlutterEngineResult {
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
    modifier.embedder_api().SendViewFocusEvent =
        [](FLUTTER_API_SYMBOL(FlutterEngine),
           const FlutterViewFocusEvent*) -> FlutterEngineResult {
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
    modifier.embedder_api().SetNextFrameCallback =
        [](FLUTTER_API_SYMBOL(FlutterEngine), VoidCallback,
           void*) -> FlutterEngineResult { return kSuccess; };
    modifier.embedder_api().ScheduleFrame =
        [](FLUTTER_API_SYMBOL(FlutterEngine)) -> FlutterEngineResult {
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

    auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
    ON_CALL(*egl_manager, CreateWindowSurface)
        .WillByDefault(
            [](HWND, size_t, size_t) { return CreateMockWindowSurface(); });
    ON_CALL(*egl_manager, render_context)
        .WillByDefault(Return(&mock_egl_context_));
    ON_CALL(mock_egl_context_, ClearCurrent).WillByDefault(Return(true));
    ON_CALL(mock_egl_context_, MakeCurrent).WillByDefault(Return(true));
    modifier.SetEGLManager(std::move(egl_manager));

    ASSERT_TRUE(engine_->Run());
  }

  void TearDown() override {
    if (engine_) {
      engine_->Stop();
      engine_.reset();
    }
    ::CoUninitialize();
  }

  int64_t engine_id() const { return reinterpret_cast<int64_t>(engine_.get()); }
  Engine* engine() const { return engine_.get(); }
  WindowManager* window_manager() const {
    return engine_ ? engine_->window_manager() : nullptr;
  }

  static flutter::RegularWindowCreationRequest DefaultRegularRequest() {
    return flutter::RegularWindowCreationRequest{
        .preferred_size = {.has_preferred_view_size = true,
                           .preferred_view_width = 800,
                           .preferred_view_height = 600},
        .preferred_constraints = {.has_view_constraints = false},
        .title = L"Regular",
        .sized_to_content = false,
        .resizable = true,
    };
  }

  HWND CreateParentWindow() {
    auto req = DefaultRegularRequest();
    FlutterViewId const view_id =
        InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                                 &req);
    return InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
        engine_id(), view_id);
  }

  static void OffsetPositionCallback(const flutter::WindowSize& child_size,
                                     const flutter::WindowRect& parent_rect,
                                     const flutter::WindowRect& work_area,
                                     flutter::WindowRect& output_rect) {
    output_rect.left = parent_rect.left + 20;
    output_rect.top = parent_rect.top + 30;
    output_rect.width = child_size.width;
    output_rect.height = child_size.height;
  }

 private:
  std::unique_ptr<Engine> engine_;
  NiceMock<egl::MockContext> mock_egl_context_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowManagerV2Test);
};

TEST_F(WindowManagerV2Test, InvalidEngineIdReturnsSafeDefaults) {
  auto req = DefaultRegularRequest();
  EXPECT_EQ(InternalFlutterWindows_WindowManager_CreateRegularWindow(0, &req),
            -1);
  EXPECT_EQ(InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(0, 1),
            nullptr);
  EXPECT_FALSE(InternalFlutterWindows_WindowManager_GetFullscreen(nullptr));
  auto size =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(nullptr);
  EXPECT_EQ(size.width, 0.0);
  EXPECT_EQ(size.height, 0.0);
}

TEST_F(WindowManagerV2Test, InitializeAndMessageRelay) {
  static std::vector<UINT> seen_messages;
  seen_messages.clear();

  flutter::WindowingInitRequest init_request{
      .on_message =
          [](flutter::WindowsMessage* message) {
            seen_messages.push_back(message->message);
          },
  };
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  auto req = DefaultRegularRequest();
  FlutterViewId const view_id =
      InternalFlutterWindows_WindowManager_CreateRegularWindow(engine_id(),
                                                               &req);
  EXPECT_GE(view_id, 1);
  EXPECT_EQ(window_manager()->active_window_count(), 1u);

  HWND const hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   view_id);
  ASSERT_NE(hwnd, nullptr);

  InternalFlutterWindows_WindowManager_OnDestroyWindow(hwnd);
  EXPECT_EQ(window_manager()->active_window_count(), 0u);
  EXPECT_NE(std::find(seen_messages.begin(), seen_messages.end(), WM_DESTROY),
            seen_messages.end());
}

TEST_F(WindowManagerV2Test, RegularSizingAndConstraints) {
  HWND const hwnd = CreateParentWindow();
  ASSERT_NE(hwnd, nullptr);

  flutter::ActualWindowSize initial =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_NEAR(initial.width, 800.0, 2.0);
  EXPECT_NEAR(initial.height, 600.0, 2.0);

  flutter::WindowSizeRequest resize{
      .has_preferred_view_size = true,
      .preferred_view_width = 640,
      .preferred_view_height = 480,
  };
  InternalFlutterWindows_WindowManager_SetWindowSize(hwnd, &resize);
  flutter::ActualWindowSize resized =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_NEAR(resized.width, 640.0, 2.0);
  EXPECT_NEAR(resized.height, 480.0, 2.0);

  flutter::WindowConstraints constraints{
      .has_view_constraints = true,
      .view_min_width = 100,
      .view_min_height = 100,
      .view_max_width = 500,
      .view_max_height = 400,
  };
  InternalFlutterWindows_WindowManager_SetWindowConstraints(hwnd, &constraints);
  flutter::ActualWindowSize clamped =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_NEAR(clamped.width, 500.0, 2.0);
  EXPECT_NEAR(clamped.height, 400.0, 2.0);
}

TEST_F(WindowManagerV2Test, FullscreenTransitionsAndResizeWhileFullscreen) {
  HWND const hwnd = CreateParentWindow();
  ASSERT_NE(hwnd, nullptr);

  flutter::FullscreenRequest fs_on{.fullscreen = true, .has_display_id = false};
  InternalFlutterWindows_WindowManager_SetFullscreen(hwnd, &fs_on);
  EXPECT_TRUE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));

  flutter::WindowSizeRequest new_size{
      .has_preferred_view_size = true,
      .preferred_view_width = 520,
      .preferred_view_height = 380,
  };
  InternalFlutterWindows_WindowManager_SetWindowSize(hwnd, &new_size);
  EXPECT_TRUE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));

  flutter::FullscreenRequest fs_off{.fullscreen = false,
                                    .has_display_id = false};
  InternalFlutterWindows_WindowManager_SetFullscreen(hwnd, &fs_off);
  EXPECT_FALSE(InternalFlutterWindows_WindowManager_GetFullscreen(hwnd));

  flutter::ActualWindowSize restored =
      InternalFlutterWindows_WindowManager_GetWindowContentSize(hwnd);
  EXPECT_NEAR(restored.width, 520.0, 2.0);
  EXPECT_NEAR(restored.height, 380.0, 2.0);
}

TEST_F(WindowManagerV2Test, ModalDialogChainEnablesAndRestoresOwner) {
  HWND const owner_hwnd = CreateParentWindow();
  ASSERT_NE(owner_hwnd, nullptr);
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));

  flutter::DialogWindowCreationRequest dialog_req{
      .preferred_size = {.has_preferred_view_size = true,
                         .preferred_view_width = 400,
                         .preferred_view_height = 300},
      .preferred_constraints = {.has_view_constraints = false},
      .title = L"ModalDialog",
      .parent_or_null = owner_hwnd,
      .sized_to_content = false,
      .resizable = false,
  };
  FlutterViewId const dialog_id =
      InternalFlutterWindows_WindowManager_CreateDialogWindow(engine_id(),
                                                              &dialog_req);
  HWND const dialog_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   dialog_id);
  ASSERT_NE(dialog_hwnd, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner_hwnd));
  EXPECT_TRUE(::IsWindowEnabled(dialog_hwnd));

  InternalFlutterWindows_WindowManager_OnDestroyWindow(dialog_hwnd);
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));
}

TEST_F(WindowManagerV2Test, TooltipAndPopupUpdatePositionSafetyGuard) {
  HWND const parent = CreateParentWindow();
  ASSERT_NE(parent, nullptr);

  flutter::TooltipWindowCreationRequest tooltip_req{
      .preferred_constraints = {.has_view_constraints = true,
                                .view_min_width = 50,
                                .view_min_height = 20,
                                .view_max_width = 300,
                                .view_max_height = 100},
      .parent = parent,
      .get_position_callback = OffsetPositionCallback,
  };
  FlutterViewId const tooltip_id =
      InternalFlutterWindows_WindowManager_CreateTooltipWindow(engine_id(),
                                                               &tooltip_req);
  HWND const tooltip_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   tooltip_id);
  ASSERT_NE(tooltip_hwnd, nullptr);

  flutter::PopupWindowCreationRequest popup_req{
      .preferred_constraints = {.has_view_constraints = true,
                                .view_min_width = 60,
                                .view_min_height = 40,
                                .view_max_width = 300,
                                .view_max_height = 200},
      .parent = parent,
      .get_position_callback = OffsetPositionCallback,
  };
  FlutterViewId const popup_id =
      InternalFlutterWindows_WindowManager_CreatePopupWindow(engine_id(),
                                                             &popup_req);
  HWND const popup_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   popup_id);
  ASSERT_NE(popup_hwnd, nullptr);

  // Calling UpdateTooltipPosition / UpdatePopupPosition on mismatched window
  // archetypes or null handles must be a safe no-op (no unsafe cast!).
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(nullptr);
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(parent);
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(popup_hwnd);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(nullptr);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(parent);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(tooltip_hwnd);

  // Calling on the matching archetypes positions them cleanly.
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(tooltip_hwnd);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(popup_hwnd);

  POINT parent_origin = {0, 0};
  ::ClientToScreen(parent, &parent_origin);
  RECT tooltip_rect = {};
  ::GetWindowRect(tooltip_hwnd, &tooltip_rect);
  EXPECT_EQ(tooltip_rect.left, parent_origin.x + 20);
  EXPECT_EQ(tooltip_rect.top, parent_origin.y + 30);
}

TEST_F(WindowManagerV2Test, SatelliteFollowsParentReparentsAndRejectsCycles) {
  HWND const parent1 = CreateParentWindow();
  HWND const parent2 = CreateParentWindow();
  ASSERT_NE(parent1, nullptr);
  ASSERT_NE(parent2, nullptr);

  ::SetWindowPos(parent1, nullptr, 100, 100, 400, 300,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  ::SetWindowPos(parent2, nullptr, 500, 200, 400, 300,
                 SWP_NOZORDER | SWP_NOACTIVATE);

  flutter::SatelliteWindowCreationRequest sat_req{
      .preferred_size = {.has_preferred_view_size = true,
                         .preferred_view_width = 200,
                         .preferred_view_height = 150},
      .preferred_constraints = {.has_view_constraints = false},
      .parent = parent1,
      .get_position_callback = OffsetPositionCallback,
      .title = L"Satellite",
      .sized_to_content = false,
      .resizable = true,
  };
  FlutterViewId const sat_id =
      InternalFlutterWindows_WindowManager_CreateSatelliteWindow(engine_id(),
                                                                 &sat_req);
  HWND const sat_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(engine_id(),
                                                                   sat_id);
  ASSERT_NE(sat_hwnd, nullptr);

  HostWindow* sat_window =
      WindowManager::GetSatelliteWindowFromHandle(sat_hwnd);
  ASSERT_NE(sat_window, nullptr);
  sat_window->OnFirstFrame();

  RECT before = {};
  ::GetWindowRect(sat_hwnd, &before);

  // Moving parent1 moves satellite by the same delta.
  ::SetWindowPos(parent1, nullptr, 160, 140, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  RECT after_move = {};
  ::GetWindowRect(sat_hwnd, &after_move);
  EXPECT_EQ(after_move.left, before.left + 60);
  EXPECT_EQ(after_move.top, before.top + 40);

  // Cycle rejection: reparenting satellite to itself leaves owner unchanged.
  InternalFlutterWindows_WindowManager_SetSatelliteParent(sat_hwnd, sat_hwnd);
  EXPECT_EQ(::GetWindow(sat_hwnd, GW_OWNER), parent1);

  // Reparenting to parent2 keeps current position, then follows parent2.
  InternalFlutterWindows_WindowManager_SetSatelliteParent(sat_hwnd, parent2);
  EXPECT_EQ(::GetWindow(sat_hwnd, GW_OWNER), parent2);
  RECT after_reparent = {};
  ::GetWindowRect(sat_hwnd, &after_reparent);
  EXPECT_EQ(after_reparent.left, after_move.left);
  EXPECT_EQ(after_reparent.top, after_move.top);

  ::SetWindowPos(parent2, nullptr, 530, 225, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  RECT after_parent2_move = {};
  ::GetWindowRect(sat_hwnd, &after_parent2_move);
  EXPECT_EQ(after_parent2_move.left, after_reparent.left + 30);
  EXPECT_EQ(after_parent2_move.top, after_reparent.top + 25);
}

TEST_F(WindowManagerV2Test, OnPreEngineRestartSilencesDestroyMessages) {
  static bool saw_destroy_after_restart = false;
  saw_destroy_after_restart = false;

  flutter::WindowingInitRequest init_request{
      .on_message =
          [](flutter::WindowsMessage* message) {
            if (message->message == WM_DESTROY) {
              saw_destroy_after_restart = true;
            }
          },
  };
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  CreateParentWindow();
  EXPECT_EQ(window_manager()->active_window_count(), 1u);

  window_manager()->OnPreEngineRestart();
  EXPECT_EQ(window_manager()->active_window_count(), 0u);
  EXPECT_FALSE(saw_destroy_after_restart);
}

TEST_F(WindowManagerV2Test, OnEngineShutdownDeliversDestroyBeforeClearing) {
  static bool saw_destroy_on_shutdown = false;
  saw_destroy_on_shutdown = false;

  flutter::WindowingInitRequest init_request{
      .on_message =
          [](flutter::WindowsMessage* message) {
            if (message->message == WM_DESTROY) {
              saw_destroy_on_shutdown = true;
            }
          },
  };
  InternalFlutterWindows_WindowManager_Initialize(engine_id(), &init_request);

  CreateParentWindow();
  EXPECT_EQ(window_manager()->active_window_count(), 1u);

  window_manager()->OnEngineShutdown();
  EXPECT_EQ(window_manager()->active_window_count(), 0u);
  EXPECT_TRUE(saw_destroy_on_shutdown);
}

TEST_F(WindowManagerV2Test,
       UpdateTooltipAndPopupPositionOnRegularDialogSatelliteAreNoOps) {
  HWND const regular_hwnd = CreateParentWindow();
  ASSERT_NE(regular_hwnd, nullptr);

  flutter::DialogWindowCreationRequest dialog_req{
      .preferred_size = {.has_preferred_view_size = true,
                         .preferred_view_width = 300,
                         .preferred_view_height = 200},
      .preferred_constraints = {.has_view_constraints = false},
      .title = L"Dialog",
      .parent_or_null = nullptr,
      .sized_to_content = false,
      .resizable = false,
  };
  HWND const dialog_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
          engine_id(), InternalFlutterWindows_WindowManager_CreateDialogWindow(
                           engine_id(), &dialog_req));
  ASSERT_NE(dialog_hwnd, nullptr);

  flutter::SatelliteWindowCreationRequest sat_req{
      .preferred_size = {.has_preferred_view_size = true,
                         .preferred_view_width = 200,
                         .preferred_view_height = 150},
      .preferred_constraints = {.has_view_constraints = false},
      .parent = regular_hwnd,
      .get_position_callback = OffsetPositionCallback,
      .title = L"Satellite",
      .sized_to_content = false,
      .resizable = true,
  };
  HWND const sat_hwnd =
      InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
          engine_id(),
          InternalFlutterWindows_WindowManager_CreateSatelliteWindow(
              engine_id(), &sat_req));
  ASSERT_NE(sat_hwnd, nullptr);

  RECT regular_before = {};
  RECT dialog_before = {};
  RECT sat_before = {};
  ::GetWindowRect(regular_hwnd, &regular_before);
  ::GetWindowRect(dialog_hwnd, &dialog_before);
  ::GetWindowRect(sat_hwnd, &sat_before);

  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(regular_hwnd);
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(dialog_hwnd);
  InternalFlutterWindows_WindowManager_UpdateTooltipPosition(sat_hwnd);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(regular_hwnd);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(dialog_hwnd);
  InternalFlutterWindows_WindowManager_UpdatePopupPosition(sat_hwnd);

  RECT regular_after = {};
  RECT dialog_after = {};
  RECT sat_after = {};
  ::GetWindowRect(regular_hwnd, &regular_after);
  ::GetWindowRect(dialog_hwnd, &dialog_after);
  ::GetWindowRect(sat_hwnd, &sat_after);

  EXPECT_TRUE(::EqualRect(&regular_before, &regular_after));
  EXPECT_TRUE(::EqualRect(&dialog_before, &dialog_after));
  EXPECT_TRUE(::EqualRect(&sat_before, &sat_after));
}

}  // namespace
}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
