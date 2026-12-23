// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_POINTER_INPUT_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_POINTER_INPUT_CONTROLLER_H_

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/input/direct_manipulation_controller.h"
#include "flutter/shell/platform/windows/platform/sequential_id_generator.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

// Narrow delegate interface decoupling PointerInputController from FlutterView
// and Engine internals.
class PointerInputDelegate {
 public:
  virtual ~PointerInputDelegate() = default;

  virtual FlutterViewId GetViewId() const = 0;
  virtual void SendPointerEvent(const FlutterPointerEvent& event) = 0;
  virtual void SyncModifiersIfNeeded(int modifiers_state) = 0;

  virtual HWND GetWindowHandle() const = 0;
  virtual LPARAM GetMessageExtraInfo() const = 0;
  virtual HWND GetCapture() const = 0;
  virtual HWND SetCapture(HWND hwnd) = 0;
  virtual BOOL ReleaseCapture() = 0;
  virtual BOOL TrackMouseEvent(LPTRACKMOUSEEVENT tme) = 0;
  virtual BOOL GetCursorPos(LPPOINT point) const = 0;
  virtual BOOL ScreenToClient(HWND hwnd, LPPOINT point) const = 0;
  virtual UINT GetWheelScrollLines() const = 0;
};

// Handles Win32 mouse, touch, pen/stylus, wheel, and DirectManipulation
// pan/zoom pointer input, maintaining per-pointer state and emitting
// FlutterPointerEvent updates.
class PointerInputController : public WindowMessageHandler,
                               public DirectManipulationDelegate {
 public:
  static constexpr int32_t kDefaultPointerDeviceId = 0;

  explicit PointerInputController(
      PointerInputDelegate* delegate,
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  ~PointerInputController() override;

  void RegisterMessageHandlers(WindowMessageRouter& router);
  void UnregisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

  void OnPointerMove(double x,
                     double y,
                     FlutterPointerDeviceKind device_kind,
                     int32_t device_id,
                     uint64_t buttons,
                     uint32_t rotation,
                     uint32_t pressure,
                     int modifiers_state);

  void OnPointerDown(double x,
                     double y,
                     FlutterPointerDeviceKind device_kind,
                     int32_t device_id,
                     uint64_t buttons,
                     uint32_t rotation,
                     uint32_t pressure);

  void OnPointerUp(double x,
                   double y,
                   FlutterPointerDeviceKind device_kind,
                   int32_t device_id,
                   uint64_t buttons);

  void OnPointerLeave(double x,
                      double y,
                      FlutterPointerDeviceKind device_kind,
                      int32_t device_id = kDefaultPointerDeviceId);

  void OnPointerHover(double x,
                      double y,
                      FlutterPointerDeviceKind device_kind,
                      int32_t device_id,
                      uint32_t rotation = 0,
                      uint32_t pressure = 0);

  void OnScroll(double x,
                double y,
                double delta_x,
                double delta_y,
                int scroll_offset_multiplier,
                FlutterPointerDeviceKind device_kind,
                int32_t device_id);

  // |DirectManipulationDelegate|
  void OnPointerPanZoomStart(int32_t device_id) override;
  void OnPointerPanZoomUpdate(int32_t device_id,
                              double pan_x,
                              double pan_y,
                              double scale,
                              double rotation) override;
  void OnPointerPanZoomEnd(int32_t device_id) override;
  void OnScrollInertiaCancel(int32_t device_id) override;

 private:
  struct PointerState {
    FlutterPointerDeviceKind device_kind = kFlutterPointerDeviceKindMouse;
    int32_t pointer_id = 0;
    bool flutter_state_is_down = false;
    bool flutter_state_is_added = false;
    uint64_t buttons = 0;
    double pan_zoom_start_x = 0;
    double pan_zoom_start_y = 0;
    uint32_t rotation = 0;
    uint32_t pressure = 0;
  };

  void HandlePointerMessage(HWND hwnd,
                            UINT message,
                            WPARAM wparam,
                            LPARAM lparam);
  void HandleWindowScroll(HWND hwnd,
                          double delta_x,
                          double delta_y,
                          FlutterPointerDeviceKind device_kind,
                          int32_t device_id);
  void TrackMouseLeaveEvent(HWND hwnd);
  FlutterPointerDeviceKind GetFlutterPointerDeviceKind() const;
  float GetScrollOffsetMultiplier() const;
  POINT GetPrimaryPointerLocation() const;

  PointerState* GetOrCreatePointerState(FlutterPointerDeviceKind device_kind,
                                        int32_t device_id);
  void SetEventPhaseFromCursorButtonState(FlutterPointerEvent* event_data,
                                          const PointerState* state) const;

  void SendPointerMove(double x, double y, PointerState* state);
  void SendPointerDown(double x, double y, PointerState* state);
  void SendPointerUp(double x, double y, PointerState* state);
  void SendPointerLeave(double x, double y, PointerState* state);
  void SendPointerEventWithData(const FlutterPointerEvent& event_data,
                                PointerState* state);

  PointerInputDelegate* delegate_ = nullptr;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  SequentialIdGenerator touch_id_generator_;
  std::unordered_map<int32_t, std::unique_ptr<PointerState>> pointer_states_;

  bool tracking_mouse_leave_ = false;
  double mouse_x_ = 0.0;
  double mouse_y_ = 0.0;

  FML_DISALLOW_COPY_AND_ASSIGN(PointerInputController);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_POINTER_INPUT_CONTROLLER_H_
