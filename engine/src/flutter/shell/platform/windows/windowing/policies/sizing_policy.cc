// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/policies/sizing_policy.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/platform/dpi_utils.h"
#include "flutter/shell/platform/windows/platform/rect_helper.h"

namespace flutter {
namespace windows_embedder {

namespace {

std::optional<double> FiniteOrNullopt(double value) {
  if (std::isinf(value) || std::isnan(value)) {
    return std::nullopt;
  }
  return value;
}

void AdjustAlongAxis(MINMAXINFO& mmi,
                     const std::optional<double>& min_val,
                     const std::optional<double>& max_val,
                     LONG POINT::* coord) {
  if (min_val.has_value()) {
    LONG const target_min = std::lround(*min_val);
    mmi.ptMinTrackSize.*coord = std::max(mmi.ptMinTrackSize.*coord, target_min);
  }
  if (max_val.has_value()) {
    LONG const target_max = std::lround(*max_val);
    mmi.ptMaxTrackSize.*coord = std::max(mmi.ptMinTrackSize.*coord, target_max);
  }
}

void GetNonClientPadding(const WindowsProcTable& win32,
                         DWORD style,
                         DWORD ex_style,
                         UINT dpi,
                         LONG* out_width,
                         LONG* out_height) {
  RECT rect = {0, 0, 0, 0};
  if (!win32.AdjustWindowRectExForDpi(&rect, style, FALSE, ex_style, dpi)) {
    *out_width = 0;
    *out_height = 0;
    return;
  }
  *out_width = rect.right - rect.left;
  *out_height = rect.bottom - rect.top;
}

}  // namespace

SizingPolicy::SizingPolicy(std::shared_ptr<WindowsProcTable> win32,
                           PlatformTaskRunner* task_runner,
                           flutter::BoxConstraints box_constraints,
                           bool sized_to_content,
                           bool resizable,
                           bool deferred_positioned_sizing)
    : win32_(std::move(win32)),
      task_runner_(task_runner),
      box_constraints_(box_constraints),
      sized_to_content_(sized_to_content),
      resizable_(resizable),
      deferred_positioned_sizing_(deferred_positioned_sizing),
      alive_token_(std::make_shared<std::atomic<bool>>(true)) {
  if (!win32_) {
    win32_ = std::make_shared<WindowsProcTable>();
  }
}

SizingPolicy::~SizingPolicy() {
  Invalidate();
}

void SizingPolicy::Invalidate() {
  if (alive_token_) {
    alive_token_->store(false);
  }
}

// static
flutter::BoxConstraints SizingPolicy::FromWindowConstraints(
    const flutter::WindowConstraints& constraints) {
  if (!constraints.has_view_constraints) {
    return flutter::BoxConstraints(
        flutter::Size(0, 0),
        flutter::Size(std::numeric_limits<double>::infinity(),
                      std::numeric_limits<double>::infinity()));
  }
  flutter::Size const smallest(constraints.view_min_width,
                               constraints.view_min_height);
  flutter::Size biggest(std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::infinity());
  if (constraints.view_max_width > 0 && constraints.view_max_height > 0) {
    biggest =
        flutter::Size(constraints.view_max_width, constraints.view_max_height);
  }
  return flutter::BoxConstraints(smallest, biggest);
}

// static
flutter::Size SizingPolicy::ClampToVirtualScreen(const WindowsProcTable& win32,
                                                 const flutter::Size& size) {
  double width = size.width();
  double height = size.height();
  double const max_width =
      static_cast<double>(win32.GetSystemMetrics(SM_CXVIRTUALSCREEN));
  double const max_height =
      static_cast<double>(win32.GetSystemMetrics(SM_CYVIRTUALSCREEN));
  if (max_width > 0 && width > max_width) {
    width = max_width;
  }
  if (max_height > 0 && height > max_height) {
    height = max_height;
  }
  return flutter::Size(width, height);
}

// static
std::optional<flutter::Size> SizingPolicy::GetWindowSizeForClientSize(
    const WindowsProcTable& win32,
    const flutter::Size& client_size,
    std::optional<flutter::Size> smallest,
    std::optional<flutter::Size> biggest,
    DWORD window_style,
    DWORD extended_window_style,
    std::optional<HWND> const& owner_hwnd,
    std::optional<UINT> override_dpi) {
  UINT const dpi =
      override_dpi.value_or(GetDpiForHWND(owner_hwnd ? *owner_hwnd : nullptr));
  double const scale_factor =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  RECT rect = {
      .left = 0,
      .top = 0,
      .right =
          static_cast<LONG>(std::lround(client_size.width() * scale_factor)),
      .bottom =
          static_cast<LONG>(std::lround(client_size.height() * scale_factor)),
  };

  if (!win32.AdjustWindowRectExForDpi(&rect, window_style, FALSE,
                                      extended_window_style, dpi)) {
    FML_LOG(ERROR) << "Failed to run AdjustWindowRectExForDpi";
    return std::nullopt;
  }

  double width = static_cast<double>(rect.right - rect.left);
  double height = static_cast<double>(rect.bottom - rect.top);

  double const non_client_width = width - (client_size.width() * scale_factor);
  double const non_client_height =
      height - (client_size.height() * scale_factor);

  if (smallest) {
    flutter::Size min_physical_size = ClampToVirtualScreen(
        win32,
        flutter::Size(smallest->width() * scale_factor + non_client_width,
                      smallest->height() * scale_factor + non_client_height));
    width = std::max(width, min_physical_size.width());
    height = std::max(height, min_physical_size.height());
  }
  if (biggest) {
    flutter::Size max_physical_size = ClampToVirtualScreen(
        win32, flutter::Size(
                   std::isinf(biggest->width())
                       ? std::numeric_limits<double>::infinity()
                       : biggest->width() * scale_factor + non_client_width,
                   std::isinf(biggest->height())
                       ? std::numeric_limits<double>::infinity()
                       : biggest->height() * scale_factor + non_client_height));
    width = std::min(width, max_physical_size.width());
    height = std::min(height, max_physical_size.height());
  }

  return flutter::Size{width, height};
}

// static
std::optional<flutter::Size> SizingPolicy::GetInitialWindowSize(
    const WindowsProcTable& win32,
    const flutter::WindowSizeRequest& preferred_size,
    const flutter::BoxConstraints& constraints,
    DWORD window_style,
    DWORD extended_window_style,
    std::optional<HWND> const& owner_hwnd,
    bool sized_to_content) {
  double client_width;
  double client_height;
  if (sized_to_content) {
    client_width = std::max(1.0, constraints.smallest().width());
    client_height = std::max(1.0, constraints.smallest().height());
  } else {
    client_width = preferred_size.preferred_view_width;
    client_height = preferred_size.preferred_view_height;
  }

  return GetWindowSizeForClientSize(
      win32, flutter::Size(client_width, client_height), constraints.smallest(),
      constraints.biggest(), window_style, extended_window_style, owner_hwnd);
}

// static
flutter::ActualWindowSize SizingPolicy::GetWindowContentSize(HWND hwnd) {
  RECT rect = {};
  if (!hwnd || !::GetClientRect(hwnd, &rect)) {
    return flutter::ActualWindowSize{.width = 0.0, .height = 0.0};
  }
  UINT const dpi = GetDpiForHWND(hwnd);
  double const dpr =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  return flutter::ActualWindowSize{
      .width = static_cast<double>(rect.right) / dpr,
      .height = static_cast<double>(rect.bottom) / dpr,
  };
}

// static
flutter::WindowRect SizingPolicy::GetMonitorWorkAreaRect(
    const WindowsProcTable& win32,
    HWND hwnd) {
  HMONITOR monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (!monitor) {
    return flutter::WindowRect{0, 0, 10000, 10000};
  }
  MONITORINFO info = {};
  info.cbSize = sizeof(info);
  if (!win32.GetMonitorInfo(monitor, &info)) {
    return flutter::WindowRect{0, 0, 10000, 10000};
  }
  return flutter::WindowRect{
      .left = info.rcWork.left,
      .top = info.rcWork.top,
      .width = RectWidth(info.rcWork),
      .height = RectHeight(info.rcWork),
  };
}

// static
PhysicalWindowBounds SizingPolicy::GetWorkAreaForWindow(
    const WindowsProcTable& win32,
    HWND hwnd) {
  HMONITOR monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  if (!monitor) {
    return PhysicalWindowBounds{10000, 10000};
  }
  MONITORINFO info = {};
  info.cbSize = sizeof(info);
  if (!win32.GetMonitorInfo(monitor, &info)) {
    return PhysicalWindowBounds{10000, 10000};
  }

  LONG non_client_width = 0;
  LONG non_client_height = 0;
  if (hwnd && ::IsWindow(hwnd)) {
    DWORD const style = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
    DWORD const ex_style =
        static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));
    UINT const dpi = GetDpiForHWND(hwnd);
    GetNonClientPadding(win32, style, ex_style, dpi, &non_client_width,
                        &non_client_height);
  }

  LONG const width =
      std::max<LONG>(0, RectWidth(info.rcWork) - non_client_width);
  LONG const height =
      std::max<LONG>(0, RectHeight(info.rcWork) - non_client_height);
  return PhysicalWindowBounds{
      .width = static_cast<size_t>(width),
      .height = static_cast<size_t>(height),
  };
}

void SizingPolicy::SetCallbacks(
    StopSizedToContentCallback stop_sized_to_content,
    SendMetricsCallback send_metrics,
    ApplyPositionedSizeCallback apply_positioned_size) {
  on_stop_sized_to_content_ = std::move(stop_sized_to_content);
  on_send_metrics_ = std::move(send_metrics);
  on_apply_positioned_size_ = std::move(apply_positioned_size);
}

std::optional<LRESULT> SizingPolicy::HandleGetMinMaxInfo(
    HWND hwnd,
    MINMAXINFO* mmi,
    bool is_fullscreen) const {
  if (!hwnd || !mmi || is_fullscreen) {
    return std::nullopt;
  }

  UINT const dpi = GetDpiForHWND(hwnd);
  double const scale_factor =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  DWORD const style = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
  DWORD const ex_style =
      static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));

  LONG non_client_width = 0;
  LONG non_client_height = 0;
  GetNonClientPadding(*win32_, style, ex_style, dpi, &non_client_width,
                      &non_client_height);

  std::optional<double> min_w =
      FiniteOrNullopt(box_constraints_.smallest().width());
  std::optional<double> min_h =
      FiniteOrNullopt(box_constraints_.smallest().height());
  std::optional<double> max_w =
      FiniteOrNullopt(box_constraints_.biggest().width());
  std::optional<double> max_h =
      FiniteOrNullopt(box_constraints_.biggest().height());

  auto to_physical_min = [&](std::optional<double> logical,
                             LONG non_client) -> std::optional<double> {
    if (!logical || *logical <= 0.0) {
      return std::nullopt;
    }
    return *logical * scale_factor + static_cast<double>(non_client);
  };
  auto to_physical_max = [&](std::optional<double> logical,
                             LONG non_client) -> std::optional<double> {
    if (!logical) {
      return std::nullopt;
    }
    return *logical * scale_factor + static_cast<double>(non_client);
  };

  std::optional<double> phys_min_w = to_physical_min(min_w, non_client_width);
  std::optional<double> phys_min_h = to_physical_min(min_h, non_client_height);
  std::optional<double> phys_max_w = to_physical_max(max_w, non_client_width);
  std::optional<double> phys_max_h = to_physical_max(max_h, non_client_height);

  if (phys_min_w || phys_min_h) {
    flutter::Size clamped = ClampToVirtualScreen(
        *win32_,
        flutter::Size(phys_min_w.value_or(0.0), phys_min_h.value_or(0.0)));
    if (phys_min_w) {
      phys_min_w = clamped.width();
    }
    if (phys_min_h) {
      phys_min_h = clamped.height();
    }
  }
  if (phys_max_w || phys_max_h) {
    flutter::Size clamped = ClampToVirtualScreen(
        *win32_,
        flutter::Size(
            phys_max_w.value_or(std::numeric_limits<double>::infinity()),
            phys_max_h.value_or(std::numeric_limits<double>::infinity())));
    if (phys_max_w) {
      phys_max_w = clamped.width();
    }
    if (phys_max_h) {
      phys_max_h = clamped.height();
    }
  }

  AdjustAlongAxis(*mmi, phys_min_w, phys_max_w, &POINT::x);
  AdjustAlongAxis(*mmi, phys_min_h, phys_max_h, &POINT::y);
  return 0;
}

void SizingPolicy::SetContentSize(HWND hwnd,
                                  const flutter::WindowSizeRequest& size,
                                  RECT* saved_rect_if_fullscreen,
                                  DWORD saved_style,
                                  DWORD saved_ex_style,
                                  UINT saved_dpi) {
  if (!hwnd || !size.has_preferred_view_size) {
    return;
  }

  DWORD const style =
      saved_rect_if_fullscreen
          ? saved_style
          : static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
  DWORD const ex_style =
      saved_rect_if_fullscreen
          ? saved_ex_style
          : static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));

  std::optional<UINT> const explicit_dpi =
      (saved_rect_if_fullscreen && saved_dpi != 0)
          ? std::optional<UINT>(saved_dpi)
          : std::nullopt;
  std::optional<flutter::Size> window_size = GetWindowSizeForClientSize(
      *win32_,
      flutter::Size(size.preferred_view_width, size.preferred_view_height),
      box_constraints_.smallest(), box_constraints_.biggest(), style, ex_style,
      hwnd, explicit_dpi);
  if (!window_size) {
    return;
  }

  LONG const target_w = static_cast<LONG>(std::lround(window_size->width()));
  LONG const target_h = static_cast<LONG>(std::lround(window_size->height()));

  if (saved_rect_if_fullscreen) {
    saved_rect_if_fullscreen->right = saved_rect_if_fullscreen->left + target_w;
    saved_rect_if_fullscreen->bottom = saved_rect_if_fullscreen->top + target_h;
    return;
  }

  ::SetWindowPos(hwnd, nullptr, 0, 0, target_w, target_h,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void SizingPolicy::SetConstraints(HWND hwnd,
                                  const flutter::WindowConstraints& constraints,
                                  RECT* saved_rect_if_fullscreen,
                                  DWORD saved_style,
                                  DWORD saved_ex_style,
                                  UINT saved_dpi) {
  box_constraints_ = FromWindowConstraints(constraints);
  if (!hwnd) {
    return;
  }

  DWORD const style =
      saved_rect_if_fullscreen
          ? saved_style
          : static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
  DWORD const ex_style =
      saved_rect_if_fullscreen
          ? saved_ex_style
          : static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));
  UINT const dpi = (saved_rect_if_fullscreen && saved_dpi != 0)
                       ? saved_dpi
                       : GetDpiForHWND(hwnd);
  double const dpr =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);

  flutter::ActualWindowSize current{};
  if (saved_rect_if_fullscreen) {
    LONG nc_w = 0;
    LONG nc_h = 0;
    GetNonClientPadding(*win32_, style, ex_style, dpi, &nc_w, &nc_h);
    current.width =
        static_cast<double>(RectWidth(*saved_rect_if_fullscreen) - nc_w) / dpr;
    current.height =
        static_cast<double>(RectHeight(*saved_rect_if_fullscreen) - nc_h) / dpr;
  } else {
    current = GetWindowContentSize(hwnd);
  }

  double clamped_w =
      std::max(current.width, box_constraints_.smallest().width());
  double clamped_h =
      std::max(current.height, box_constraints_.smallest().height());
  if (!std::isinf(box_constraints_.biggest().width())) {
    clamped_w = std::min(clamped_w, box_constraints_.biggest().width());
  }
  if (!std::isinf(box_constraints_.biggest().height())) {
    clamped_h = std::min(clamped_h, box_constraints_.biggest().height());
  }

  if (std::abs(clamped_w - current.width) > 0.5 ||
      std::abs(clamped_h - current.height) > 0.5) {
    std::optional<UINT> const explicit_dpi =
        (saved_rect_if_fullscreen && saved_dpi != 0)
            ? std::optional<UINT>(saved_dpi)
            : std::nullopt;
    if (auto window_size = GetWindowSizeForClientSize(
            *win32_, flutter::Size(clamped_w, clamped_h),
            box_constraints_.smallest(), box_constraints_.biggest(), style,
            ex_style, hwnd, explicit_dpi)) {
      LONG const target_w =
          static_cast<LONG>(std::lround(window_size->width()));
      LONG const target_h =
          static_cast<LONG>(std::lround(window_size->height()));
      if (saved_rect_if_fullscreen) {
        saved_rect_if_fullscreen->right =
            saved_rect_if_fullscreen->left + target_w;
        saved_rect_if_fullscreen->bottom =
            saved_rect_if_fullscreen->top + target_h;
      } else {
        ::SetWindowPos(hwnd, nullptr, 0, 0, target_w, target_h,
                       SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
      }
    }
  }

  if (sized_to_content_ && on_send_metrics_) {
    on_send_metrics_();
  }
}

void SizingPolicy::DidUpdateViewSize(HWND hwnd, size_t width, size_t height) {
  int32_t const phys_w = static_cast<int32_t>(width);
  int32_t const phys_h = static_cast<int32_t>(height);

  if (!task_runner_ || task_runner_->RunsTasksOnCurrentThread()) {
    ApplyContentSizeOnPlatformThread(hwnd, phys_w, phys_h);
    return;
  }

  std::weak_ptr<std::atomic<bool>> weak_alive = alive_token_;
  task_runner_->PostTask([this, weak_alive, hwnd, phys_w, phys_h]() {
    auto alive = weak_alive.lock();
    if (!alive || !alive->load()) {
      return;
    }
    ApplyContentSizeOnPlatformThread(hwnd, phys_w, phys_h);
  });
}

void SizingPolicy::ApplyContentSizeOnPlatformThread(HWND hwnd,
                                                    int32_t physical_width,
                                                    int32_t physical_height) {
  if (physical_width_ == physical_width &&
      physical_height_ == physical_height) {
    return;
  }
  ApplyContentSize(hwnd, physical_width, physical_height);
}

void SizingPolicy::ApplyContentSize(HWND hwnd,
                                    int32_t physical_width,
                                    int32_t physical_height) {
  if (!hwnd || !::IsWindow(hwnd)) {
    return;
  }

  physical_width_ = physical_width;
  physical_height_ = physical_height;

  if (deferred_positioned_sizing_) {
    // Popup and tooltip windows delegate sizing + placement to their
    // positioning callback on every content size update.
    if (on_apply_positioned_size_) {
      on_apply_positioned_size_(physical_width, physical_height);
    }
    return;
  }

  UINT const dpi = GetDpiForHWND(hwnd);
  double const dpr =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  DWORD const style = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_STYLE));
  DWORD const ex_style =
      static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));

  flutter::Size const logical_size(static_cast<double>(physical_width) / dpr,
                                   static_cast<double>(physical_height) / dpr);
  std::optional<flutter::Size> const window_size = GetWindowSizeForClientSize(
      *win32_, logical_size, box_constraints_.smallest(),
      box_constraints_.biggest(), style, ex_style, hwnd);
  if (window_size) {
    ::SetWindowPos(hwnd, nullptr, 0, 0,
                   static_cast<int>(std::lround(window_size->width())),
                   static_cast<int>(std::lround(window_size->height())),
                   SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }

  if (resizable_) {
    sized_to_content_ = false;
    if (on_stop_sized_to_content_) {
      on_stop_sized_to_content_();
    }
  }

  if (on_apply_positioned_size_) {
    on_apply_positioned_size_(physical_width, physical_height);
  }
}

PhysicalWindowBounds SizingPolicy::GetWorkArea(HWND hwnd) const {
  return GetWorkAreaForWindow(*win32_, hwnd);
}

}  // namespace windows_embedder
}  // namespace flutter
