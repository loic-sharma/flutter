// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/policies/fullscreen_policy.h"

#include <shobjidl.h>
#include <algorithm>
#include <cmath>
#include <utility>

#include "flutter/shell/platform/windows/platform/dpi_utils.h"
#include "flutter/shell/platform/windows/platform/rect_helper.h"

namespace flutter {
namespace windows_embedder {

FullscreenPolicy::FullscreenPolicy(std::shared_ptr<WindowsProcTable> win32,
                                   TaskbarFullscreenHook taskbar_hook)
    : win32_(std::move(win32)), taskbar_hook_(std::move(taskbar_hook)) {
  if (!win32_) {
    win32_ = std::make_shared<WindowsProcTable>();
  }
}

FullscreenPolicy::~FullscreenPolicy() = default;

void FullscreenPolicy::MarkTaskbarFullscreen(HWND hwnd, bool fullscreen) const {
  if (taskbar_hook_) {
    taskbar_hook_(hwnd, fullscreen);
    return;
  }

  ITaskbarList2* taskbar = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_TaskbarList, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&taskbar));
  if (SUCCEEDED(hr) && taskbar) {
    if (SUCCEEDED(taskbar->HrInit())) {
      taskbar->MarkFullscreenWindow(hwnd, fullscreen ? TRUE : FALSE);
    }
    taskbar->Release();
  }
}

void FullscreenPolicy::SetFullscreen(
    HWND hwnd,
    bool fullscreen,
    std::optional<FlutterEngineDisplayId> display_id,
    const DisplayManager* display_manager) {
  if (!hwnd || !::IsWindow(hwnd)) {
    return;
  }

  if (fullscreen) {
    HMONITOR target_monitor = nullptr;
    if (display_id.has_value() && display_manager != nullptr &&
        display_manager->FindById(*display_id).has_value()) {
      target_monitor = reinterpret_cast<HMONITOR>(*display_id);
    }
    if (!target_monitor) {
      target_monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    }

    MONITORINFO target_monitor_info = {};
    target_monitor_info.cbSize = sizeof(target_monitor_info);
    if (!target_monitor ||
        !win32_->GetMonitorInfo(target_monitor, &target_monitor_info)) {
      return;
    }

    if (!saved_window_info_.has_value()) {
      SavedWindowInfo info;
      ::GetWindowRect(hwnd, &info.rect);
      info.style = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
      info.ex_style = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));
      info.dpi = GetDpiForHWND(hwnd);
      info.monitor_info.cbSize = sizeof(info.monitor_info);
      HMONITOR const current_monitor =
          ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
      if (current_monitor) {
        win32_->GetMonitorInfo(current_monitor, &info.monitor_info);
      }
      saved_window_info_ = info;
    }

    DWORD const style = saved_window_info_->style;
    DWORD const ex_style = saved_window_info_->ex_style;
    ::SetWindowLongW(hwnd, GWL_STYLE,
                     static_cast<LONG>(style & ~(WS_CAPTION | WS_THICKFRAME)));
    ::SetWindowLongW(
        hwnd, GWL_EXSTYLE,
        static_cast<LONG>(ex_style & ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE |
                                       WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)));

    RECT const& rc = target_monitor_info.rcMonitor;
    // SetWindowPos onto another monitor may trigger WM_DPICHANGED and resize
    // the window; re-applying ensures the final bounds cover the target
    // monitor.
    for (int pass = 0; pass < 2; ++pass) {
      ::SetWindowPos(hwnd, HWND_TOP, rc.left, rc.top, RectWidth(rc),
                     RectHeight(rc), SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
      RECT actual = {};
      if (::GetWindowRect(hwnd, &actual) && AreRectsEqual(actual, rc)) {
        break;
      }
    }

    MarkTaskbarFullscreen(hwnd, true);
  } else {
    if (!saved_window_info_.has_value()) {
      return;
    }

    SavedWindowInfo const info = *saved_window_info_;
    saved_window_info_.reset();

    MarkTaskbarFullscreen(hwnd, false);

    // Preserve WS_VISIBLE if the window became visible while fullscreen
    // (crbug.com/1062251), otherwise restore the pre-fullscreen style.
    DWORD const current_visibility =
        static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE)) & WS_VISIBLE;
    ::SetWindowLongW(hwnd, GWL_STYLE,
                     static_cast<LONG>(info.style | current_visibility));
    ::SetWindowLongW(hwnd, GWL_EXSTYLE, static_cast<LONG>(info.ex_style));

    auto clamp_rect_to_work_area = [&](RECT target_rect) -> RECT {
      HMONITOR monitor =
          ::MonitorFromRect(&target_rect, MONITOR_DEFAULTTONEAREST);
      MONITORINFO current_mi = {};
      current_mi.cbSize = sizeof(current_mi);
      RECT work = info.monitor_info.rcWork;
      if (monitor && win32_->GetMonitorInfo(monitor, &current_mi)) {
        work = current_mi.rcWork;
      }
      LONG const work_w = RectWidth(work);
      LONG const work_h = RectHeight(work);
      if (work_w > 0 && work_h > 0) {
        LONG w = std::min(RectWidth(target_rect), work_w);
        LONG h = std::min(RectHeight(target_rect), work_h);
        LONG x = target_rect.left;
        LONG y = target_rect.top;
        if (x + w > work.right) {
          x = work.right - w;
        }
        if (x < work.left) {
          x = work.left;
        }
        if (y + h > work.bottom) {
          y = work.bottom - h;
        }
        if (y < work.top) {
          y = work.top;
        }
        return RECT{x, y, x + w, y + h};
      }
      return target_rect;
    };

    // Move back to saved monitor/coordinates first, clamping against the target
    // monitor work area, then re-apply if destination monitor DPI changed.
    UINT const before_dpi = GetDpiForHWND(hwnd);
    double const initial_scale =
        info.dpi != 0
            ? static_cast<double>(before_dpi) / static_cast<double>(info.dpi)
            : 1.0;
    int width = static_cast<int>(
        std::lround(static_cast<double>(RectWidth(info.rect)) * initial_scale));
    int height = static_cast<int>(std::lround(
        static_cast<double>(RectHeight(info.rect)) * initial_scale));
    RECT initial_rect = clamp_rect_to_work_area(
        RECT{info.rect.left, info.rect.top, info.rect.left + width,
             info.rect.top + height});

    ::SetWindowPos(hwnd, nullptr, initial_rect.left, initial_rect.top,
                   RectWidth(initial_rect), RectHeight(initial_rect),
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

    UINT const after_dpi = GetDpiForHWND(hwnd);
    if (after_dpi != before_dpi && info.dpi != 0) {
      double const final_scale =
          static_cast<double>(after_dpi) / static_cast<double>(info.dpi);
      int const final_width = static_cast<int>(
          std::lround(static_cast<double>(RectWidth(info.rect)) * final_scale));
      int const final_height = static_cast<int>(std::lround(
          static_cast<double>(RectHeight(info.rect)) * final_scale));
      RECT final_rect = clamp_rect_to_work_area(
          RECT{info.rect.left, info.rect.top, info.rect.left + final_width,
               info.rect.top + final_height});
      ::SetWindowPos(hwnd, nullptr, final_rect.left, final_rect.top,
                     RectWidth(final_rect), RectHeight(final_rect),
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
  }
}

}  // namespace windows_embedder
}  // namespace flutter
