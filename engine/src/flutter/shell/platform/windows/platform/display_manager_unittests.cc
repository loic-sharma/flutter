// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/display_manager.h"

#include <cstring>
#include <memory>
#include <vector>

#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

using ::testing::_;
using ::testing::DoAll;
using ::testing::NiceMock;
using ::testing::Return;
using ::testing::SetArgPointee;

TEST(DisplayManagerTest, MultipleMonitors) {
  auto mock_proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();

  HMONITOR mock_monitor1 = reinterpret_cast<HMONITOR>(123);
  HMONITOR mock_monitor2 = reinterpret_cast<HMONITOR>(456);

  MONITORINFOEXW monitor_info1 = {};
  monitor_info1.cbSize = sizeof(MONITORINFOEXW);
  monitor_info1.rcMonitor = {0, 0, 1920, 1080};
  monitor_info1.rcWork = {0, 0, 1920, 1080};
  monitor_info1.dwFlags = MONITORINFOF_PRIMARY;
  wcscpy_s(monitor_info1.szDevice, L"\\\\.\\DISPLAY1");

  MONITORINFOEXW monitor_info2 = {};
  monitor_info2.cbSize = sizeof(MONITORINFOEXW);
  monitor_info2.rcMonitor = {1920, 0, 1920 + 2560, 1440};
  monitor_info2.rcWork = {1920, 0, 1920 + 2560, 1440};
  monitor_info2.dwFlags = 0;
  wcscpy_s(monitor_info2.szDevice, L"\\\\.\\DISPLAY2");

  EXPECT_CALL(*mock_proc_table, GetMonitorInfo(mock_monitor1, _))
      .WillOnce(DoAll(SetArgPointee<1>(monitor_info1), Return(TRUE)));
  EXPECT_CALL(*mock_proc_table, GetMonitorInfo(mock_monitor2, _))
      .WillOnce(DoAll(SetArgPointee<1>(monitor_info2), Return(TRUE)));

  EXPECT_CALL(*mock_proc_table, EnumDisplayMonitors(nullptr, nullptr, _, _))
      .WillOnce([&](HDC hdc, LPCRECT lprcClip, MONITORENUMPROC lpfnEnum,
                    LPARAM dwData) {
        lpfnEnum(mock_monitor1, nullptr, &monitor_info1.rcMonitor, dwData);
        lpfnEnum(mock_monitor2, nullptr, &monitor_info2.rcMonitor, dwData);
        return TRUE;
      });

  EXPECT_CALL(*mock_proc_table, EnumDisplaySettings(_, _, _))
      .WillRepeatedly(Return(TRUE));

  std::vector<FlutterEngineDisplay> reported_displays;
  DisplayManager display_manager(
      [&](const std::vector<FlutterEngineDisplay>& displays) {
        reported_displays = displays;
      },
      mock_proc_table);

  display_manager.UpdateDisplays();

  ASSERT_EQ(reported_displays.size(), 2u);
  EXPECT_FALSE(reported_displays[0].single_display);
  EXPECT_FALSE(reported_displays[1].single_display);
  EXPECT_EQ(reported_displays[0].width, 1920);
  EXPECT_EQ(reported_displays[0].height, 1080);
  EXPECT_EQ(reported_displays[1].width, 2560);
  EXPECT_EQ(reported_displays[1].height, 1440);
}

TEST(DisplayManagerTest, HandleDisplayChangeMessages) {
  auto mock_proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();

  int update_count = 0;
  EXPECT_CALL(*mock_proc_table, EnumDisplayMonitors(_, _, _, _))
      .WillRepeatedly(Return(TRUE));

  DisplayManager display_manager(
      [&](const std::vector<FlutterEngineDisplay>&) { ++update_count; },
      mock_proc_table);

  HWND dummy_hwnd = reinterpret_cast<HWND>(1);
  LRESULT result = 0;

  EXPECT_FALSE(display_manager.HandleWindowMessage(dummy_hwnd, WM_DISPLAYCHANGE,
                                                   0, 0, &result));
  EXPECT_EQ(update_count, 1);

  EXPECT_FALSE(display_manager.HandleWindowMessage(dummy_hwnd, WM_DPICHANGED, 0,
                                                   0, &result));
  EXPECT_EQ(update_count, 2);

  EXPECT_FALSE(
      display_manager.HandleWindowMessage(dummy_hwnd, WM_PAINT, 0, 0, &result));
  EXPECT_EQ(update_count, 2);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
