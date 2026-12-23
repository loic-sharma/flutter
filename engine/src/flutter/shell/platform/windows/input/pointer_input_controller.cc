// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/pointer_input_controller.h"

#include <chrono>
#include <cmath>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/platform/windowsx_shim.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr uint32_t kMinTouchDeviceId = 0;
constexpr uint32_t kMaxTouchDeviceId = 128;
constexpr int kMaxPenPressure = 1024;
constexpr int kShift = 1 << 0;
constexpr int kControl = 1 << 3;

uint64_t ConvertWinButtonToFlutterButton(UINT button) {
  switch (button) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
      return kFlutterPointerButtonMousePrimary;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
      return kFlutterPointerButtonMouseSecondary;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
      return kFlutterPointerButtonMouseMiddle;
    case XBUTTON1:
      return kFlutterPointerButtonMouseBack;
    case XBUTTON2:
      return kFlutterPointerButtonMouseForward;
  }
  FML_LOG(WARNING) << "Mouse button not recognized: " << button;
  return 0;
}

uint64_t ConvertWinMouseStateToFlutterButtons(WPARAM wparam) {
  uint64_t flutter_buttons = 0;
  if (wparam & MK_LBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMousePrimary;
  }
  if (wparam & MK_RBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMouseSecondary;
  }
  if (wparam & MK_MBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMouseMiddle;
  }
  if (wparam & MK_XBUTTON1) {
    flutter_buttons |= kFlutterPointerButtonMouseBack;
  }
  if (wparam & MK_XBUTTON2) {
    flutter_buttons |= kFlutterPointerButtonMouseForward;
  }
  return flutter_buttons;
}

uint64_t ConvertWinStylusFlagsToFlutterButtons(UINT pen_flags,
                                               UINT pointer_flags) {
  uint64_t flutter_buttons = 0;
  if ((pointer_flags & POINTER_FLAG_INCONTACT) == 0) {
    return flutter_buttons;
  }
  flutter_buttons |= kFlutterPointerButtonStylusContact;
  if (pen_flags & PEN_FLAG_BARREL) {
    flutter_buttons |= kFlutterPointerButtonStylusPrimary;
  }
  if (pen_flags & PEN_FLAG_ERASER) {
    flutter_buttons |= kFlutterPointerButtonStylusSecondary;
  }
  return flutter_buttons;
}

uint64_t ConvertWinPointerFlagsToFlutterButtons(UINT flags) {
  uint64_t flutter_buttons = 0;
  if ((flags & POINTER_FLAG_INCONTACT) == 0) {
    return flutter_buttons;
  }
  if (flags & POINTER_FLAG_FIRSTBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMousePrimary;
  }
  if (flags & POINTER_FLAG_SECONDBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMouseSecondary;
  }
  if (flags & POINTER_FLAG_THIRDBUTTON) {
    flutter_buttons |= kFlutterPointerButtonMouseMiddle;
  }
  return flutter_buttons;
}

}  // namespace

PointerInputController::PointerInputController(
    PointerInputDelegate* delegate,
    std::shared_ptr<WindowsProcTable> windows_proc_table)
    : delegate_(delegate),
      windows_proc_table_(std::move(windows_proc_table)),
      touch_id_generator_(kMinTouchDeviceId, kMaxTouchDeviceId) {
  FML_DCHECK(delegate_ != nullptr);
  if (!windows_proc_table_) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }
}

PointerInputController::~PointerInputController() = default;

void PointerInputController::RegisterMessageHandlers(
    WindowMessageRouter& router) {
  router.RegisterHandler(WM_MOUSEMOVE, this);
  router.RegisterHandler(WM_MOUSELEAVE, this);
  router.RegisterHandler(WM_LBUTTONDOWN, this);
  router.RegisterHandler(WM_RBUTTONDOWN, this);
  router.RegisterHandler(WM_MBUTTONDOWN, this);
  router.RegisterHandler(WM_XBUTTONDOWN, this);
  router.RegisterHandler(WM_LBUTTONUP, this);
  router.RegisterHandler(WM_RBUTTONUP, this);
  router.RegisterHandler(WM_MBUTTONUP, this);
  router.RegisterHandler(WM_XBUTTONUP, this);
  router.RegisterHandler(WM_MOUSEWHEEL, this);
  router.RegisterHandler(WM_MOUSEHWHEEL, this);
  router.RegisterHandler(WM_POINTERDOWN, this);
  router.RegisterHandler(WM_POINTERUPDATE, this);
  router.RegisterHandler(WM_POINTERUP, this);
  router.RegisterHandler(WM_POINTERENTER, this);
  router.RegisterHandler(WM_POINTERLEAVE, this);
}

void PointerInputController::UnregisterMessageHandlers(
    WindowMessageRouter& router) {
  router.UnregisterHandler(this);
}

std::optional<LRESULT> PointerInputController::HandleWindowMessage(
    HWND hwnd,
    UINT message,
    WPARAM wparam,
    LPARAM lparam) {
  switch (message) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERENTER:
    case WM_POINTERLEAVE:
      HandlePointerMessage(hwnd, message, wparam, lparam);
      return std::nullopt;
    case WM_MOUSEMOVE: {
      FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
      if (device_kind == kFlutterPointerDeviceKindMouse) {
        TrackMouseLeaveEvent(hwnd);

        const int x_pos = GET_X_LPARAM(lparam);
        const int y_pos = GET_Y_LPARAM(lparam);
        mouse_x_ = static_cast<double>(x_pos);
        mouse_y_ = static_cast<double>(y_pos);

        int mods = 0;
        if (wparam & MK_CONTROL) {
          mods |= kControl;
        }
        if (wparam & MK_SHIFT) {
          mods |= kShift;
        }

        // Ignore mouse move events with buttons pressed when this window does
        // not hold capture (mid-drag window switch).
        // See: https://github.com/flutter/flutter/issues/189583
        const uint64_t buttons = ConvertWinMouseStateToFlutterButtons(wparam);
        if (buttons != 0 && delegate_->GetCapture() != hwnd) {
          return std::nullopt;
        }

        OnPointerMove(mouse_x_, mouse_y_, device_kind, kDefaultPointerDeviceId,
                      buttons, /*rotation=*/0, /*pressure=*/0, mods);
      }
      return std::nullopt;
    }
    case WM_MOUSELEAVE: {
      FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
      if (device_kind == kFlutterPointerDeviceKindMouse) {
        OnPointerLeave(mouse_x_, mouse_y_, device_kind,
                       kDefaultPointerDeviceId);
      }
      tracking_mouse_leave_ = false;
      return std::nullopt;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN: {
      FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
      if (device_kind != kFlutterPointerDeviceKindMouse) {
        return std::nullopt;
      }

      delegate_->SetCapture(hwnd);

      UINT button_pressed = message;
      if (message == WM_XBUTTONDOWN) {
        button_pressed = GET_XBUTTON_WPARAM(wparam);
      }
      const int x_pos = GET_X_LPARAM(lparam);
      const int y_pos = GET_Y_LPARAM(lparam);
      const uint64_t flutter_button =
          ConvertWinButtonToFlutterButton(button_pressed);

      OnPointerDown(static_cast<double>(x_pos), static_cast<double>(y_pos),
                    device_kind, kDefaultPointerDeviceId, flutter_button,
                    /*rotation=*/0, /*pressure=*/0);
      return std::nullopt;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_XBUTTONUP: {
      FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
      if (device_kind != kFlutterPointerDeviceKindMouse) {
        return std::nullopt;
      }

      UINT button_pressed = message;
      if (message == WM_XBUTTONUP) {
        button_pressed = GET_XBUTTON_WPARAM(wparam);
      }
      const int x_pos = GET_X_LPARAM(lparam);
      const int y_pos = GET_Y_LPARAM(lparam);
      const uint64_t flutter_button =
          ConvertWinButtonToFlutterButton(button_pressed);

      if ((wparam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 |
                     MK_XBUTTON2)) == 0) {
        delegate_->ReleaseCapture();
      }

      OnPointerUp(static_cast<double>(x_pos), static_cast<double>(y_pos),
                  device_kind, kDefaultPointerDeviceId, flutter_button);
      return std::nullopt;
    }
    case WM_MOUSEWHEEL:
      HandleWindowScroll(hwnd, 0.0,
                         -(static_cast<short>(HIWORD(wparam)) /
                           static_cast<double>(WHEEL_DELTA)),
                         kFlutterPointerDeviceKindMouse,
                         kDefaultPointerDeviceId);
      return std::nullopt;
    case WM_MOUSEHWHEEL:
      HandleWindowScroll(
          hwnd,
          static_cast<short>(HIWORD(wparam)) / static_cast<double>(WHEEL_DELTA),
          0.0, kFlutterPointerDeviceKindMouse, kDefaultPointerDeviceId);
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

void PointerInputController::HandlePointerMessage(HWND hwnd,
                                                  UINT message,
                                                  WPARAM wparam,
                                                  LPARAM lparam) {
  if (message == WM_POINTERENTER) {
    // kAdd is synthesized on the first pointer down or update event.
    return;
  }

  POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
  delegate_->ScreenToClient(hwnd, &pt);
  const auto x = static_cast<double>(pt.x);
  const auto y = static_cast<double>(pt.y);
  const auto pointer_id = GET_POINTERID_WPARAM(wparam);

  POINTER_INFO pointer_info = {};
  if (!windows_proc_table_->GetPointerInfo(pointer_id, &pointer_info)) {
    return;
  }

  UINT32 pressure = 0;
  UINT32 rotation = 0;
  bool is_inverted = false;
  uint64_t flutter_button =
      ConvertWinPointerFlagsToFlutterButtons(pointer_info.pointerFlags);
  if (pointer_info.pointerType == PT_PEN) {
    POINTER_PEN_INFO pen_info = {};
    if (windows_proc_table_->GetPointerPenInfo(pointer_id, &pen_info)) {
      pressure = pen_info.pressure;
      rotation = pen_info.rotation;
      is_inverted = (pen_info.penFlags & PEN_FLAG_INVERTED) != 0;
      flutter_button = ConvertWinStylusFlagsToFlutterButtons(
          pen_info.penFlags, pointer_info.pointerFlags);
    }
  }

  const int32_t touch_id =
      static_cast<int32_t>(touch_id_generator_.GetGeneratedId(pointer_id));
  FlutterPointerDeviceKind device_kind = kFlutterPointerDeviceKindMouse;
  switch (pointer_info.pointerType) {
    case PT_TOUCH:
      device_kind = kFlutterPointerDeviceKindTouch;
      break;
    case PT_PEN:
      device_kind = is_inverted ? kFlutterPointerDeviceKindInvertedStylus
                                : kFlutterPointerDeviceKindStylus;
      break;
    case PT_MOUSE:
      device_kind = kFlutterPointerDeviceKindMouse;
      break;
    case PT_TOUCHPAD:
      device_kind = kFlutterPointerDeviceKindTrackpad;
      break;
    default:
      FML_LOG(ERROR) << "Unrecognized device key " << pointer_info.pointerType;
      break;
  }

  if (message == WM_POINTERDOWN) {
    OnPointerDown(x, y, device_kind, touch_id, flutter_button, rotation,
                  pressure);
  } else if (message == WM_POINTERUPDATE) {
    OnPointerMove(x, y, device_kind, touch_id, flutter_button, rotation,
                  pressure, /*modifiers_state=*/0);
  } else if (message == WM_POINTERUP) {
    OnPointerUp(x, y, device_kind, touch_id, flutter_button);
    // Keep tracking hover events between WM_POINTERUP and WM_POINTERLEAVE.
  } else if (message == WM_POINTERLEAVE) {
    OnPointerLeave(x, y, device_kind, touch_id);
    touch_id_generator_.ReleaseNumber(pointer_id);
  }
}

void PointerInputController::HandleWindowScroll(
    HWND hwnd,
    double delta_x,
    double delta_y,
    FlutterPointerDeviceKind device_kind,
    int32_t device_id) {
  POINT point = {};
  delegate_->GetCursorPos(&point);
  delegate_->ScreenToClient(hwnd, &point);
  OnScroll(static_cast<double>(point.x), static_cast<double>(point.y), delta_x,
           delta_y, static_cast<int>(GetScrollOffsetMultiplier()), device_kind,
           device_id);
}

void PointerInputController::TrackMouseLeaveEvent(HWND hwnd) {
  if (!tracking_mouse_leave_) {
    TRACKMOUSEEVENT tme = {};
    tme.cbSize = sizeof(tme);
    tme.hwndTrack = hwnd;
    tme.dwFlags = TME_LEAVE;
    delegate_->TrackMouseEvent(&tme);
    tracking_mouse_leave_ = true;
  }
}

FlutterPointerDeviceKind PointerInputController::GetFlutterPointerDeviceKind()
    const {
  constexpr LPARAM kTouchOrPenSignature = 0xFF515700;
  constexpr LPARAM kTouchSignature = kTouchOrPenSignature | 0x80;
  constexpr LPARAM kSignatureMask = 0xFFFFFF00;
  const LPARAM info = delegate_->GetMessageExtraInfo();
  if ((info & kSignatureMask) == kTouchOrPenSignature) {
    if ((info & kTouchSignature) == kTouchSignature) {
      return kFlutterPointerDeviceKindTouch;
    }
    return kFlutterPointerDeviceKindStylus;
  }
  return kFlutterPointerDeviceKindMouse;
}

float PointerInputController::GetScrollOffsetMultiplier() const {
  const UINT lines_per_scroll = delegate_->GetWheelScrollLines();
  return static_cast<float>(lines_per_scroll) * 100.0f / 3.0f;
}

POINT PointerInputController::GetPrimaryPointerLocation() const {
  POINT point = {};
  delegate_->GetCursorPos(&point);
  delegate_->ScreenToClient(delegate_->GetWindowHandle(), &point);
  return point;
}

void PointerInputController::OnPointerMove(double x,
                                           double y,
                                           FlutterPointerDeviceKind device_kind,
                                           int32_t device_id,
                                           uint64_t buttons,
                                           uint32_t rotation,
                                           uint32_t pressure,
                                           int modifiers_state) {
  delegate_->SyncModifiersIfNeeded(modifiers_state);
  PointerState* state = GetOrCreatePointerState(device_kind, device_id);
  state->buttons = buttons;
  state->rotation = rotation;
  state->pressure = pressure;
  SendPointerMove(x, y, state);
}

void PointerInputController::OnPointerDown(double x,
                                           double y,
                                           FlutterPointerDeviceKind device_kind,
                                           int32_t device_id,
                                           uint64_t buttons,
                                           uint32_t rotation,
                                           uint32_t pressure) {
  if (buttons != 0) {
    PointerState* state = GetOrCreatePointerState(device_kind, device_id);
    state->buttons |= buttons;
    state->rotation = rotation;
    state->pressure = pressure;
    SendPointerDown(x, y, state);
  }
}

void PointerInputController::OnPointerUp(double x,
                                         double y,
                                         FlutterPointerDeviceKind device_kind,
                                         int32_t device_id,
                                         uint64_t buttons) {
  PointerState* state = GetOrCreatePointerState(device_kind, device_id);
  const uint64_t released_buttons = buttons == 0 ? state->buttons : buttons;
  if (released_buttons != 0) {
    state->buttons &= ~released_buttons;
    SendPointerUp(x, y, state);
  }
}

void PointerInputController::OnPointerLeave(
    double x,
    double y,
    FlutterPointerDeviceKind device_kind,
    int32_t device_id) {
  SendPointerLeave(x, y, GetOrCreatePointerState(device_kind, device_id));
}

void PointerInputController::OnPointerHover(
    double x,
    double y,
    FlutterPointerDeviceKind device_kind,
    int32_t device_id,
    uint32_t rotation,
    uint32_t pressure) {
  OnPointerMove(x, y, device_kind, device_id, /*buttons=*/0, rotation, pressure,
                /*modifiers_state=*/0);
}

void PointerInputController::OnScroll(double x,
                                      double y,
                                      double delta_x,
                                      double delta_y,
                                      int scroll_offset_multiplier,
                                      FlutterPointerDeviceKind device_kind,
                                      int32_t device_id) {
  PointerState* state = GetOrCreatePointerState(device_kind, device_id);

  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.signal_kind = FlutterPointerSignalKind::kFlutterPointerSignalKindScroll;
  event.scroll_delta_x = delta_x * scroll_offset_multiplier;
  event.scroll_delta_y = delta_y * scroll_offset_multiplier;
  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

void PointerInputController::OnPointerPanZoomStart(int32_t device_id) {
  const POINT point = GetPrimaryPointerLocation();
  const auto x = static_cast<double>(point.x);
  const auto y = static_cast<double>(point.y);
  PointerState* state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);
  state->pan_zoom_start_x = x;
  state->pan_zoom_start_y = y;
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.phase = FlutterPointerPhase::kPanZoomStart;
  SendPointerEventWithData(event, state);
}

void PointerInputController::OnPointerPanZoomUpdate(int32_t device_id,
                                                    double pan_x,
                                                    double pan_y,
                                                    double scale,
                                                    double rotation) {
  PointerState* state =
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

void PointerInputController::OnPointerPanZoomEnd(int32_t device_id) {
  PointerState* state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);
  FlutterPointerEvent event = {};
  event.x = state->pan_zoom_start_x;
  event.y = state->pan_zoom_start_y;
  event.phase = FlutterPointerPhase::kPanZoomEnd;
  SendPointerEventWithData(event, state);
}

void PointerInputController::OnScrollInertiaCancel(int32_t device_id) {
  const POINT point = GetPrimaryPointerLocation();
  PointerState* state =
      GetOrCreatePointerState(kFlutterPointerDeviceKindTrackpad, device_id);

  FlutterPointerEvent event = {};
  event.x = static_cast<double>(point.x);
  event.y = static_cast<double>(point.y);
  event.signal_kind =
      FlutterPointerSignalKind::kFlutterPointerSignalKindScrollInertiaCancel;
  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

PointerInputController::PointerState*
PointerInputController::GetOrCreatePointerState(
    FlutterPointerDeviceKind device_kind,
    int32_t device_id) {
  const int32_t pointer_id =
      (static_cast<int32_t>(device_kind) << 28) | device_id;

  auto [it, added] = pointer_states_.try_emplace(pointer_id, nullptr);
  if (added) {
    auto state = std::make_unique<PointerState>();
    state->device_kind = device_kind;
    state->pointer_id = pointer_id;
    it->second = std::move(state);
  }

  return it->second.get();
}

void PointerInputController::SetEventPhaseFromCursorButtonState(
    FlutterPointerEvent* event_data,
    const PointerState* state) const {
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

void PointerInputController::SendPointerMove(double x,
                                             double y,
                                             PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
}

void PointerInputController::SendPointerDown(double x,
                                             double y,
                                             PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);

  state->flutter_state_is_down = true;
}

void PointerInputController::SendPointerUp(double x,
                                           double y,
                                           PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;

  SetEventPhaseFromCursorButtonState(&event, state);
  SendPointerEventWithData(event, state);
  if (event.phase == FlutterPointerPhase::kUp) {
    state->flutter_state_is_down = false;
  }
}

void PointerInputController::SendPointerLeave(double x,
                                              double y,
                                              PointerState* state) {
  FlutterPointerEvent event = {};
  event.x = x;
  event.y = y;
  event.phase = FlutterPointerPhase::kRemove;
  SendPointerEventWithData(event, state);
}

void PointerInputController::SendPointerEventWithData(
    const FlutterPointerEvent& event_data,
    PointerState* state) {
  if (!state->flutter_state_is_added &&
      event_data.phase != FlutterPointerPhase::kAdd) {
    FlutterPointerEvent event = {};
    event.phase = FlutterPointerPhase::kAdd;
    event.x = event_data.x;
    event.y = event_data.y;
    event.buttons = 0;
    SendPointerEventWithData(event, state);
  }

  if (state->flutter_state_is_added &&
      event_data.phase == FlutterPointerPhase::kAdd) {
    return;
  }

  FlutterPointerEvent event = event_data;
  event.device_kind = state->device_kind;
  event.device = state->pointer_id;
  event.buttons = state->buttons;
  event.view_id = delegate_->GetViewId();
  event.rotation = static_cast<double>(state->rotation) * (M_PI / 180.0);
  event.pressure = state->pressure;
  event.pressure_min = 0;
  event.pressure_max = kMaxPenPressure;

  event.struct_size = sizeof(event);
  event.timestamp =
      std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::high_resolution_clock::now().time_since_epoch())
          .count();

  delegate_->SendPointerEvent(event);

  if (event_data.phase == FlutterPointerPhase::kAdd) {
    state->flutter_state_is_added = true;
  } else if (event_data.phase == FlutterPointerPhase::kRemove) {
    pointer_states_.erase(state->pointer_id);
  }
}

}  // namespace windows_embedder
}  // namespace flutter
