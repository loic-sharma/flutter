// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/display_manager.h"

#include <utility>

#include "flutter/shell/platform/windows/platform/dpi_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {

struct MonitorEnumState {
  const DisplayManager* display_manager;
  std::vector<FlutterEngineDisplay>* displays;
};

}  // namespace

DisplayManager::DisplayManager(DisplayUpdateCallback on_display_update,
                               std::shared_ptr<WindowsProcTable> win32)
    : on_display_update_(std::move(on_display_update)),
      win32_(std::move(win32)) {}

DisplayManager::~DisplayManager() = default;

std::optional<FlutterEngineDisplay> DisplayManager::FromMonitor(
    HMONITOR monitor) const {
  MONITORINFOEXW monitor_info = {};
  monitor_info.cbSize = sizeof(monitor_info);
  if (win32_->GetMonitorInfo(monitor, &monitor_info) == 0) {
    return std::nullopt;
  }

  DEVMODEW dev_mode = {};
  dev_mode.dmSize = sizeof(dev_mode);
  if (!win32_->EnumDisplaySettings(monitor_info.szDevice, ENUM_CURRENT_SETTINGS,
                                   &dev_mode)) {
    return std::nullopt;
  }

  UINT dpi = GetDpiForMonitor(monitor);

  FlutterEngineDisplay display = {};
  display.struct_size = sizeof(FlutterEngineDisplay);
  display.display_id = reinterpret_cast<FlutterEngineDisplayId>(monitor);
  display.single_display = false;
  display.refresh_rate = dev_mode.dmDisplayFrequency;
  display.width = monitor_info.rcMonitor.right - monitor_info.rcMonitor.left;
  display.height = monitor_info.rcMonitor.bottom - monitor_info.rcMonitor.top;
  display.device_pixel_ratio =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  return display;
}

BOOL CALLBACK DisplayManager::EnumMonitorCallback(HMONITOR monitor,
                                                  HDC hdc,
                                                  LPRECT rect,
                                                  LPARAM data) {
  auto* state = reinterpret_cast<MonitorEnumState*>(data);
  std::optional<FlutterEngineDisplay> display =
      state->display_manager->FromMonitor(monitor);
  if (!display) {
    return TRUE;
  }
  state->displays->push_back(*display);
  return TRUE;
}

void DisplayManager::UpdateDisplays() {
  if (on_display_update_) {
    on_display_update_(GetDisplays());
  }
}

bool DisplayManager::HandleWindowMessage(HWND hwnd,
                                         UINT message,
                                         WPARAM wparam,
                                         LPARAM lparam,
                                         LRESULT* result) {
  switch (message) {
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
      UpdateDisplays();
      break;
  }
  return false;
}

std::optional<FlutterEngineDisplay> DisplayManager::FindById(
    FlutterEngineDisplayId id) const {
  for (const auto& display : GetDisplays()) {
    if (display.display_id == id) {
      return display;
    }
  }
  return std::nullopt;
}

std::vector<FlutterEngineDisplay> DisplayManager::GetDisplays() const {
  std::vector<FlutterEngineDisplay> displays;
  MonitorEnumState state = {this, &displays};
  win32_->EnumDisplayMonitors(nullptr, nullptr, EnumMonitorCallback,
                              reinterpret_cast<LPARAM>(&state));
  if (displays.size() == 1) {
    displays[0].single_display = true;
  }
  return displays;
}

}  // namespace windows_embedder
}  // namespace flutter
