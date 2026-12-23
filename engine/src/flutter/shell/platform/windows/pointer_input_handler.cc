// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/pointer_input_handler.h"

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/keyboard_utils.h"
#include "flutter/shell/platform/windows/windows_proc_table.h"
#include "flutter/shell/platform/windows/windowsx_shim.h"

namespace flutter {

namespace {

constexpr int kMinTouchDeviceId = 0;
constexpr int kMaxTouchDeviceId = 128;

constexpr int kLinesPerScrollWindowsDefault = 3;

constexpr int32_t kDefaultPointerDeviceId = 0;

// This method is only valid during a window message related to mouse/touch
// input.
// See
// https://docs.microsoft.com/en-us/windows/win32/tablet/system-events-and-mouse-messages?redirectedfrom=MSDN#distinguishing-pen-input-from-mouse-and-touch.
FlutterPointerDeviceKind GetFlutterPointerDeviceKind() {
  constexpr LPARAM kTouchOrPenSignature = 0xFF515700;
  constexpr LPARAM kTouchSignature = kTouchOrPenSignature | 0x80;
  constexpr LPARAM kSignatureMask = 0xFFFFFF00;
  LPARAM info = ::GetMessageExtraInfo();
  if ((info & kSignatureMask) == kTouchOrPenSignature) {
    if ((info & kTouchSignature) == kTouchSignature) {
      return kFlutterPointerDeviceKindTouch;
    }
    return kFlutterPointerDeviceKindStylus;
  }
  return kFlutterPointerDeviceKindMouse;
}

// Translates button codes from Win32 API to FlutterPointerMouseButtons.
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

// Translates mouse button state from Win32 API to FlutterPointerMouseButtons.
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

// Translate stylus pointer flags from Win32 API to FlutterPointerStylusButtons.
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

// Translate pointer flags from Win32 API to Flutter pointer buttons.
uint64_t ConvertWinPointerFlagsToFlutterButtons(UINT flags) {
  uint64_t flutter_buttons = 0;
  if ((flags & POINTER_FLAG_INCONTACT) == 0) {
    // If the pointer is not in contact, then no buttons should be considered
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

PointerInputHandler::PointerInputHandler(
    Delegate* delegate,
    std::shared_ptr<WindowsProcTable> windows_proc_table)
    : delegate_(delegate),
      windows_proc_table_(std::move(windows_proc_table)),
      touch_id_generator_(kMinTouchDeviceId, kMaxTouchDeviceId) {
  UpdateScrollOffsetMultiplier();
}

PointerInputHandler::~PointerInputHandler() = default;

void PointerInputHandler::UpdateScrollOffsetMultiplier() {
  UINT lines_per_scroll = kLinesPerScrollWindowsDefault;

  // Get lines per scroll wheel value from Windows
  ::SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &lines_per_scroll, 0);

  // This logic is based off Chromium's implementation
  // https://source.chromium.org/chromium/chromium/src/+/main:ui/events/blink/web_input_event_builders_win.cc;l=319-331
  scroll_offset_multiplier_ =
      static_cast<float>(lines_per_scroll) * 100.0f / 3.0f;
}

bool PointerInputHandler::HandleMessage(UINT const message,
                                        WPARAM const wparam,
                                        LPARAM const lparam) {
  if (!delegate_) {
    return false;
  }

  switch (message) {
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERLEAVE:
      OnPointerMessage(message, wparam, lparam);
      return true;
    case WM_MOUSEMOVE:
      OnMouseMove(wparam, lparam);
      return true;
    case WM_MOUSELEAVE:
      OnMouseLeave();
      return true;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
      OnMouseButtonDown(message, wparam, lparam);
      return true;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
    case WM_XBUTTONUP:
      OnMouseButtonUp(message, wparam, lparam);
      return true;
    case WM_MOUSEWHEEL:
      delegate_->OnScroll(0.0,
                          -(static_cast<short>(HIWORD(wparam)) /
                            static_cast<double>(WHEEL_DELTA)),
                          kFlutterPointerDeviceKindMouse,
                          kDefaultPointerDeviceId);
      return true;
    case WM_MOUSEHWHEEL:
      delegate_->OnScroll((static_cast<short>(HIWORD(wparam)) /
                           static_cast<double>(WHEEL_DELTA)),
                          0.0, kFlutterPointerDeviceKindMouse,
                          kDefaultPointerDeviceId);
      return true;
  }
  return false;
}

void PointerInputHandler::OnPointerMessage(UINT const message,
                                           WPARAM const wparam,
                                           LPARAM const lparam) {
  if (!windows_proc_table_) {
    return;
  }

  HWND hwnd = delegate_->GetWindowHandle();
  POINT pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
  if (hwnd != nullptr) {
    ::ScreenToClient(hwnd, &pt);
  }
  auto const x = static_cast<double>(pt.x);
  auto const y = static_cast<double>(pt.y);
  auto const pointer_id = GET_POINTERID_WPARAM(wparam);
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
  auto touch_id = touch_id_generator_.GetGeneratedId(pointer_id);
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
    delegate_->OnPointerDown(x, y, device_kind, touch_id, flutter_button,
                             rotation, pressure);
  } else if (message == WM_POINTERUPDATE) {
    delegate_->OnPointerMove(x, y, device_kind, touch_id, flutter_button,
                             rotation, pressure, /*modifiers_state=*/0);
  } else if (message == WM_POINTERUP) {
    delegate_->OnPointerUp(x, y, device_kind, touch_id, flutter_button);
    // Keep tracking the pointer (especially important for stylus)
    // This allows a stylus to "hover" over the window
  } else if (message == WM_POINTERLEAVE) {
    delegate_->OnPointerLeave(x, y, device_kind, touch_id);
    touch_id_generator_.ReleaseNumber(pointer_id);
  }
}

void PointerInputHandler::OnMouseMove(WPARAM const wparam,
                                      LPARAM const lparam) {
  FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
  if (device_kind != kFlutterPointerDeviceKindMouse) {
    return;
  }

  HWND hwnd = delegate_->GetWindowHandle();
  TrackMouseLeaveEvent(hwnd);

  int x_pos = GET_X_LPARAM(lparam);
  int y_pos = GET_Y_LPARAM(lparam);
  mouse_x_ = static_cast<double>(x_pos);
  mouse_y_ = static_cast<double>(y_pos);

  int mods = 0;
  if (wparam & MK_CONTROL) {
    mods |= kControl;
  }
  if (wparam & MK_SHIFT) {
    mods |= kShift;
  }

  // Mouse move with mouse buttons pressed but current HWND does not have
  // capture. This can happen when switching windows mid drag - windows
  // will stop honoring current capture and starts sending WM_MOUSEMOVE
  // to the HWND below cursor, but without sending a WM_(LRMX)BUTTONDOWN
  // first. This would confuse pointer tracking in Flutter so it is better
  // to ignore these events. This also matches behavior of other
  // applications where drag like this is ignored despite the mouse
  // capture being lost. https://github.com/flutter/flutter/issues/189583
  auto buttons = ConvertWinMouseStateToFlutterButtons(wparam);
  if (buttons != 0 && (hwnd == nullptr || ::GetCapture() != hwnd)) {
    return;
  }

  delegate_->OnPointerMove(mouse_x_, mouse_y_, device_kind,
                           kDefaultPointerDeviceId, buttons, /*rotation=*/0,
                           /*pressure=*/0, mods);
}

void PointerInputHandler::OnMouseLeave() {
  FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
  if (device_kind == kFlutterPointerDeviceKindMouse) {
    delegate_->OnPointerLeave(mouse_x_, mouse_y_, device_kind,
                              kDefaultPointerDeviceId);
  }

  // Once the tracked event is received, the TrackMouseEvent function
  // resets. Set to false to make sure it's called once mouse movement is
  // detected again.
  tracking_mouse_leave_ = false;
}

void PointerInputHandler::OnMouseButtonDown(UINT const message,
                                            WPARAM const wparam,
                                            LPARAM const lparam) {
  FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
  if (device_kind != kFlutterPointerDeviceKindMouse) {
    return;
  }

  // Capture the pointer in case the user drags outside the client area.
  // In this case, the "mouse leave" event is delayed until the user
  // releases the button.
  if (HWND hwnd = delegate_->GetWindowHandle()) {
    ::SetCapture(hwnd);
  }

  UINT button_pressed = message;
  if (message == WM_XBUTTONDOWN) {
    button_pressed = GET_XBUTTON_WPARAM(wparam);
  }
  int x_pos = GET_X_LPARAM(lparam);
  int y_pos = GET_Y_LPARAM(lparam);
  uint64_t flutter_button = ConvertWinButtonToFlutterButton(button_pressed);

  delegate_->OnPointerDown(static_cast<double>(x_pos),
                           static_cast<double>(y_pos), device_kind,
                           kDefaultPointerDeviceId, flutter_button,
                           /*rotation=*/0, /*pressure=*/0);
}

void PointerInputHandler::OnMouseButtonUp(UINT const message,
                                          WPARAM const wparam,
                                          LPARAM const lparam) {
  FlutterPointerDeviceKind device_kind = GetFlutterPointerDeviceKind();
  if (device_kind != kFlutterPointerDeviceKindMouse) {
    return;
  }

  UINT button_pressed = message;
  if (message == WM_XBUTTONUP) {
    button_pressed = GET_XBUTTON_WPARAM(wparam);
  }
  int x_pos = GET_X_LPARAM(lparam);
  int y_pos = GET_Y_LPARAM(lparam);
  uint64_t flutter_button = ConvertWinButtonToFlutterButton(button_pressed);

  // WM_*BUTTONUP messages use wparam to report which buttons remain
  // pressed after this event; release capture only after the last mouse
  // button is released. WM_*BUTTONDOWN messages already identify the newly
  // pressed button via the message itself.
  // See:
  // https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-lbuttonup
  if ((wparam & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 |
                 MK_XBUTTON2)) == 0) {
    ::ReleaseCapture();
  }

  delegate_->OnPointerUp(static_cast<double>(x_pos), static_cast<double>(y_pos),
                         device_kind, kDefaultPointerDeviceId, flutter_button);
}

void PointerInputHandler::TrackMouseLeaveEvent(HWND hwnd) {
  if (!tracking_mouse_leave_ && hwnd != nullptr) {
    TRACKMOUSEEVENT tme;
    tme.cbSize = sizeof(tme);
    tme.hwndTrack = hwnd;
    tme.dwFlags = TME_LEAVE;
    ::TrackMouseEvent(&tme);
    tracking_mouse_leave_ = true;
  }
}

}  // namespace flutter
