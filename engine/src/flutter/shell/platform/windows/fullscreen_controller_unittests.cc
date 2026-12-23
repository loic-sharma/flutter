// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/fullscreen_controller.h"

#include <cstring>
#include <memory>

#include "flutter/shell/platform/windows/display_manager.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

using ::testing::_;
using ::testing::DoAll;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::SetArgPointee;

LONG Width(const RECT& rect) {
  return rect.right - rect.left;
}

LONG Height(const RECT& rect) {
  return rect.bottom - rect.top;
}

class ScopedTestWindow {
 public:
  ScopedTestWindow(int x, int y, int width, int height) {
    hwnd_ = CreateWindowEx(0, L"STATIC", L"FullscreenControllerTest",
                           WS_OVERLAPPEDWINDOW, x, y, width, height, nullptr,
                           nullptr, GetModuleHandle(nullptr), nullptr);
  }

  ~ScopedTestWindow() {
    if (hwnd_) {
      DestroyWindow(hwnd_);
    }
  }

  HWND hwnd() const { return hwnd_; }

 private:
  HWND hwnd_ = nullptr;
};

}  // namespace

TEST(FullscreenControllerTest, AdjustAlongAxisFitsWithinDestination) {
  LONG origin = 20;
  LONG size = 50;
  FullscreenController::AdjustAlongAxis(0, 100, &origin, &size);
  EXPECT_EQ(origin, 20);
  EXPECT_EQ(size, 50);
}

TEST(FullscreenControllerTest, AdjustAlongAxisClampsLeftAndRightOverhangs) {
  LONG origin = -15;
  LONG size = 40;
  FullscreenController::AdjustAlongAxis(0, 100, &origin, &size);
  EXPECT_EQ(origin, 0);
  EXPECT_EQ(size, 40);

  origin = 80;
  size = 40;
  FullscreenController::AdjustAlongAxis(0, 100, &origin, &size);
  EXPECT_EQ(origin, 60);
  EXPECT_EQ(size, 40);
}

TEST(FullscreenControllerTest, AdjustAlongAxisShrinksOversizedSegment) {
  LONG origin = 50;
  LONG size = 200;
  FullscreenController::AdjustAlongAxis(10, 100, &origin, &size);
  EXPECT_EQ(origin, 10);
  EXPECT_EQ(size, 100);

  // Null pointer arguments are safely ignored.
  FullscreenController::AdjustAlongAxis(0, 100, nullptr, &size);
  FullscreenController::AdjustAlongAxis(0, 100, &origin, nullptr);
}

TEST(FullscreenControllerTest, AdjustToFitMultiMonitorBounds) {
  RECT monitor_work = {-1920, 0, 0, 1040};
  RECT oversized_child = {-2100, -50, 200, 1200};
  RECT adjusted =
      FullscreenController::AdjustToFit(monitor_work, oversized_child);
  EXPECT_EQ(adjusted.left, -1920);
  EXPECT_EQ(adjusted.top, 0);
  EXPECT_EQ(adjusted.right, 0);
  EXPECT_EQ(adjusted.bottom, 1040);

  RECT overhanging_child = {-200, 800, 100, 1100};
  RECT shifted =
      FullscreenController::AdjustToFit(monitor_work, overhanging_child);
  EXPECT_EQ(shifted.left, -300);
  EXPECT_EQ(shifted.top, 740);
  EXPECT_EQ(shifted.right, 0);
  EXPECT_EQ(shifted.bottom, 1040);
}

TEST(FullscreenControllerTest, NullWindowAndNoOpTransitions) {
  FullscreenController controller;
  NiceMock<MockWindowsProcTable> win32;

  EXPECT_FALSE(controller.GetFullscreen());

  EXPECT_CALL(win32, GetMonitorInfoW(_, _)).Times(0);
  controller.SetFullscreen(nullptr, nullptr, &win32, true, std::nullopt);
  EXPECT_FALSE(controller.GetFullscreen());

  ScopedTestWindow window(100, 100, 400, 300);
  ASSERT_NE(window.hwnd(), nullptr);
  controller.SetFullscreen(window.hwnd(), nullptr, &win32, false, std::nullopt);
  EXPECT_FALSE(controller.GetFullscreen());
}

TEST(FullscreenControllerTest, EnterFullscreenAbortsWhenGetMonitorInfoFails) {
  ScopedTestWindow window(120, 140, 640, 480);
  ASSERT_NE(window.hwnd(), nullptr);

  const LONG original_style = GetWindowLong(window.hwnd(), GWL_STYLE);
  RECT original_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &original_rect));

  NiceMock<MockWindowsProcTable> win32;
  EXPECT_CALL(win32, GetMonitorInfoW(_, _)).WillOnce(Return(FALSE));

  FullscreenController controller;
  controller.SetFullscreen(window.hwnd(), nullptr, &win32, true, std::nullopt);

  EXPECT_FALSE(controller.GetFullscreen());
  EXPECT_EQ(GetWindowLong(window.hwnd(), GWL_STYLE), original_style);
  RECT after_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &after_rect));
  EXPECT_TRUE(EqualRect(&after_rect, &original_rect));
}

TEST(FullscreenControllerTest, EnterUpdateGeometryAndExitFullscreen) {
  ScopedTestWindow window(100, 100, 640, 480);
  ASSERT_NE(window.hwnd(), nullptr);

  MONITORINFO monitor_info = {};
  monitor_info.cbSize = sizeof(monitor_info);
  monitor_info.rcMonitor = {0, 0, 1920, 1080};
  monitor_info.rcWork = {0, 0, 1920, 1040};

  NiceMock<MockWindowsProcTable> win32;
  EXPECT_CALL(win32, GetMonitorInfoW(_, _))
      .WillRepeatedly(DoAll(SetArgPointee<1>(monitor_info), Return(TRUE)));

  FullscreenController controller;
  controller.SetFullscreen(window.hwnd(), nullptr, &win32, true, std::nullopt);

  EXPECT_TRUE(controller.GetFullscreen());
  EXPECT_EQ(GetWindowLong(window.hwnd(), GWL_STYLE) & WS_CAPTION, 0L);

  RECT fs_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &fs_rect));
  EXPECT_EQ(Width(fs_rect), 1920);
  EXPECT_EQ(Height(fs_rect), 1080);

  controller.UpdateSavedWindowGeometry(
      ActualWindowSize{.width = 500, .height = 400}, 520, 430);
  EXPECT_EQ(controller.saved_window_info().client_size.width, 500);
  EXPECT_EQ(controller.saved_window_info().client_size.height, 400);
  EXPECT_EQ(Width(controller.saved_window_info().rect), 520);
  EXPECT_EQ(Height(controller.saved_window_info().rect), 430);

  controller.SetFullscreen(window.hwnd(), nullptr, &win32, false, std::nullopt);

  EXPECT_FALSE(controller.GetFullscreen());
  EXPECT_NE(GetWindowLong(window.hwnd(), GWL_STYLE) & WS_CAPTION, 0L);
  RECT restored_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &restored_rect));
  EXPECT_EQ(Width(restored_rect), 520);
  EXPECT_EQ(Height(restored_rect), 430);
}

TEST(FullscreenControllerTest, ExitFullscreenHandlesGetMonitorInfoFailure) {
  ScopedTestWindow window(100, 100, 640, 480);
  ASSERT_NE(window.hwnd(), nullptr);

  RECT original_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &original_rect));

  MONITORINFO monitor_info = {};
  monitor_info.cbSize = sizeof(monitor_info);
  monitor_info.rcMonitor = {0, 0, 1920, 1080};
  monitor_info.rcWork = {0, 0, 1920, 1040};

  NiceMock<MockWindowsProcTable> win32;
  EXPECT_CALL(win32, GetMonitorInfoW(_, _))
      .WillOnce(DoAll(SetArgPointee<1>(monitor_info), Return(TRUE)))
      .WillOnce(Return(FALSE));

  FullscreenController controller;
  controller.SetFullscreen(window.hwnd(), nullptr, &win32, true, std::nullopt);
  ASSERT_TRUE(controller.GetFullscreen());

  controller.SetFullscreen(window.hwnd(), nullptr, &win32, false, std::nullopt);
  EXPECT_FALSE(controller.GetFullscreen());

  RECT restored_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &restored_rect));
  EXPECT_EQ(Width(restored_rect), Width(original_rect));
  EXPECT_EQ(Height(restored_rect), Height(original_rect));
}

TEST(FullscreenControllerTest, ExitFullscreenAdjustsToFitChangedWorkArea) {
  ScopedTestWindow window(700, 500, 400, 300);
  ASSERT_NE(window.hwnd(), nullptr);

  MONITORINFO initial_info = {};
  initial_info.cbSize = sizeof(initial_info);
  initial_info.rcMonitor = {0, 0, 1920, 1080};
  initial_info.rcWork = {0, 0, 1920, 1040};

  MONITORINFO shrunk_info = {};
  shrunk_info.cbSize = sizeof(shrunk_info);
  shrunk_info.rcMonitor = {0, 0, 800, 600};
  shrunk_info.rcWork = {0, 0, 800, 600};

  NiceMock<MockWindowsProcTable> win32;
  EXPECT_CALL(win32, GetMonitorInfoW(_, _))
      .WillOnce(DoAll(SetArgPointee<1>(initial_info), Return(TRUE)))
      .WillOnce(DoAll(SetArgPointee<1>(shrunk_info), Return(TRUE)));

  FullscreenController controller;
  controller.SetFullscreen(window.hwnd(), nullptr, &win32, true, std::nullopt);
  ASSERT_TRUE(controller.GetFullscreen());

  controller.SetFullscreen(window.hwnd(), nullptr, &win32, false, std::nullopt);
  EXPECT_FALSE(controller.GetFullscreen());

  RECT restored_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &restored_rect));
  EXPECT_LE(restored_rect.right, 800);
  EXPECT_LE(restored_rect.bottom, 600);
}

class FullscreenControllerDisplayTest : public WindowsTest {};

TEST_F(FullscreenControllerDisplayTest,
       SetFullscreenWithDisplayIdUsesMatchingMonitor) {
  auto win32 = std::make_shared<NiceMock<MockWindowsProcTable>>();
  FlutterWindowsEngineBuilder builder(GetContext());
  builder.SetWindowsProcTable(win32);
  std::unique_ptr<FlutterWindowsEngine> engine = builder.Build();

  HMONITOR mock_monitor = reinterpret_cast<HMONITOR>(0x1234);
  MONITORINFOEXW monitor_ex = {};
  monitor_ex.cbSize = sizeof(MONITORINFOEXW);
  monitor_ex.rcMonitor = {100, 50, 1100, 850};
  monitor_ex.rcWork = {100, 50, 1100, 810};
  wcscpy_s(monitor_ex.szDevice, L"\\\\.\\DISPLAY_TEST");

  MONITORINFO monitor_info = {};
  monitor_info.cbSize = sizeof(MONITORINFO);
  monitor_info.rcMonitor = monitor_ex.rcMonitor;
  monitor_info.rcWork = monitor_ex.rcWork;

  EXPECT_CALL(*win32, EnumDisplayMonitors(nullptr, nullptr, _, _))
      .WillRepeatedly(
          [&](HDC, LPCRECT, MONITORENUMPROC lpfnEnum, LPARAM dwData) {
            lpfnEnum(mock_monitor, nullptr, &monitor_ex.rcMonitor, dwData);
            return TRUE;
          });
  EXPECT_CALL(*win32, EnumDisplaySettings(_, _, _))
      .WillRepeatedly(Return(TRUE));
  EXPECT_CALL(*win32, GetDpiForMonitor(mock_monitor, _))
      .WillRepeatedly(Return(96));
  EXPECT_CALL(*win32, GetMonitorInfoW(mock_monitor, _))
      .WillRepeatedly([&](HMONITOR, LPMONITORINFO lpmi) {
        if (lpmi->cbSize == sizeof(MONITORINFOEXW)) {
          *reinterpret_cast<MONITORINFOEXW*>(lpmi) = monitor_ex;
        } else {
          *lpmi = monitor_info;
        }
        return TRUE;
      });
  EXPECT_CALL(*win32, GetMonitorInfoW(::testing::Ne(mock_monitor), _))
      .WillRepeatedly(DoAll(SetArgPointee<1>(monitor_info), Return(TRUE)));

  auto display_manager = std::make_unique<DisplayManagerWin32>(engine.get());
  ScopedTestWindow window(10, 10, 300, 200);
  ASSERT_NE(window.hwnd(), nullptr);

  FullscreenController controller;
  controller.SetFullscreen(
      window.hwnd(), display_manager.get(), win32.get(), true,
      reinterpret_cast<FlutterEngineDisplayId>(mock_monitor));

  EXPECT_TRUE(controller.GetFullscreen());
  RECT fs_rect = {};
  ASSERT_TRUE(GetWindowRect(window.hwnd(), &fs_rect));
  EXPECT_EQ(fs_rect.left, 100);
  EXPECT_EQ(fs_rect.top, 50);
  EXPECT_EQ(Width(fs_rect), 1000);
  EXPECT_EQ(Height(fs_rect), 800);
}

}  // namespace testing
}  // namespace flutter
