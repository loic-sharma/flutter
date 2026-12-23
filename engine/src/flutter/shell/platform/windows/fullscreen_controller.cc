// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/fullscreen_controller.h"

#include <algorithm>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/display_manager.h"
#include "flutter/shell/platform/windows/dpi_utils.h"
#include "flutter/shell/platform/windows/rect_helper.h"
#include "flutter/shell/platform/windows/windows_proc_table.h"

namespace flutter {

namespace {

ActualWindowSize GetClientContentSize(HWND hwnd) {
  RECT rect = {};
  if (!GetClientRect(hwnd, &rect)) {
    return {.width = 0, .height = 0};
  }
  UINT const dpi = GetDpiForHWND(hwnd);
  double const dpr = static_cast<double>(dpi > 0 ? dpi : kDefaultDpi) /
                     static_cast<double>(USER_DEFAULT_SCREEN_DPI);
  return {
      .width = rect.right / dpr,
      .height = rect.bottom / dpr,
  };
}

}  // namespace

// Adjusts a 1D segment (defined by origin and size) to fit entirely within
// a destination segment. If the segment is larger than the destination, it is
// first shrunk to fit. Then, it's shifted to be within the bounds.
//
// Let the destination be "{...}" and the segment to adjust be "[...]".
//
// Case 1: The segment sticks out to the right.
//
//   Before:      {------[----}------]
//   After:       {------[----]}
//
// Case 2: The segment sticks out to the left.
//
//   Before: [------{----]------}
//   After:        {[----]------}
void FullscreenController::AdjustAlongAxis(LONG dst_origin,
                                           LONG dst_size,
                                           LONG* origin,
                                           LONG* size) {
  if (!origin || !size) {
    return;
  }
  *size = std::min(dst_size, *size);
  if (*origin < dst_origin) {
    *origin = dst_origin;
  } else {
    *origin = std::min(dst_origin + dst_size, *origin + *size) - *size;
  }
}

RECT FullscreenController::AdjustToFit(const RECT& parent, const RECT& child) {
  auto new_x = child.left;
  auto new_y = child.top;
  auto new_width = RectWidth(child);
  auto new_height = RectHeight(child);
  AdjustAlongAxis(parent.left, RectWidth(parent), &new_x, &new_width);
  AdjustAlongAxis(parent.top, RectHeight(parent), &new_y, &new_height);
  RECT result;
  result.left = new_x;
  result.right = new_x + new_width;
  result.top = new_y;
  result.bottom = new_y + new_height;
  return result;
}

void FullscreenController::UpdateSavedWindowGeometry(
    const ActualWindowSize& client_size,
    LONG width,
    LONG height) {
  saved_window_info_.client_size = client_size;
  saved_window_info_.rect.right = saved_window_info_.rect.left + width;
  saved_window_info_.rect.bottom = saved_window_info_.rect.top + height;
}

// The fullscreen method is largely adapted from the method found in chromium:
// See:
//
// * https://chromium.googlesource.com/chromium/src/+/refs/heads/main/ui/views/win/fullscreen_handler.h
// * https://chromium.googlesource.com/chromium/src/+/refs/heads/main/ui/views/win/fullscreen_handler.cc
void FullscreenController::SetFullscreen(
    HWND window_handle,
    DisplayManagerWin32* display_manager,
    WindowsProcTable* win32,
    bool fullscreen,
    std::optional<FlutterEngineDisplayId> display_id) {
  if (!window_handle || fullscreen == is_fullscreen_) {
    return;
  }

  auto get_monitor_info = [win32](HMONITOR monitor,
                                  LPMONITORINFO info) -> BOOL {
    return win32 ? win32->GetMonitorInfo(monitor, info)
                 : ::GetMonitorInfo(monitor, info);
  };

  if (fullscreen) {
    // Get the raw HMONITOR that we want to be fullscreened on before mutating
    // any window state, so we can abort safely if monitor info is unavailable.
    HMONITOR monitor =
        MonitorFromWindow(window_handle, MONITOR_DEFAULTTONEAREST);
    if (display_id && display_manager) {
      if (auto const display = display_manager->FindById(display_id.value())) {
        monitor = reinterpret_cast<HMONITOR>(display->display_id);
      }
    }

    MONITORINFO monitor_info = {};
    monitor_info.cbSize = sizeof(monitor_info);
    if (!get_monitor_info(monitor, &monitor_info)) {
      FML_LOG(ERROR) << "Cannot set window fullscreen because the monitor info "
                        "was not found";
      return;
    }

    WINDOWINFO window_info = {.cbSize = sizeof(WINDOWINFO)};
    GetWindowInfo(window_handle, &window_info);
    saved_window_info_.style = window_info.dwStyle;
    saved_window_info_.ex_style = window_info.dwExStyle;
    // Store the original window rect, DPI, and monitor info to detect changes
    // and more accurately restore window placements when exiting fullscreen.
    ::GetWindowRect(window_handle, &saved_window_info_.rect);
    saved_window_info_.client_size = GetClientContentSize(window_handle);
    saved_window_info_.dpi = GetDpiForHWND(window_handle);
    saved_window_info_.monitor =
        MonitorFromWindow(window_handle, MONITOR_DEFAULTTONEAREST);
    saved_window_info_.monitor_info = {};
    saved_window_info_.monitor_info.cbSize =
        sizeof(saved_window_info_.monitor_info);
    if (saved_window_info_.monitor == monitor) {
      saved_window_info_.monitor_info = monitor_info;
    } else {
      get_monitor_info(saved_window_info_.monitor,
                       &saved_window_info_.monitor_info);
    }

    auto const width = RectWidth(monitor_info.rcMonitor);
    auto const height = RectHeight(monitor_info.rcMonitor);

    // Set new window style and size.
    SetWindowLong(window_handle, GWL_STYLE,
                  saved_window_info_.style & ~(WS_CAPTION | WS_THICKFRAME));
    SetWindowLong(
        window_handle, GWL_EXSTYLE,
        saved_window_info_.ex_style & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE |
                                        WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));

    // We call SetWindowPos first to set the window flags immediately. This
    // makes it so that the WM_GETMINMAXINFO gets called with the correct window
    // and content sizes.
    SetWindowPos(window_handle, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);

    SetWindowPos(window_handle, nullptr, monitor_info.rcMonitor.left,
                 monitor_info.rcMonitor.top, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  } else {
    // Restore the window style and bounds saved prior to entering fullscreen.
    // Use WS_VISIBLE for windows shown after SetFullscreen: crbug.com/1062251.
    // Making multiple window adjustments here is ugly, but if SetWindowPos()
    // doesn't redraw, the taskbar won't be repainted.
    SetWindowLong(window_handle, GWL_STYLE,
                  saved_window_info_.style | WS_VISIBLE);
    SetWindowLong(window_handle, GWL_EXSTYLE, saved_window_info_.ex_style);

    // We call SetWindowPos first to set the window flags immediately. This
    // makes it so that the WM_GETMINMAXINFO gets called with the correct window
    // and content sizes.
    SetWindowPos(window_handle, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);

    HMONITOR monitor =
        MonitorFromRect(&saved_window_info_.rect, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitor_info = {};
    monitor_info.cbSize = sizeof(monitor_info);
    BOOL const got_monitor_info = get_monitor_info(monitor, &monitor_info);

    auto window_rect = saved_window_info_.rect;

    // Adjust the window bounds to restore, if displays were disconnected,
    // virtually rearranged, or otherwise changed metrics during fullscreen.
    if (got_monitor_info &&
        (monitor != saved_window_info_.monitor ||
         !AreRectsEqual(saved_window_info_.monitor_info.rcWork,
                        monitor_info.rcWork))) {
      window_rect = AdjustToFit(monitor_info.rcWork, window_rect);
    }

    auto const fullscreen_dpi = GetDpiForHWND(window_handle);
    SetWindowPos(window_handle, nullptr, window_rect.left, window_rect.top,
                 RectWidth(window_rect), RectHeight(window_rect),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    auto const final_dpi = GetDpiForHWND(window_handle);
    if (final_dpi != saved_window_info_.dpi || final_dpi != fullscreen_dpi) {
      // Reissue SetWindowPos if the DPI changed from saved or fullscreen DPIs.
      // The first call may misinterpret bounds spanning displays, if the
      // fullscreen display's DPI does not match the target display's DPI.
      //
      // Scale and clamp the bounds if the final DPI changed from the saved DPI.
      // This more accurately matches the original placement, while avoiding
      // unexpected offscreen placement in a reconfigured multi-screen space.
      if (final_dpi != saved_window_info_.dpi && saved_window_info_.dpi > 0) {
        auto const scale =
            final_dpi / static_cast<float>(saved_window_info_.dpi);
        auto const width = static_cast<LONG>(scale * RectWidth(window_rect));
        auto const height = static_cast<LONG>(scale * RectHeight(window_rect));
        window_rect.right = window_rect.left + width;
        window_rect.bottom = window_rect.top + height;
        if (got_monitor_info) {
          window_rect = AdjustToFit(monitor_info.rcWork, window_rect);
        }
      }

      SetWindowPos(window_handle, nullptr, window_rect.left, window_rect.top,
                   RectWidth(window_rect), RectHeight(window_rect),
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
  }

  if (!task_bar_list_) {
    HRESULT hr =
        ::CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&task_bar_list_));
    if (SUCCEEDED(hr) && FAILED(task_bar_list_->HrInit())) {
      task_bar_list_ = nullptr;
    }
  }

  // As per MSDN marking the window as fullscreen should ensure that the
  // taskbar is moved to the bottom of the Z-order when the fullscreen window
  // is activated. If the window is not fullscreen, the Shell falls back to
  // heuristics to determine how the window should be treated, which means
  // that it could still consider the window as fullscreen. :(
  if (task_bar_list_) {
    task_bar_list_->MarkFullscreenWindow(window_handle, !!fullscreen);
  }

  is_fullscreen_ = fullscreen;
}

}  // namespace flutter
