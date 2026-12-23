// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/policies/positioning_policy.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/platform/dpi_utils.h"
#include "flutter/shell/platform/windows/platform/rect_helper.h"
#include "flutter/shell/platform/windows/windowing/policies/sizing_policy.h"
#include "third_party/dart/runtime/include/dart_api.h"

namespace flutter {
namespace windows_embedder {

PositioningPolicy::PositioningPolicy(
    Mode mode,
    std::shared_ptr<WindowsProcTable> win32,
    flutter::GetWindowPositionCallback get_position_callback,
    HWND parent)
    : mode_(mode),
      win32_(std::move(win32)),
      get_position_callback_(get_position_callback),
      parent_(parent) {
  if (!win32_) {
    win32_ = std::make_shared<WindowsProcTable>();
  }
  if (Dart_CurrentIsolate() != nullptr) {
    isolate_.emplace(flutter::Isolate::Current());
  }
}

PositioningPolicy::~PositioningPolicy() = default;

PhysicalWindowBounds PositioningPolicy::GetParentWorkArea() const {
  flutter::WindowRect const work_area =
      SizingPolicy::GetMonitorWorkAreaRect(*win32_, parent_);
  return PhysicalWindowBounds{
      .width = static_cast<size_t>(std::max<LONG>(0, work_area.width)),
      .height = static_cast<size_t>(std::max<LONG>(0, work_area.height)),
  };
}

void PositioningPolicy::OnWindowCreated(HWND hwnd) {
  if (!hwnd) {
    return;
  }
  if (mode_ == Mode::kTooltip && parent_) {
    ::SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT,
                        reinterpret_cast<LONG_PTR>(parent_));
  } else if (mode_ == Mode::kSatellite) {
    UpdateParentOffset(hwnd);
  }
}

std::optional<flutter::WindowRect> PositioningPolicy::ComputePosition(
    const flutter::WindowSize& child_size) const {
  if (!get_position_callback_ || !parent_) {
    return std::nullopt;
  }

  RECT parent_client_rect = {};
  if (!::GetClientRect(parent_, &parent_client_rect)) {
    return std::nullopt;
  }

  POINT parent_top_left = {parent_client_rect.left, parent_client_rect.top};
  POINT parent_bottom_right = {parent_client_rect.right,
                               parent_client_rect.bottom};
  ::ClientToScreen(parent_, &parent_top_left);
  ::ClientToScreen(parent_, &parent_bottom_right);

  flutter::WindowRect const work_area =
      SizingPolicy::GetMonitorWorkAreaRect(*win32_, parent_);

  std::optional<flutter::IsolateScope> scope;
  if (isolate_.has_value()) {
    scope.emplace(*isolate_);
  }

  flutter::WindowRect rect = {};
  get_position_callback_(
      child_size,
      flutter::WindowRect{
          .left = parent_top_left.x,
          .top = parent_top_left.y,
          .width = parent_bottom_right.x - parent_top_left.x,
          .height = parent_bottom_right.y - parent_top_left.y,
      },
      work_area, rect);
  return rect;
}

void PositioningPolicy::UpdatePosition(
    HWND hwnd,
    int32_t physical_width,
    int32_t physical_height,
    const SendMetricsCallback& send_metrics_cb) {
  if (!hwnd || !::IsWindow(hwnd)) {
    return;
  }

  if (mode_ == Mode::kSatellite) {
    ApplyInitialSatellitePosition(hwnd, send_metrics_cb);
    return;
  }

  std::optional<flutter::WindowRect> const rect =
      ComputePosition(flutter::WindowSize{physical_width, physical_height});
  if (!rect) {
    return;
  }

  HWND const insert_after = (mode_ == Mode::kPopup) ? HWND_TOP : nullptr;
  ::SetWindowPos(hwnd, insert_after, rect->left, rect->top, rect->width,
                 rect->height, SWP_NOACTIVATE | SWP_NOOWNERZORDER);

  if ((rect->width < physical_width || rect->height < physical_height) &&
      send_metrics_cb) {
    send_metrics_cb();
  }
}

void PositioningPolicy::OnFirstFrame(
    HWND hwnd,
    const SendMetricsCallback& send_metrics_cb) {
  if (mode_ == Mode::kSatellite) {
    ApplyInitialSatellitePosition(hwnd, send_metrics_cb);
  }
}

void PositioningPolicy::OnContentSized(
    HWND hwnd,
    int32_t physical_width,
    int32_t physical_height,
    const SendMetricsCallback& send_metrics_cb) {
  UpdatePosition(hwnd, physical_width, physical_height, send_metrics_cb);
}

void PositioningPolicy::ApplyInitialSatellitePosition(
    HWND hwnd,
    const SendMetricsCallback& send_metrics_cb) {
  if (initial_position_applied_ || !hwnd || !::IsWindow(hwnd)) {
    return;
  }

  RECT window_rect = {};
  if (!::GetWindowRect(hwnd, &window_rect)) {
    return;
  }
  flutter::WindowSize const window_size = {
      .width = RectWidth(window_rect),
      .height = RectHeight(window_rect),
  };

  std::optional<flutter::WindowRect> const rect = ComputePosition(window_size);
  if (!rect) {
    return;
  }

  ::SetWindowPos(hwnd, nullptr, rect->left, rect->top, rect->width,
                 rect->height,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOZORDER);

  initial_position_applied_ = true;

  if ((rect->width != window_size.width ||
       rect->height != window_size.height) &&
      send_metrics_cb) {
    send_metrics_cb();
  }
}

std::optional<POINT> PositioningPolicy::GetParentClientOrigin() const {
  if (!parent_ || !::IsWindow(parent_) || ::IsIconic(parent_)) {
    return std::nullopt;
  }

  POINT origin = {0, 0};
  if (!::ClientToScreen(parent_, &origin)) {
    return std::nullopt;
  }
  return origin;
}

double PositioningPolicy::GetParentScaleFactor() const {
  return static_cast<double>(GetDpiForHWND(parent_)) /
         static_cast<double>(kDefaultDpi);
}

void PositioningPolicy::UpdateParentOffset(HWND hwnd) {
  if (mode_ != Mode::kSatellite || !hwnd) {
    return;
  }

  std::optional<POINT> const parent_origin = GetParentClientOrigin();
  RECT window_rect = {};
  if (!parent_origin || !::GetWindowRect(hwnd, &window_rect)) {
    return;
  }

  double const scale_factor = GetParentScaleFactor();
  parent_offset_x_ =
      static_cast<double>(window_rect.left - parent_origin->x) / scale_factor;
  parent_offset_y_ =
      static_cast<double>(window_rect.top - parent_origin->y) / scale_factor;
}

void PositioningPolicy::OnParentMoved(HWND hwnd) {
  if (mode_ != Mode::kSatellite || !hwnd || !::IsWindow(hwnd)) {
    return;
  }

  bool const was_following_parent = std::exchange(is_following_parent_, true);

  // Moving the satellite may carry it onto a monitor with a different DPI. Its
  // WM_DPICHANGED handler then resizes it to the system-suggested rectangle,
  // which may also move it. A second pass corrects for that.
  for (int pass = 0; pass < 2; ++pass) {
    std::optional<POINT> const parent_origin = GetParentClientOrigin();
    RECT window_rect = {};
    if (!parent_origin || !::GetWindowRect(hwnd, &window_rect)) {
      break;
    }

    double const scale_factor = GetParentScaleFactor();
    LONG const target_x =
        parent_origin->x + std::lround(parent_offset_x_ * scale_factor);
    LONG const target_y =
        parent_origin->y + std::lround(parent_offset_y_ * scale_factor);
    if (target_x == window_rect.left && target_y == window_rect.top) {
      break;
    }

    ::SetWindowPos(hwnd, nullptr, target_x, target_y, 0, 0,
                   SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
  }

  is_following_parent_ = was_following_parent;
}

void PositioningPolicy::SetSatelliteParent(HWND hwnd, HWND new_parent) {
  if (mode_ != Mode::kSatellite || new_parent == parent_ ||
      new_parent == nullptr) {
    return;
  }

  // Reject a reparent that would make this satellite its own ancestor.
  for (HWND ancestor = new_parent; ancestor != nullptr;
       ancestor = ::GetWindow(ancestor, GW_OWNER)) {
    if (ancestor == hwnd) {
      FML_LOG(ERROR) << "Refusing to anchor a satellite window to itself or to "
                        "one of its own satellites.";
      return;
    }
  }

  parent_ = new_parent;
  ::SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT,
                      reinterpret_cast<LONG_PTR>(new_parent));
  ::SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);

  UpdateParentOffset(hwnd);
}

std::optional<LRESULT> PositioningPolicy::HandleMessage(
    HWND hwnd,
    UINT message,
    WPARAM wparam,
    LPARAM lparam,
    const std::function<LRESULT()>& default_dpi_handler) {
  if (mode_ == Mode::kTooltip) {
    switch (message) {
      case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

      case WM_NCACTIVATE:
        return TRUE;

      case WM_ACTIVATE:
        if (LOWORD(wparam) != WA_INACTIVE) {
          ::SetFocus(nullptr);
        }
        return std::nullopt;
    }
    return std::nullopt;
  }

  if (mode_ == Mode::kSatellite) {
    switch (message) {
      case WM_SYSCOMMAND:
        if ((wparam & 0xFFF0) == SC_MINIMIZE) {
          return 0;
        }
        break;

      case WM_ENTERSIZEMOVE:
        is_in_move_size_loop_ = true;
        break;

      case WM_EXITSIZEMOVE:
        is_in_move_size_loop_ = false;
        break;

      case WM_DPICHANGED: {
        if (is_in_move_size_loop_ || is_following_parent_) {
          return std::nullopt;
        }
        bool const was_following_parent =
            std::exchange(is_following_parent_, true);
        LRESULT const result = default_dpi_handler ? default_dpi_handler() : 0;
        is_following_parent_ = was_following_parent;
        OnParentMoved(hwnd);
        return result;
      }

      case WM_WINDOWPOSCHANGED: {
        auto const* const window_pos =
            reinterpret_cast<WINDOWPOS const*>(lparam);
        if (!is_following_parent_ && window_pos &&
            !(window_pos->flags & SWP_NOMOVE)) {
          UpdateParentOffset(hwnd);
        }
        break;
      }
    }
  }

  return std::nullopt;
}

}  // namespace windows_embedder
}  // namespace flutter
