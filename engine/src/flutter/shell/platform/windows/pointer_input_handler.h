// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_INPUT_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_INPUT_HANDLER_H_

#include <Windows.h>

#include <cstdint>
#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/sequential_id_generator.h"

namespace flutter {

class WindowsProcTable;

// Handles Win32 pointer, mouse, and scroll messages and translates them into
// Flutter pointer and scroll events via a |Delegate|.
class PointerInputHandler {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    virtual HWND GetWindowHandle() = 0;
    virtual float GetScrollOffsetMultiplier() = 0;
    virtual void OnPointerMove(double x,
                               double y,
                               FlutterPointerDeviceKind device_kind,
                               int32_t device_id,
                               uint64_t buttons,
                               uint32_t rotation,
                               uint32_t pressure,
                               int modifiers_state) = 0;
    virtual void OnPointerDown(double x,
                               double y,
                               FlutterPointerDeviceKind device_kind,
                               int32_t device_id,
                               uint64_t buttons,
                               uint32_t rotation,
                               uint32_t pressure) = 0;
    virtual void OnPointerUp(double x,
                             double y,
                             FlutterPointerDeviceKind device_kind,
                             int32_t device_id,
                             uint64_t buttons) = 0;
    virtual void OnPointerLeave(double x,
                                double y,
                                FlutterPointerDeviceKind device_kind,
                                int32_t device_id) = 0;
    virtual void OnScroll(double delta_x,
                          double delta_y,
                          FlutterPointerDeviceKind device_kind,
                          int32_t device_id) = 0;
  };

  explicit PointerInputHandler(
      Delegate* delegate,
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  ~PointerInputHandler();

  // Processes pointer, mouse, and scroll window messages.
  // Returns true if |message| was recognized and handled.
  bool HandleMessage(UINT const message,
                     WPARAM const wparam,
                     LPARAM const lparam);

  // Updates the cached scroll_offset_multiplier_ value based on OS settings.
  void UpdateScrollOffsetMultiplier();

  // Returns the current pixel per scroll tick value.
  float scroll_offset_multiplier() const { return scroll_offset_multiplier_; }

 private:
  void OnPointerMessage(UINT const message,
                        WPARAM const wparam,
                        LPARAM const lparam);
  void OnMouseMove(WPARAM const wparam, LPARAM const lparam);
  void OnMouseLeave();
  void OnMouseButtonDown(UINT const message,
                         WPARAM const wparam,
                         LPARAM const lparam);
  void OnMouseButtonUp(UINT const message,
                       WPARAM const wparam,
                       LPARAM const lparam);
  void TrackMouseLeaveEvent(HWND hwnd);

  Delegate* delegate_;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;

  // Generates touch point IDs for touch events.
  SequentialIdGenerator touch_id_generator_;

  // Keeps track of the last mouse coordinates from a WM_MOUSEMOVE message.
  double mouse_x_ = 0;
  double mouse_y_ = 0;

  // Set to true to be notified when the mouse leaves the window.
  bool tracking_mouse_leave_ = false;

  // Holds the conversion factor from lines scrolled to pixels scrolled.
  float scroll_offset_multiplier_ = 100.0f;

  FML_DISALLOW_COPY_AND_ASSIGN(PointerInputHandler);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_INPUT_HANDLER_H_
