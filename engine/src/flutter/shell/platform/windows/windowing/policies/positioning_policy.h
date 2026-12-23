// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_POSITIONING_POLICY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_POSITIONING_POLICY_H_

#include <windows.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/isolate_scope.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"

namespace flutter {
namespace windows_embedder {

// Policy governing anchored positioning for Popup, Tooltip, and Satellite
// HostWindows:
// - Popup/Tooltip: runs GetWindowPositionCallback on every content size update
//   or explicit UpdatePosition() call; tooltips also suppress focus/activation.
// - Satellite: runs GetWindowPositionCallback once (OnFirstFrame or first
//   ApplyContentSize), tracks parent client-area offset in parent logical
//   pixels, and follows parent moves/DPI changes while supporting runtime
//   reparenting via SetSatelliteParent().
class PositioningPolicy {
 public:
  enum class Mode {
    kPopup,
    kTooltip,
    kSatellite,
  };

  using SendMetricsCallback = std::function<void()>;

  PositioningPolicy(Mode mode,
                    std::shared_ptr<WindowsProcTable> win32,
                    flutter::GetWindowPositionCallback get_position_callback,
                    HWND parent);
  ~PositioningPolicy();

  Mode mode() const { return mode_; }
  HWND parent() const { return parent_; }
  bool initial_position_applied() const { return initial_position_applied_; }

  // Returns the monitor work area bounds of |parent_| for sizing_delegate.
  PhysicalWindowBounds GetParentWorkArea() const;

  // Initializes tooltip GWLP_HWNDPARENT or satellite initial parent offset
  // immediately after the host HWND has been created.
  void OnWindowCreated(HWND hwnd);

  // Updates position for Popup/Tooltip (or runs one-shot initial placement
  // for Satellite). If the positioner shrinks the window below
  // |physical_width| x |physical_height|, invokes |send_metrics_cb|.
  void UpdatePosition(HWND hwnd,
                      int32_t physical_width,
                      int32_t physical_height,
                      const SendMetricsCallback& send_metrics_cb);

  // Called when the first frame completes for a Satellite window.
  void OnFirstFrame(HWND hwnd, const SendMetricsCallback& send_metrics_cb);

  // Called when content sizing finishes for Popup/Tooltip/Satellite.
  void OnContentSized(HWND hwnd,
                      int32_t physical_width,
                      int32_t physical_height,
                      const SendMetricsCallback& send_metrics_cb);

  // Moves a Satellite window to preserve its logical offset from |parent_|.
  void OnParentMoved(HWND hwnd);

  // Reparents a Satellite window without moving it on screen.
  void SetSatelliteParent(HWND hwnd, HWND new_parent);

  // Handles Tooltip activation suppression or Satellite move/DPI messages.
  // |default_dpi_handler| runs default WM_DPICHANGED rect updates for
  // Satellite when DPI changed outside user move/size or parent-following.
  std::optional<LRESULT> HandleMessage(
      HWND hwnd,
      UINT message,
      WPARAM wparam,
      LPARAM lparam,
      const std::function<LRESULT()>& default_dpi_handler);

  // Records current offset between |hwnd| and |parent_| client origin.
  void UpdateParentOffset(HWND hwnd);

 private:
  void ApplyInitialSatellitePosition(
      HWND hwnd,
      const SendMetricsCallback& send_metrics_cb);

  std::optional<flutter::WindowRect> ComputePosition(
      const flutter::WindowSize& child_size) const;

  std::optional<POINT> GetParentClientOrigin() const;
  double GetParentScaleFactor() const;

  Mode mode_;
  std::shared_ptr<WindowsProcTable> win32_;
  flutter::GetWindowPositionCallback get_position_callback_;
  HWND parent_ = nullptr;
  std::optional<flutter::Isolate> isolate_;

  double parent_offset_x_ = 0.0;
  double parent_offset_y_ = 0.0;
  bool is_following_parent_ = false;
  bool is_in_move_size_loop_ = false;
  bool initial_position_applied_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(PositioningPolicy);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_POSITIONING_POLICY_H_
