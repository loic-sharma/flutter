// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_TRACKER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_TRACKER_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {

// Tracks pointer states and synthesizes FlutterPointerEvents for a view.
class PointerTracker {
 public:
  using SendPointerEventCallback =
      std::function<void(const FlutterPointerEvent&)>;

  PointerTracker(FlutterViewId view_id,
                 SendPointerEventCallback send_pointer_event);

  ~PointerTracker();

  void OnPointerMove(double x,
                     double y,
                     FlutterPointerDeviceKind device_kind,
                     int32_t device_id,
                     uint64_t buttons,
                     uint32_t rotation,
                     uint32_t pressure);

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
                      int32_t device_id);

  void OnPointerPanZoomStart(int32_t device_id, double x, double y);

  void OnPointerPanZoomUpdate(int32_t device_id,
                              double pan_x,
                              double pan_y,
                              double scale,
                              double rotation);

  void OnPointerPanZoomEnd(int32_t device_id);

  void OnScroll(double x,
                double y,
                double delta_x,
                double delta_y,
                int scroll_offset_multiplier,
                FlutterPointerDeviceKind device_kind,
                int32_t device_id);

  void OnScrollInertiaCancel(int32_t device_id, double x, double y);

 private:
  // Struct holding the state of an individual pointer. The engine doesn't keep
  // track of which buttons have been pressed, so it's the embedding's
  // responsibility.
  struct PointerState {
    // The device kind.
    FlutterPointerDeviceKind device_kind = kFlutterPointerDeviceKindMouse;

    // A virtual pointer ID that is unique across all device kinds.
    int32_t pointer_id = 0;

    // True if the last event sent to Flutter had at least one button pressed.
    bool flutter_state_is_down = false;

    // True if kAdd has been sent to Flutter. Used to determine whether
    // to send a kAdd event before sending an incoming pointer event, since
    // Flutter expects pointers to be added before events are sent for them.
    bool flutter_state_is_added = false;

    // The currently pressed buttons, as represented in FlutterPointerEvent.
    uint64_t buttons = 0;

    // The x position where the last pan/zoom started.
    double pan_zoom_start_x = 0;

    // The y position where the last pan/zoom started.
    double pan_zoom_start_y = 0;

    // The clockwise rotation of the current pointer, from 0-359.
    uint32_t rotation = 0;

    // The pressure of the current pointer from 0-1024.
    uint32_t pressure = 0;
  };

  // Creates a PointerState object unless it already exists.
  PointerState* GetOrCreatePointerState(FlutterPointerDeviceKind device_kind,
                                        int32_t device_id);

  // Sets |event_data|'s phase to either kMove, kHover, kDown, or kUp depending
  // on the current button state.
  void SetEventPhaseFromCursorButtonState(FlutterPointerEvent* event_data,
                                          const PointerState* state) const;

  // Reports pointer movement to Flutter engine.
  void SendPointerMove(double x, double y, PointerState* state);

  // Reports pointer press to Flutter engine.
  void SendPointerDown(double x, double y, PointerState* state);

  // Reports pointer release to Flutter engine.
  void SendPointerUp(double x, double y, PointerState* state);

  // Reports pointer left the window client area.
  //
  // Win32 api doesn't have "mouse enter" event. Therefore, there is no
  // SendPointerEnter method. A mouse enter event is tracked then the "move"
  // event is called.
  void SendPointerLeave(double x, double y, PointerState* state);

  void SendPointerPanZoomStart(int32_t device_id, double x, double y);

  void SendPointerPanZoomUpdate(int32_t device_id,
                                double pan_x,
                                double pan_y,
                                double scale,
                                double rotation);

  void SendPointerPanZoomEnd(int32_t device_id);

  // Reports scroll wheel events to Flutter engine.
  void SendScroll(double x,
                  double y,
                  double delta_x,
                  double delta_y,
                  int scroll_offset_multiplier,
                  FlutterPointerDeviceKind device_kind,
                  int32_t device_id);

  // Reports scroll inertia cancel events to Flutter engine.
  void SendScrollInertiaCancel(int32_t device_id, double x, double y);

  // Sends a pointer event to the Flutter engine based on given data. Since
  // all input messages are passed in physical pixel values, no translation is
  // needed before passing on to engine.
  void SendPointerEventWithData(const FlutterPointerEvent& event_data,
                                PointerState* state);

  FlutterViewId view_id_;
  SendPointerEventCallback send_pointer_event_;
  std::unordered_map<int32_t, std::unique_ptr<PointerState>> pointer_states_;

  FML_DISALLOW_COPY_AND_ASSIGN(PointerTracker);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_POINTER_TRACKER_H_
