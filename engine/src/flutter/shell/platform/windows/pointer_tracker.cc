// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/pointer_tracker.h"

#include <chrono>
#include <cmath>
#include <utility>

namespace flutter {

namespace {
// The windows API sends pressure as a normalized value between 0 and 1024
// See
// https://learn.microsoft.com/windows/win32/api/winuser/ns-winuser-pointer_pen_info
static constexpr int kMaxPenPressure = 1024;
}  // namespace

PointerTracker::PointerTracker(FlutterViewId view_id,
                               SendPointerEventCallback send_pointer_event)
    : view_id_(view_id), send_pointer_event_(std::move(send_pointer_event)) {}

PointerTracker::~PointerTracker() = default;

void PointerTracker::OnPointerMove(double x,
                                   double y,
                                   FlutterPointerDeviceKind device_kind,
                                   int32_t device_id,
                                   uint64_t buttons,
                                   uint32_t rotation,
                                   uint32_t pressure) {
  auto state = GetOrCreatePointerState(device_kind, device_id);
  state->buttons = buttons;
  state->rotation = rotation;
  state->pressure = pressure;
  SendPointerMove(x, y, state);
}

void PointerTracker::OnPointerDown(double x,
                                   double y,
                                   FlutterPointerDeviceKind device_kind,
                                   int32_t device_id,
                                   uint64_t buttons,
                                   uint32_t rotation,
                                   uint32_t pressure) {
  if (buttons != 0) {
    auto state = GetOrCreatePointerState(device_kind, device_id);
    state->buttons |= buttons;
    state->rotation = rotation;
    state->pressure = pressure;
    SendPointerDown(x, y, state);
  }
}

void PointerTracker::OnPointerUp(double x,
                                 double y,
                                 FlutterPointerDeviceKind device_kind,
                                 int32_t device_id,
                                 uint64_t buttons) {
  auto state = GetOrCreatePointerState(device_kind, device_id);
  const uint64_t released_buttons = buttons == 0 ? state->buttons : buttons;
  if (released_buttons != 0) {
    state->buttons &= ~released_buttons;
    SendPointerUp(x, y, state);
  }
}

void PointerTracker::OnPointerLeave(double x,
                                    double y,
                                    FlutterPointerDeviceKind device_kind,
                                    int32_t device_id) {
  SendPointerLeave(x, y, GetOrCreatePointerState(device_kind, device_id));
}

void PointerTracker::OnPointerPanZoomStart(int32_t device_id,
                                           double x,
                                           double y) {
  SendPointerPanZoomStart(device_id, x, y);
}

void PointerTracker::OnPointerPanZoomUpdate(int32_t device_id,
                                            double pan_x,
                                            double pan_y,
                                            double scale,
                                            double rotation) {
  SendPointerPanZoomUpdate(device_id, pan_x, pan_y, scale, rotation);
}

void PointerTracker::OnPointerPanZoomEnd(int32_t device_id) {
  SendPointerPanZoomEnd(device_id);
}

void PointerTracker::OnScroll(double x,
                              double y,
                              double delta_x,
                              double delta_y,
                              int scroll_offset_multiplier,
                              FlutterPointerDeviceKind device_kind,
                              int32_t device_id) {
  SendScroll(x, y, delta_x, delta_y, scroll_offset_multiplier, device_kind,
             device_id);
}

void PointerTracker::OnScrollInertiaCancel(int32_t device_id,
                                           double x,
                                           double y) {
  SendScrollInertiaCancel(device_id, x, y);
}

PointerTracker::PointerState* PointerTracker::GetOrCreatePointerState(
    FlutterPointerDeviceKind device_kind,
    int32_t device_id) {
  // Create a virtual pointer ID that is unique across all device types
  // to prevent pointers from clashing in the engine's converter
  // (lib/ui/window/pointer_data_packet_converter.cc)
  int32_t pointer_id = (static_cast<int32_t>(device_kind) << 28) | device_id;

  auto [it, added] = pointer_states_.try_emplace(pointer_id, nullptr);
  if (added) {
    auto state = std::make_unique<PointerState>();
    state->device_kind = device_kind;
    state->pointer_id = pointer_id;
    it->second = std::move(state);
  }

  return it->second.get();
}

void PointerTracker::SetEventPhaseFromCursorButtonState(
    FlutterPointerEvent* event_data,
    const PointerState* state) const {
  // For details about this logic, see FlutterPointerPhase in the embedder.h
  // file.
  if (state->buttons == 0) {
    event_data->phase = state->flutter_state_is_down
                            ? FlutterPointerPhase::kUp
                            : FlutterPointerPhase::kHover;
  } else {
    event_data->phase = state->flutter_state_is_down
                            ? FlutterPointerPhase::kMove
                            : FlutterPointerPhase::kDown;
  }
}

void PointerTracker::SendPointerMove(double x, double y, PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendPointerDown(double x, double y, PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);

  state->flutter_state_is_down = true;
}

void PointerTracker::SendPointerUp(double x, double y, PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
  if (event.phase == FlutterPointerPhase::kUp) {
    state->flutter_state_is_down = false;
  }
}

void PointerTracker::SendPointerLeave(double x, double y, PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.phase = FlutterPointerPhase::kRemove;
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendPointerPanZoomStart(int32_t device_id,
                                             double x,
                                             double y) {
  auto state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);
  state->pan_zoom_start_x = x;
  state->pan_zoom_start_y = y;
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.phase = FlutterPointerPhase::kPanZoomStart;
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendPointerPanZoomUpdate(int32_t device_id,
                                              double pan_x,
                                              double pan_y,
                                              double scale,
                                              double rotation) {
  auto state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);
  FlutterPointerEvent event = {};
  event.x = state->pan_zoom_start_x;
  event.y = state->pan_zoom_start_y;
  event.pan_x = pan_x;
  event.pan_y = pan_y;
  event.scale = scale;
  event.rotation = rotation;
  event.phase = FlutterPointerPhase::kPanZoomUpdate;
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendPointerPanZoomEnd(int32_t device_id) {
  auto state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);
  FlutterPointerEvent event = {};
  event.x = state->pan_zoom_start_x;
  event.y = state->pan_zoom_start_y;
  event.phase = FlutterPointerPhase::kPanZoomEnd;
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendScroll(double x,
                                double y,
                                double delta_x,
                                double delta_y,
                                int scroll_offset_multiplier,
                                FlutterPointerDeviceKind device_kind,
                                int32_t device_id) {
  auto state = GetOrCreatePointerState(device_kind, device_id);

  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.signal_kind = FlutterPointerSignalKind::kFlutterPointerSignalKindScroll;
  event.scroll_delta_x = delta_x * scroll_offset_multiplier;
  event.scroll_delta_y = delta_y * scroll_offset_multiplier;
  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendScrollInertiaCancel(int32_t device_id,
                                             double x,
                                             double y) {
  auto state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);

  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.signal_kind =
      FlutterPointerSignalKind::kFlutterPointerSignalKindScrollInertiaCancel;
  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

void PointerTracker::SendPointerEventWithData(
    const FlutterPointerEvent& event_data,
    PointerState* state) {
  // If sending anything other than an add, and the pointer isn't already added,
  // synthesize an add to satisfy Flutter's expectations about events.
  if (!state->flutter_state_is_added &&
      event_data.phase != FlutterPointerPhase::kAdd) {
    FlutterPointerEvent event = {};
    event.phase = FlutterPointerPhase::kAdd;
    event.x = event_data.x;
    event.y = event_data.y;
    event.buttons = 0;
    SendPointerEventWithData(event, state);
  }

  // Don't double-add (e.g., if events are delivered out of order, so an add has
  // already been synthesized).
  if (state->flutter_state_is_added &&
      event_data.phase == FlutterPointerPhase::kAdd) {
    return;
  }

  FlutterPointerEvent event = event_data;
  event.device_kind = state->device_kind;
  event.device = state->pointer_id;
  event.buttons = state->buttons;
  event.view_id = view_id_;
  if (event_data.phase != FlutterPointerPhase::kPanZoomUpdate) {
    event.rotation = static_cast<double>(state->rotation) * (M_PI / 180);
  }
  event.pressure = state->pressure;
  // Normalized between 0 and 1024 by the windows API
  event.pressure_min = 0;
  event.pressure_max = kMaxPenPressure;

  // Set metadata that's always the same regardless of the event.
  event.struct_size = sizeof(event);
  event.timestamp =
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::high_resolution_clock::now().time_since_epoch())
          .count();

  send_pointer_event_(event);

  if (event_data.phase == FlutterPointerPhase::kAdd) {
    state->flutter_state_is_added = true;
  } else if (event_data.phase == FlutterPointerPhase::kRemove) {
    auto it = pointer_states_.find(state->pointer_id);
    if (it != pointer_states_.end()) {
      pointer_states_.erase(it);
    }
  }
}

}  // namespace flutter
