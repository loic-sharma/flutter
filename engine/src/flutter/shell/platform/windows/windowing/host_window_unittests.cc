// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/host_window.h"

#include <dwmapi.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/platform/dpi_utils.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/win32_window.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::AtLeast;
using ::testing::NiceMock;

class MockWindowsProcTable : public WindowsProcTable {
 public:
  MOCK_METHOD(BOOL, EnableNonClientDpiScaling, (HWND hwnd), (const, override));
  MOCK_METHOD(
      HRESULT,
      DwmSetWindowAttribute,
      (HWND hwnd, DWORD dwAttribute, LPCVOID pvAttribute, DWORD cbAttribute),
      (const, override));
  MOCK_METHOD(
      BOOL,
      AdjustWindowRectExForDpi,
      (LPRECT lpRect, DWORD dwStyle, BOOL bMenu, DWORD dwExStyle, UINT dpi),
      (const, override));
  MOCK_METHOD(int, GetSystemMetrics, (int nIndex), (const, override));
  MOCK_METHOD(BOOL,
              GetMonitorInfo,
              (HMONITOR hMonitor, LPMONITORINFO lpmi),
              (const, override));
};

std::shared_ptr<NiceMock<MockWindowsProcTable>> CreatePermissiveProcTable() {
  auto table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  ON_CALL(*table, EnableNonClientDpiScaling(_))
      .WillByDefault(
          [](HWND hwnd) -> BOOL { return ::EnableNonClientDpiScaling(hwnd); });
  ON_CALL(*table, DwmSetWindowAttribute(_, _, _, _))
      .WillByDefault([](HWND hwnd, DWORD attr, LPCVOID val, DWORD cb) {
        return ::DwmSetWindowAttribute(hwnd, attr, val, cb);
      });
  ON_CALL(*table, AdjustWindowRectExForDpi(_, _, _, _, _))
      .WillByDefault([](LPRECT lpRect, DWORD dwStyle, BOOL bMenu,
                        DWORD dwExStyle, UINT dpi) -> BOOL {
        return ::AdjustWindowRectExForDpi(lpRect, dwStyle, bMenu, dwExStyle,
                                          dpi);
      });
  ON_CALL(*table, GetSystemMetrics(_)).WillByDefault([](int nIndex) -> int {
    return ::GetSystemMetrics(nIndex);
  });
  ON_CALL(*table, GetMonitorInfo(_, _))
      .WillByDefault([](HMONITOR hMonitor, LPMONITORINFO lpmi) -> BOOL {
        return ::GetMonitorInfoW(hMonitor, lpmi);
      });
  return table;
}

class RecordingDelegate : public HostWindowDelegate {
 public:
  std::optional<LRESULT> OnMessage(HostWindow* window,
                                   HWND hwnd,
                                   UINT message,
                                   WPARAM wparam,
                                   LPARAM lparam) override {
    messages.push_back(message);
    if (intercept_message.has_value() && message == *intercept_message) {
      return intercept_result;
    }
    return std::nullopt;
  }

  std::optional<LRESULT> OnTopLevelWindowProc(HWND hwnd,
                                              UINT message,
                                              WPARAM wparam,
                                              LPARAM lparam) override {
    top_level_messages.push_back(message);
    return std::nullopt;
  }

  void OnWindowDestroyed(HostWindow* window, HWND hwnd) override {
    destroyed_windows.push_back(hwnd);
  }

  void OnShow(HostWindow* window, HWND hwnd) override {
    shown_windows.push_back(hwnd);
  }

  void OnFocus(HostWindow* window, HWND hwnd) override {
    focused_windows.push_back(hwnd);
  }

  std::vector<UINT> messages;
  std::vector<UINT> top_level_messages;
  std::vector<HWND> destroyed_windows;
  std::vector<HWND> shown_windows;
  std::vector<HWND> focused_windows;
  std::optional<UINT> intercept_message;
  LRESULT intercept_result = 0;
};

class HostWindowTest : public ::testing::Test {
 protected:
  void SetUp() override {
    task_runner_ = std::make_unique<PlatformTaskRunner>(
        []() -> uint64_t {
          return static_cast<uint64_t>(
              std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now().time_since_epoch())
                  .count());
        },
        [](const FlutterTask*) {});
  }

  void TearDown() override {
    if (task_runner_) {
      task_runner_->Shutdown();
    }
  }

  HostWindowCreationConfig MakeConfig(WindowArchetype archetype,
                                      std::shared_ptr<WindowsProcTable> win32,
                                      HostWindowDelegate* delegate = nullptr) {
    HostWindowCreationConfig config;
    config.archetype = archetype;
    config.delegate = delegate;
    config.task_runner = task_runner_.get();
    config.windows_proc_table = std::move(win32);
    config.box_constraints = flutter::BoxConstraints(flutter::Size(100, 80),
                                                     flutter::Size(800, 600));
    config.initial_window_rect =
        flutter::Rect(flutter::Point(50, 50), flutter::Size(400, 300));
    config.title = L"TestWindow";
    return config;
  }

  std::unique_ptr<PlatformTaskRunner> task_runner_;
};

TEST_F(HostWindowTest, ArchetypePolicyComposition) {
  auto win32 = CreatePermissiveProcTable();

  auto regular =
      HostWindow::Create(MakeConfig(WindowArchetype::kRegular, win32));
  ASSERT_NE(regular, nullptr);
  EXPECT_NE(regular->sizing_policy(), nullptr);
  EXPECT_NE(regular->chrome_policy(), nullptr);
  EXPECT_NE(regular->fullscreen_policy(), nullptr);
  EXPECT_EQ(regular->modal_policy(), nullptr);
  EXPECT_EQ(regular->positioning_policy(), nullptr);

  auto dialog_cfg = MakeConfig(WindowArchetype::kDialog, win32);
  dialog_cfg.owner_window = regular->GetWindowHandle();
  auto dialog = HostWindow::Create(dialog_cfg);
  ASSERT_NE(dialog, nullptr);
  EXPECT_NE(dialog->sizing_policy(), nullptr);
  EXPECT_NE(dialog->modal_policy(), nullptr);
  EXPECT_EQ(dialog->fullscreen_policy(), nullptr);
  EXPECT_EQ(dialog->positioning_policy(), nullptr);

  auto tooltip_cfg = MakeConfig(WindowArchetype::kTooltip, win32);
  tooltip_cfg.owner_window = regular->GetWindowHandle();
  auto tooltip = HostWindow::Create(tooltip_cfg);
  ASSERT_NE(tooltip, nullptr);
  ASSERT_NE(tooltip->positioning_policy(), nullptr);
  EXPECT_EQ(tooltip->positioning_policy()->mode(),
            PositioningPolicy::Mode::kTooltip);
  EXPECT_EQ(tooltip->modal_policy(), nullptr);
  EXPECT_EQ(tooltip->fullscreen_policy(), nullptr);

  auto popup_cfg = MakeConfig(WindowArchetype::kPopup, win32);
  popup_cfg.owner_window = regular->GetWindowHandle();
  auto popup = HostWindow::Create(popup_cfg);
  ASSERT_NE(popup, nullptr);
  ASSERT_NE(popup->positioning_policy(), nullptr);
  EXPECT_EQ(popup->positioning_policy()->mode(),
            PositioningPolicy::Mode::kPopup);

  auto sat_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  sat_cfg.owner_window = regular->GetWindowHandle();
  auto satellite = HostWindow::Create(sat_cfg);
  ASSERT_NE(satellite, nullptr);
  ASSERT_NE(satellite->positioning_policy(), nullptr);
  EXPECT_EQ(satellite->positioning_policy()->mode(),
            PositioningPolicy::Mode::kSatellite);
}

TEST_F(HostWindowTest, WmNcCreateBindsUserDataAndIgnoresPreNcCreateMessages) {
  auto win32 = CreatePermissiveProcTable();
  EXPECT_CALL(*win32, EnableNonClientDpiScaling(_)).Times(AtLeast(1));
  EXPECT_CALL(*win32, DwmSetWindowAttribute(_, 20, _, _)).Times(AtLeast(1));

  RecordingDelegate delegate;
  auto window = HostWindow::Create(
      MakeConfig(WindowArchetype::kRegular, win32, &delegate));
  ASSERT_NE(window, nullptr);
  HWND hwnd = window->GetWindowHandle();
  ASSERT_NE(hwnd, nullptr);
  EXPECT_EQ(HostWindow::GetThisFromHandle(hwnd), window.get());

  // Simulate an early pre-WM_NCCREATE message where GWLP_USERDATA is null,
  // verifying WndProc safely falls through to DefWindowProc without crashing.
  WNDPROC wnd_proc =
      reinterpret_cast<WNDPROC>(::GetWindowLongPtrW(hwnd, GWLP_WNDPROC));
  ASSERT_NE(wnd_proc, nullptr);
  ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
  MINMAXINFO mmi = {};
  mmi.ptMinTrackSize = {10, 10};
  mmi.ptMaxTrackSize = {2000, 2000};
  EXPECT_EQ(wnd_proc(hwnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mmi)),
            0);

  // Rebind and destroy cleanly.
  ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(window.get()));
  window->Destroy();
  EXPECT_EQ(HostWindow::GetThisFromHandle(hwnd), nullptr);
  ASSERT_EQ(delegate.destroyed_windows.size(), 1u);
  EXPECT_EQ(delegate.destroyed_windows[0], hwnd);
}

TEST_F(HostWindowTest, ModalChainEnableDisableAndActivationRedirection) {
  auto win32 = CreatePermissiveProcTable();
  RecordingDelegate owner_delegate;
  auto owner = HostWindow::Create(
      MakeConfig(WindowArchetype::kRegular, win32, &owner_delegate));
  ASSERT_NE(owner, nullptr);
  EXPECT_TRUE(::IsWindowEnabled(owner->GetWindowHandle()));

  // First modal dialog disables owner.
  auto dialog1_cfg = MakeConfig(WindowArchetype::kDialog, win32);
  dialog1_cfg.owner_window = owner->GetWindowHandle();
  auto dialog1 = HostWindow::Create(dialog1_cfg);
  ASSERT_NE(dialog1, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner->GetWindowHandle()));
  EXPECT_TRUE(::IsWindowEnabled(dialog1->GetWindowHandle()));

  // Owned dialog disables SC_CLOSE on system menu.
  HMENU sys_menu = ::GetSystemMenu(dialog1->GetWindowHandle(), FALSE);
  if (sys_menu) {
    UINT const state = ::GetMenuState(sys_menu, SC_CLOSE, MF_BYCOMMAND);
    EXPECT_NE(state & (MF_GRAYED | MF_DISABLED), 0u);
  }

  // Second modal dialog chained from dialog1 disables both owner and dialog1.
  auto dialog2_cfg = MakeConfig(WindowArchetype::kDialog, win32);
  dialog2_cfg.owner_window = dialog1->GetWindowHandle();
  auto dialog2 = HostWindow::Create(dialog2_cfg);
  ASSERT_NE(dialog2, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner->GetWindowHandle()));
  EXPECT_FALSE(::IsWindowEnabled(dialog1->GetWindowHandle()));
  EXPECT_TRUE(::IsWindowEnabled(dialog2->GetWindowHandle()));

  EXPECT_EQ(ModalPolicy::FindFirstEnabledDescendant(owner->GetWindowHandle()),
            dialog2.get());

  // Destroying dialog2 re-enables dialog1 and focuses dialog1.
  dialog2->Destroy();
  dialog2.reset();
  EXPECT_FALSE(::IsWindowEnabled(owner->GetWindowHandle()));
  EXPECT_TRUE(::IsWindowEnabled(dialog1->GetWindowHandle()));

  // Destroying dialog1 re-enables owner and triggers owner's OnFocus callback.
  dialog1->Destroy();
  dialog1.reset();
  EXPECT_TRUE(::IsWindowEnabled(owner->GetWindowHandle()));
  EXPECT_FALSE(owner_delegate.focused_windows.empty());
}

TEST_F(HostWindowTest, FullscreenTransitionsAndDialogNoOp) {
  auto win32 = CreatePermissiveProcTable();
  std::vector<std::pair<HWND, bool>> taskbar_calls;

  auto reg_cfg = MakeConfig(WindowArchetype::kRegular, win32);
  reg_cfg.taskbar_hook = [&](HWND hwnd, bool fullscreen) {
    taskbar_calls.emplace_back(hwnd, fullscreen);
  };
  auto regular = HostWindow::Create(reg_cfg);
  ASSERT_NE(regular, nullptr);
  HWND reg_hwnd = regular->GetWindowHandle();

  DWORD const original_style =
      static_cast<DWORD>(::GetWindowLongW(reg_hwnd, GWL_STYLE));
  EXPECT_NE(original_style & WS_CAPTION, 0u);
  EXPECT_FALSE(regular->GetFullscreen());

  regular->SetFullscreen(true, std::nullopt);
  EXPECT_TRUE(regular->GetFullscreen());
  DWORD const fs_style =
      static_cast<DWORD>(::GetWindowLongW(reg_hwnd, GWL_STYLE));
  EXPECT_EQ(fs_style & (WS_CAPTION | WS_THICKFRAME), 0u);
  ASSERT_EQ(taskbar_calls.size(), 1u);
  EXPECT_TRUE(taskbar_calls[0].second);

  // Min/max tracking skips constraint clamping while in fullscreen.
  MINMAXINFO fs_mmi = {};
  fs_mmi.ptMaxTrackSize = {20000, 20000};
  EXPECT_FALSE(
      regular->sizing_policy()
          ->HandleGetMinMaxInfo(reg_hwnd, &fs_mmi, regular->GetFullscreen())
          .has_value());

  regular->SetFullscreen(false, std::nullopt);
  EXPECT_FALSE(regular->GetFullscreen());
  DWORD const restored_style =
      static_cast<DWORD>(::GetWindowLongW(reg_hwnd, GWL_STYLE));
  EXPECT_EQ(restored_style & (WS_CAPTION | WS_THICKFRAME),
            original_style & (WS_CAPTION | WS_THICKFRAME));
  ASSERT_EQ(taskbar_calls.size(), 2u);
  EXPECT_FALSE(taskbar_calls[1].second);

  // SetContentSize & SetConstraints while fullscreen update SavedWindowInfo and
  // apply upon exiting fullscreen.
  regular->SetFullscreen(true, std::nullopt);
  flutter::WindowSizeRequest new_size{
      .has_preferred_view_size = true,
      .preferred_view_width = 500,
      .preferred_view_height = 420,
  };
  regular->SetContentSize(new_size);
  flutter::WindowConstraints new_constraints{
      .has_view_constraints = true,
      .view_min_width = 0,
      .view_min_height = 0,
      .view_max_width = 450,
      .view_max_height = 350,
  };
  regular->SetConstraints(new_constraints);
  regular->SetFullscreen(false, std::nullopt);
  flutter::ActualWindowSize const restored_content =
      HostWindow::GetWindowContentSize(reg_hwnd);
  EXPECT_NEAR(restored_content.width, 450.0, 2.0);
  EXPECT_NEAR(restored_content.height, 350.0, 2.0);

  // Dialog does not support fullscreen.
  auto dialog = HostWindow::Create(MakeConfig(WindowArchetype::kDialog, win32));
  ASSERT_NE(dialog, nullptr);
  dialog->SetFullscreen(true, std::nullopt);
  EXPECT_FALSE(dialog->GetFullscreen());
}

TEST_F(HostWindowTest, SizingConstraintsAndCrossThreadDidUpdateViewSizeSafety) {
  auto win32 = CreatePermissiveProcTable();
  auto cfg = MakeConfig(WindowArchetype::kRegular, win32);
  cfg.box_constraints =
      flutter::BoxConstraints(flutter::Size(200, 150), flutter::Size(500, 400));
  cfg.sized_to_content = true;
  cfg.resizable = true;

  auto regular = HostWindow::Create(cfg);
  ASSERT_NE(regular, nullptr);
  HWND hwnd = regular->GetWindowHandle();

  bool stopped_sized_to_content = false;
  regular->sizing_policy()->SetCallbacks(
      [&]() { stopped_sized_to_content = true; }, []() {}, nullptr);

  // WM_GETMINMAXINFO populates min/max track sizes respecting DPI and chrome.
  MINMAXINFO mmi = {};
  mmi.ptMinTrackSize = {0, 0};
  mmi.ptMaxTrackSize = {10000, 10000};
  auto mmi_result = regular->sizing_policy()->HandleGetMinMaxInfo(
      hwnd, &mmi, /*is_fullscreen=*/false);
  ASSERT_TRUE(mmi_result.has_value());
  EXPECT_GE(mmi.ptMinTrackSize.x, 200);
  EXPECT_GE(mmi.ptMinTrackSize.y, 150);
  EXPECT_LE(mmi.ptMaxTrackSize.x, 600);
  EXPECT_LE(mmi.ptMaxTrackSize.y, 500);

  // Simulate raster-thread DidUpdateViewSize -> TaskRunner -> ApplyContentSize.
  UINT const dpi = GetDpiForHWND(hwnd);
  double const dpr =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  size_t const target_phys_w = static_cast<size_t>(320.0 * dpr);
  size_t const target_phys_h = static_cast<size_t>(240.0 * dpr);

  std::thread raster_thread(
      [&]() { regular->DidUpdateViewSize(target_phys_w, target_phys_h); });
  raster_thread.join();

  task_runner_->ProcessTasks();
  EXPECT_TRUE(stopped_sized_to_content);
  EXPECT_FALSE(regular->sizing_policy()->is_sized_to_content());

  flutter::ActualWindowSize const content =
      HostWindow::GetWindowContentSize(hwnd);
  EXPECT_NEAR(content.width, 320.0, 2.0);
  EXPECT_NEAR(content.height, 240.0, 2.0);

  // Verify posting from a background thread and destroying HostWindow before
  // ProcessTasks runs is completely safe (alive_token_ cancels the task).
  std::thread second_raster_thread([&]() {
    regular->DidUpdateViewSize(target_phys_w + 50, target_phys_h + 50);
  });
  second_raster_thread.join();

  regular->Destroy();
  regular.reset();
  task_runner_->ProcessTasks();
}

TEST_F(HostWindowTest, PositioningPopupTooltipAndSatelliteCycleGuard) {
  auto win32 = CreatePermissiveProcTable();
  auto parent =
      HostWindow::Create(MakeConfig(WindowArchetype::kRegular, win32));
  ASSERT_NE(parent, nullptr);

  static bool callback_invoked = false;
  callback_invoked = false;
  auto pos_cb = [](const flutter::WindowSize& child_size,
                   const flutter::WindowRect& parent_rect,
                   const flutter::WindowRect& work_area,
                   flutter::WindowRect& result) {
    callback_invoked = true;
    result = {parent_rect.left + 10, parent_rect.top + 20, 120, 90};
  };

  auto tooltip_cfg = MakeConfig(WindowArchetype::kTooltip, win32);
  tooltip_cfg.owner_window = parent->GetWindowHandle();
  tooltip_cfg.get_position_callback = pos_cb;
  auto tooltip = HostWindow::Create(tooltip_cfg);
  ASSERT_NE(tooltip, nullptr);
  EXPECT_EQ(::SendMessageW(tooltip->GetWindowHandle(), WM_MOUSEACTIVATE, 0, 0),
            MA_NOACTIVATE);
  EXPECT_EQ(::SendMessageW(tooltip->GetWindowHandle(), WM_NCACTIVATE, 0, 0),
            TRUE);
  tooltip->UpdatePosition();
  EXPECT_TRUE(callback_invoked);

  auto sat_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  sat_cfg.owner_window = parent->GetWindowHandle();
  sat_cfg.get_position_callback = pos_cb;
  auto satellite = HostWindow::Create(sat_cfg);
  ASSERT_NE(satellite, nullptr);

  // Attempting to reparent a satellite to itself must be rejected safely.
  satellite->SetSatelliteParent(satellite->GetWindowHandle());
  EXPECT_EQ(satellite->positioning_policy()->parent(),
            parent->GetWindowHandle());

  // OnFirstFrame runs one-shot placement.
  callback_invoked = false;
  satellite->OnFirstFrame();
  EXPECT_TRUE(callback_invoked);
  EXPECT_TRUE(satellite->positioning_policy()->initial_position_applied());
  callback_invoked = false;
  satellite->OnFirstFrame();
  EXPECT_FALSE(callback_invoked);
}

TEST_F(HostWindowTest, ChromeCaptionHangWorkaroundAndMessageDelegation) {
  auto win32 = CreatePermissiveProcTable();
  RecordingDelegate delegate;
  delegate.intercept_message = WM_USER + 42;
  delegate.intercept_result = 777;

  auto regular = HostWindow::Create(
      MakeConfig(WindowArchetype::kRegular, win32, &delegate));
  ASSERT_NE(regular, nullptr);
  HWND hwnd = regular->GetWindowHandle();

  EXPECT_EQ(::SendMessageW(hwnd, WM_USER + 42, 0, 0), 777);

  // WM_NCLBUTTONDOWN with HTCAPTION posts a synthetic WM_MOUSEMOVE.
  regular->chrome_policy()->HandleMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
  MSG msg = {};
  EXPECT_TRUE(
      ::PeekMessageW(&msg, hwnd, WM_MOUSEMOVE, WM_MOUSEMOVE, PM_REMOVE));
}

TEST_F(HostWindowTest, GetThisFromHandleRejectsNonHostWindowHandles) {
  auto win32 = CreatePermissiveProcTable();
  Win32Window child_window(win32);
  ASSERT_TRUE(child_window.InitializeChild("FLUTTERVIEW", 100, 100));
  HWND child_hwnd = child_window.GetWindowHandle();
  ASSERT_NE(child_hwnd, nullptr);

  // Win32Window stores its own `this` pointer in GWLP_USERDATA.
  // HostWindow::GetThisFromHandle must check the window class name and return
  // nullptr instead of type-confusing a Win32Window* for a HostWindow*.
  EXPECT_EQ(HostWindow::GetThisFromHandle(child_hwnd), nullptr);

  HWND static_hwnd =
      ::CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, nullptr,
                        nullptr, ::GetModuleHandleW(nullptr), nullptr);
  ASSERT_NE(static_hwnd, nullptr);
  ::SetWindowLongPtrW(static_hwnd, GWLP_USERDATA,
                      static_cast<LONG_PTR>(0xDEADBEEF));
  EXPECT_EQ(HostWindow::GetThisFromHandle(static_hwnd), nullptr);
  ::DestroyWindow(static_hwnd);
}

TEST_F(HostWindowTest, MultiHopSatelliteCycleRejection) {
  auto win32 = CreatePermissiveProcTable();
  auto root = HostWindow::Create(MakeConfig(WindowArchetype::kRegular, win32));
  ASSERT_NE(root, nullptr);

  auto outer_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  outer_cfg.owner_window = root->GetWindowHandle();
  auto outer = HostWindow::Create(outer_cfg);
  ASSERT_NE(outer, nullptr);

  auto inner_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  inner_cfg.owner_window = outer->GetWindowHandle();
  auto inner = HostWindow::Create(inner_cfg);
  ASSERT_NE(inner, nullptr);

  auto leaf_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  leaf_cfg.owner_window = inner->GetWindowHandle();
  auto leaf = HostWindow::Create(leaf_cfg);
  ASSERT_NE(leaf, nullptr);

  // Attempting to reparent |outer| to |inner| or |leaf| closes a multi-hop
  // cycle and must be rejected.
  outer->SetSatelliteParent(inner->GetWindowHandle());
  EXPECT_EQ(::GetWindow(outer->GetWindowHandle(), GW_OWNER),
            root->GetWindowHandle());

  outer->SetSatelliteParent(leaf->GetWindowHandle());
  EXPECT_EQ(::GetWindow(outer->GetWindowHandle(), GW_OWNER),
            root->GetWindowHandle());
}

TEST_F(HostWindowTest,
       ModalDialogCloseReEnablesOwnerWithOwnedSatelliteAndTooltip) {
  auto win32 = CreatePermissiveProcTable();
  auto owner = HostWindow::Create(MakeConfig(WindowArchetype::kRegular, win32));
  ASSERT_NE(owner, nullptr);
  HWND owner_hwnd = owner->GetWindowHandle();
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));

  // Owner also owns a non-modal satellite and tooltip.
  auto sat_cfg = MakeConfig(WindowArchetype::kSatellite, win32);
  sat_cfg.owner_window = owner_hwnd;
  auto satellite = HostWindow::Create(sat_cfg);
  ASSERT_NE(satellite, nullptr);

  auto tooltip_cfg = MakeConfig(WindowArchetype::kTooltip, win32);
  tooltip_cfg.owner_window = owner_hwnd;
  auto tooltip = HostWindow::Create(tooltip_cfg);
  ASSERT_NE(tooltip, nullptr);

  // Open a modal dialog on |owner|, disabling |owner|.
  auto dialog_cfg = MakeConfig(WindowArchetype::kDialog, win32);
  dialog_cfg.owner_window = owner_hwnd;
  auto dialog = HostWindow::Create(dialog_cfg);
  ASSERT_NE(dialog, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner_hwnd));

  // Closing the modal dialog must re-enable |owner| even though |satellite| and
  // |tooltip| are still owned by |owner|.
  dialog->Destroy();
  dialog.reset();
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));
}

TEST_F(HostWindowTest,
       ModalDialogDestroyReEnablesOwnerEvenWhenDelegateHandlesWmDestroy) {
  auto win32 = CreatePermissiveProcTable();
  auto owner = HostWindow::Create(MakeConfig(WindowArchetype::kRegular, win32));
  ASSERT_NE(owner, nullptr);
  HWND owner_hwnd = owner->GetWindowHandle();

  RecordingDelegate dialog_delegate;
  dialog_delegate.intercept_message = WM_DESTROY;
  dialog_delegate.intercept_result = 0;
  auto dialog_cfg =
      MakeConfig(WindowArchetype::kDialog, win32, &dialog_delegate);
  dialog_cfg.owner_window = owner_hwnd;
  auto dialog = HostWindow::Create(dialog_cfg);
  ASSERT_NE(dialog, nullptr);
  EXPECT_FALSE(::IsWindowEnabled(owner_hwnd));

  dialog->Destroy();
  dialog.reset();
  EXPECT_TRUE(::IsWindowEnabled(owner_hwnd));
}

TEST_F(HostWindowTest,
       FullscreenRestorePreservesVisibilityWhenShownDuringFullscreen) {
  auto win32 = CreatePermissiveProcTable();
  auto reg_cfg = MakeConfig(WindowArchetype::kRegular, win32);
  reg_cfg.taskbar_hook = [](HWND, bool) {};
  auto regular = HostWindow::Create(reg_cfg);
  ASSERT_NE(regular, nullptr);
  HWND hwnd = regular->GetWindowHandle();
  ASSERT_FALSE(::IsWindowVisible(hwnd));

  // Enter fullscreen while hidden (before first frame), then show the window.
  regular->SetFullscreen(true, std::nullopt);
  ::ShowWindow(hwnd, SW_SHOWNORMAL);
  ASSERT_TRUE(::IsWindowVisible(hwnd));

  // Exiting fullscreen must preserve WS_VISIBLE (crbug.com/1062251 parity).
  regular->SetFullscreen(false, std::nullopt);
  EXPECT_TRUE(::IsWindowVisible(hwnd));
}

}  // namespace
}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
