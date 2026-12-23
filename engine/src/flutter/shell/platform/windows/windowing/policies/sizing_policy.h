// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_SIZING_POLICY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_SIZING_POLICY_H_

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"

namespace flutter {
namespace windows_embedder {

class PlatformTaskRunner;

// Policy governing window sizing, constraints, DPI-aware client/non-client
// conversions, and content-driven resizing for HostWindow.
class SizingPolicy {
 public:
  using StopSizedToContentCallback = std::function<void()>;
  using SendMetricsCallback = std::function<void()>;
  using ApplyPositionedSizeCallback =
      std::function<void(int32_t physical_width, int32_t physical_height)>;

  SizingPolicy(std::shared_ptr<WindowsProcTable> win32,
               PlatformTaskRunner* task_runner,
               flutter::BoxConstraints box_constraints,
               bool sized_to_content,
               bool resizable,
               bool deferred_positioned_sizing = false);
  ~SizingPolicy();

  // Converts FFI WindowConstraints to flutter::BoxConstraints.
  static flutter::BoxConstraints FromWindowConstraints(
      const flutter::WindowConstraints& constraints);

  // Clamps a physical pixel size to the virtual screen metrics.
  static flutter::Size ClampToVirtualScreen(const WindowsProcTable& win32,
                                            const flutter::Size& size);

  // Computes physical window size (including non-client borders) needed for a
  // logical client size, clamped to optional min/max logical constraints and
  // the virtual screen.
  static std::optional<flutter::Size> GetWindowSizeForClientSize(
      const WindowsProcTable& win32,
      const flutter::Size& client_size,
      std::optional<flutter::Size> smallest,
      std::optional<flutter::Size> biggest,
      DWORD window_style,
      DWORD extended_window_style,
      std::optional<HWND> const& owner_hwnd,
      std::optional<UINT> override_dpi = std::nullopt);

  // Computes initial physical window size from preferred_size / constraints.
  static std::optional<flutter::Size> GetInitialWindowSize(
      const WindowsProcTable& win32,
      const flutter::WindowSizeRequest& preferred_size,
      const flutter::BoxConstraints& constraints,
      DWORD window_style,
      DWORD extended_window_style,
      std::optional<HWND> const& owner_hwnd,
      bool sized_to_content);

  // Returns the current logical client content size of |hwnd|.
  static flutter::ActualWindowSize GetWindowContentSize(HWND hwnd);

  // Returns the monitor work area rectangle in screen pixels for |hwnd|.
  static flutter::WindowRect GetMonitorWorkAreaRect(
      const WindowsProcTable& win32,
      HWND hwnd);

  // Returns usable client work area bounds for |hwnd| (falling back to
  // 10000x10000 if monitor info cannot be queried).
  static PhysicalWindowBounds GetWorkAreaForWindow(
      const WindowsProcTable& win32,
      HWND hwnd);

  void SetCallbacks(
      StopSizedToContentCallback stop_sized_to_content,
      SendMetricsCallback send_metrics,
      ApplyPositionedSizeCallback apply_positioned_size = nullptr);

  // Marks the policy inactive before tearing down the host window / policies.
  void Invalidate();

  // Handles WM_GETMINMAXINFO by applying |box_constraints_| (skipped when
  // |is_fullscreen| is true).
  std::optional<LRESULT> HandleGetMinMaxInfo(HWND hwnd,
                                             MINMAXINFO* mmi,
                                             bool is_fullscreen) const;

  // Resizes |hwnd| to accommodate the requested logical client size. When
  // |saved_rect_if_fullscreen| is non-null, updates the saved windowed rect
  // instead of resizing the active fullscreen HWND.
  void SetContentSize(HWND hwnd,
                      const flutter::WindowSizeRequest& size,
                      RECT* saved_rect_if_fullscreen = nullptr,
                      DWORD saved_style = 0,
                      DWORD saved_ex_style = 0,
                      UINT saved_dpi = 0);

  // Updates constraints and clamps |hwnd|'s current size (or
  // |saved_rect_if_fullscreen| when currently fullscreen) if needed.
  void SetConstraints(HWND hwnd,
                      const flutter::WindowConstraints& constraints,
                      RECT* saved_rect_if_fullscreen = nullptr,
                      DWORD saved_style = 0,
                      DWORD saved_ex_style = 0,
                      UINT saved_dpi = 0);

  // Called from FlutterViewSizingDelegate::DidUpdateViewSize (raster thread).
  // Safely dispatches |ApplyContentSize| to the platform thread.
  void DidUpdateViewSize(HWND hwnd, size_t width, size_t height);

  // Synchronously applies a rendered physical client size on the platform
  // thread.
  void ApplyContentSize(HWND hwnd,
                        int32_t physical_width,
                        int32_t physical_height);

  PhysicalWindowBounds GetWorkArea(HWND hwnd) const;

  const flutter::BoxConstraints& box_constraints() const {
    return box_constraints_;
  }
  bool is_sized_to_content() const { return sized_to_content_; }
  bool is_resizable() const { return resizable_; }
  int32_t physical_width() const { return physical_width_; }
  int32_t physical_height() const { return physical_height_; }

 private:
  void ApplyContentSizeOnPlatformThread(HWND hwnd,
                                        int32_t physical_width,
                                        int32_t physical_height);

  std::shared_ptr<WindowsProcTable> win32_;
  PlatformTaskRunner* task_runner_;
  flutter::BoxConstraints box_constraints_;
  bool sized_to_content_ = false;
  bool resizable_ = true;
  bool deferred_positioned_sizing_ = false;

  int32_t physical_width_ = 0;
  int32_t physical_height_ = 0;

  std::shared_ptr<std::atomic<bool>> alive_token_;
  StopSizedToContentCallback on_stop_sized_to_content_;
  SendMetricsCallback on_send_metrics_;
  ApplyPositionedSizeCallback on_apply_positioned_size_;

  FML_DISALLOW_COPY_AND_ASSIGN(SizingPolicy);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_SIZING_POLICY_H_
