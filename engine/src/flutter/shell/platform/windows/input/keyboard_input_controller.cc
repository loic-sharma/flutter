// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_input_controller.h"

#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/input/keyboard_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr size_t kMaxPendingEvents = 1000;

bool IsKeyDownAltRight(int action, int virtual_key, bool extended) {
  return virtual_key == VK_RMENU && extended &&
         (action == WM_KEYDOWN || action == WM_SYSKEYDOWN);
}

bool IsKeyUpAltRight(int action, int virtual_key, bool extended) {
  return virtual_key == VK_RMENU && extended &&
         (action == WM_KEYUP || action == WM_SYSKEYUP);
}

bool IsKeyDownCtrlLeft(int action, int virtual_key) {
  return virtual_key == VK_LCONTROL &&
         (action == WM_KEYDOWN || action == WM_SYSKEYDOWN);
}

char32_t CodePointFromSurrogatePair(wchar_t high, wchar_t low) {
  return 0x10000 + ((static_cast<char32_t>(high) & 0x000003FF) << 10) +
         (low & 0x3FF);
}

uint16_t ResolveKeyCode(uint16_t original, bool extended, uint8_t scancode) {
  switch (original) {
    case VK_SHIFT:
    case VK_LSHIFT:
      return static_cast<uint16_t>(
          ::MapVirtualKey(scancode, MAPVK_VSC_TO_VK_EX));
    case VK_MENU:
    case VK_LMENU:
      return extended ? VK_RMENU : VK_LMENU;
    case VK_CONTROL:
    case VK_LCONTROL:
      return extended ? VK_RCONTROL : VK_LCONTROL;
    default:
      return original;
  }
}

// Returns |lparam| with the scan code of a Shift key message replaced by the
// standard ShiftLeft or ShiftRight scan code, and the extended bit cleared.
// See https://github.com/flutter/flutter/issues/181907.
LPARAM NormalizeShiftLParam(WPARAM wparam, LPARAM lparam) {
  if (wparam != VK_SHIFT && wparam != VK_LSHIFT && wparam != VK_RSHIFT) {
    return lparam;
  }
  constexpr LPARAM kScanCodeAndExtendedMask = LPARAM{0x1ff} << 16;
  const LPARAM scancode = (lparam >> 16) & 0xff;
  const LPARAM normalized =
      (wparam == VK_RSHIFT || scancode == kScanCodeShiftRight)
          ? kScanCodeShiftRight
          : kScanCodeShiftLeft;
  return (lparam & ~kScanCodeAndExtendedMask) | (normalized << 16);
}

bool IsPrintable(uint32_t c) {
  constexpr char32_t kMinPrintable = ' ';
  constexpr char32_t kDelete = 0x7F;
  return c >= kMinPrintable && c != kDelete;
}

bool IsSysAction(UINT action) {
  return action == WM_SYSKEYDOWN || action == WM_SYSKEYUP ||
         action == WM_SYSCHAR || action == WM_SYSDEADCHAR;
}

}  // namespace

KeyboardInputController::KeyboardInputController(Delegate* delegate)
    : delegate_(delegate), alive_flag_(std::make_shared<bool>(true)) {
  FML_DCHECK(delegate_ != nullptr);
}

KeyboardInputController::~KeyboardInputController() {
  *alive_flag_ = false;
}

void KeyboardInputController::RegisterMessageHandlers(
    WindowMessageRouter& router) {
  router.RegisterHandler(WM_UNICHAR, this);
  router.RegisterHandler(WM_DEADCHAR, this);
  router.RegisterHandler(WM_SYSDEADCHAR, this);
  router.RegisterHandler(WM_CHAR, this);
  router.RegisterHandler(WM_SYSCHAR, this);
  router.RegisterHandler(WM_KEYDOWN, this);
  router.RegisterHandler(WM_SYSKEYDOWN, this);
  router.RegisterHandler(WM_KEYUP, this);
  router.RegisterHandler(WM_SYSKEYUP, this);
}

std::optional<LRESULT> KeyboardInputController::HandleWindowMessage(
    HWND /*hwnd*/,
    UINT message,
    WPARAM wparam,
    LPARAM lparam) {
  switch (message) {
    case WM_UNICHAR:
      // Tell third-party apps we support Unicode.
      if (wparam == UNICODE_NOCHAR) {
        return TRUE;
      }
      // DefWindowProc will send WM_CHAR for this WM_UNICHAR.
      return std::nullopt;
    case WM_DEADCHAR:
    case WM_SYSDEADCHAR:
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
      if (HandleMessage(message, wparam, lparam)) {
        return 0;
      }
      // Prevent default proc for WM_SYSKEYUP which unfocuses the window and
      // sends WM_MOUSELEAVE.
      if (message == WM_SYSKEYUP) {
        return 0;
      }
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

void KeyboardInputController::RedispatchEvent(
    std::unique_ptr<PendingEvent> event) {
  for (const Win32Message& message : event->session) {
    // Never redispatch sys keys, because their original messages have been
    // passed to the system default processor.
    if (IsSysAction(message.action)) {
      continue;
    }
    pending_redispatches_.push_back(message);
    UINT result = delegate_->Win32DispatchMessage(
        message.action, message.wparam, message.lparam);
    if (result != 0) {
      FML_LOG(ERROR) << "Unable to synthesize event for keyboard event.";
    }
  }
  if (pending_redispatches_.size() > kMaxPendingEvents) {
    FML_LOG(ERROR)
        << "There are " << pending_redispatches_.size()
        << " keyboard events that have not yet received a response from the "
        << "framework. Are responses being sent?";
  }
}

bool KeyboardInputController::RemoveRedispatchedMessage(UINT action,
                                                        WPARAM wparam,
                                                        LPARAM lparam) {
  for (auto iter = pending_redispatches_.begin();
       iter != pending_redispatches_.end(); ++iter) {
    if (action == iter->action && wparam == iter->wparam) {
      pending_redispatches_.erase(iter);
      return true;
    }
  }
  return false;
}

bool KeyboardInputController::HandleMessage(UINT action,
                                            WPARAM wparam,
                                            LPARAM lparam) {
  if (RemoveRedispatchedMessage(action, wparam, lparam)) {
    return false;
  }
  switch (action) {
    case WM_DEADCHAR:
    case WM_SYSDEADCHAR:
    case WM_CHAR:
    case WM_SYSCHAR: {
      const Win32Message message =
          Win32Message{.action = action, .wparam = wparam, .lparam = lparam};
      current_session_.push_back(message);

      char32_t code_point;
      if (message.IsHighSurrogate()) {
        // A high surrogate is always followed by a low surrogate. Process the
        // session later and consider this message handled.
        return true;
      } else if (message.IsLowSurrogate()) {
        const Win32Message* last_message =
            current_session_.size() <= 1
                ? nullptr
                : &current_session_[current_session_.size() - 2];
        if (last_message == nullptr || !last_message->IsHighSurrogate()) {
          return false;
        }
        code_point = CodePointFromSurrogatePair(
            static_cast<wchar_t>(last_message->wparam),
            static_cast<wchar_t>(message.wparam));
      } else {
        code_point = static_cast<wchar_t>(message.wparam);
      }

      if (current_session_.front().IsGeneralKeyDown()) {
        const Win32Message first_message = current_session_.front();
        const uint8_t scancode = static_cast<uint8_t>((lparam >> 16) & 0xff);
        const uint16_t key_code = static_cast<uint16_t>(first_message.wparam);
        const bool extended = ((lparam >> 24) & 0x01) == 0x01;
        const bool was_down = (lparam & 0x40000000) != 0;

        char32_t character;
        if (action == WM_DEADCHAR || action == WM_SYSDEADCHAR) {
          // Always OR with kDeadKeyCharMask because in rare layouts (e.g., US
          // INTL Shift-6 circumflex) MapVirtualKey omits the dead key bit.
          character = delegate_->Win32MapVkToChar(key_code) | kDeadKeyCharMask;
        } else {
          // Filter control characters such as 0x01 for Ctrl-A.
          character = IsPrintable(code_point) ? code_point : 0;
        }
        auto event = std::make_unique<PendingEvent>(PendingEvent{
            .key = key_code,
            .scancode = scancode,
            .action = first_message.action,
            .character = character,
            .extended = extended,
            .was_down = was_down,
            .session = std::move(current_session_),
        });

        pending_events_.push_back(std::move(event));
        ProcessNextEvent();

        // SYS messages must not be consumed so they pass to DefWindowProc.
        return !IsSysAction(action);
      }

      // Standalone WM_CHAR without preceding key down: dispatch text
      // directly.
      if (action == WM_CHAR) {
        auto event = std::make_unique<PendingEvent>(PendingEvent{
            .action = WM_CHAR,
            .character = code_point,
            .session = std::move(current_session_),
        });
        pending_events_.push_back(std::move(event));
        ProcessNextEvent();
      }
      return true;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
      if (wparam == VK_PACKET) {
        return false;
      }

      const LPARAM key_lparam = NormalizeShiftLParam(wparam, lparam);
      const uint8_t scancode = static_cast<uint8_t>((key_lparam >> 16) & 0xff);
      const bool extended = ((key_lparam >> 24) & 0x01) == 0x01;
      const uint16_t key_code =
          ResolveKeyCode(static_cast<uint16_t>(wparam), extended, scancode);
      const bool was_down = (key_lparam & 0x40000000) != 0;

      // AltGr workaround: forge CtrlLeft key up when AltRight is released.
      if (IsKeyDownAltRight(action, key_code, extended)) {
        if (last_key_is_ctrl_left_down_) {
          should_synthesize_ctrl_left_up_ = true;
        }
      }
      if (IsKeyDownCtrlLeft(action, key_code)) {
        last_key_is_ctrl_left_down_ = true;
        ctrl_left_scancode_ = scancode;
        should_synthesize_ctrl_left_up_ = false;
      } else {
        last_key_is_ctrl_left_down_ = false;
      }
      if (IsKeyUpAltRight(action, key_code, extended)) {
        if (should_synthesize_ctrl_left_up_) {
          should_synthesize_ctrl_left_up_ = false;
          const LPARAM forged_lparam =
              (1 /* repeat_count */ << 0) | (ctrl_left_scancode_ << 16) |
              (0 /* extended */ << 24) | (1 /* prev_state */ << 30) |
              (1 /* transition */ << 31);
          delegate_->Win32DispatchMessage(WM_KEYUP, VK_CONTROL, forged_lparam);
        }
      }

      current_session_.clear();
      // Preserve the original message for redispatch if unhandled.
      current_session_.push_back(
          Win32Message{.action = action, .wparam = wparam, .lparam = lparam});
      const bool is_keydown_message =
          (action == WM_KEYDOWN || action == WM_SYSKEYDOWN);
      const uint32_t character =
          delegate_->Win32MapVkToChar(static_cast<uint32_t>(wparam));
      const UINT next_key_action = PeekNextMessageType(WM_KEYFIRST, WM_KEYLAST);
      const bool has_char_action =
          (next_key_action == WM_DEADCHAR ||
           next_key_action == WM_SYSDEADCHAR || next_key_action == WM_CHAR ||
           next_key_action == WM_SYSCHAR);
      if (character > 0 && is_keydown_message && has_char_action) {
        return true;
      }

      auto event = std::make_unique<PendingEvent>(PendingEvent{
          .key = key_code,
          .scancode = scancode,
          .action = action,
          .character = 0,
          .extended = extended,
          .was_down = was_down,
          .session = std::move(current_session_),
      });
      pending_events_.push_back(std::move(event));
      ProcessNextEvent();
      return !IsSysAction(action);
    }

    default:
      FML_LOG(FATAL) << "No event handler for keyboard event with action "
                     << action;
  }
  return false;
}

void KeyboardInputController::ProcessNextEvent() {
  if (processing_event_ || pending_events_.empty()) {
    return;
  }
  processing_event_ = true;
  auto pending_event = std::move(pending_events_.front());
  pending_events_.pop_front();
  std::weak_ptr<bool> alive_weak = alive_flag_;
  PerformProcessEvent(std::move(pending_event), [this, alive_weak] {
    if (alive_weak.expired() || !*alive_weak.lock()) {
      return;
    }
    FML_DCHECK(processing_event_);
    processing_event_ = false;
    ProcessNextEvent();
  });
}

void KeyboardInputController::PerformProcessEvent(
    std::unique_ptr<PendingEvent> event,
    std::function<void()> callback) {
  if (event->action == WM_CHAR) {
    DispatchText(*event);
    callback();
    return;
  }

  PendingEvent* event_p = event.release();
  std::weak_ptr<bool> alive_weak = alive_flag_;
  delegate_->OnKey(static_cast<int>(event_p->key), event_p->scancode,
                   static_cast<int>(event_p->action), event_p->character,
                   event_p->extended, event_p->was_down,
                   [this, alive_weak, event_p,
                    callback = std::move(callback)](bool handled) {
                     std::unique_ptr<PendingEvent> owned_event(event_p);
                     if (alive_weak.expired() || !*alive_weak.lock()) {
                       return;
                     }
                     HandleOnKeyResult(std::move(owned_event), handled);
                     callback();
                   });
}

void KeyboardInputController::HandleOnKeyResult(
    std::unique_ptr<PendingEvent> event,
    bool framework_handled) {
  const UINT last_action = event->session.back().action;
  const bool handled = framework_handled || IsSysAction(last_action);

  if (handled) {
    return;
  }

  if (last_action == WM_CHAR) {
    DispatchText(*event);
  }

  RedispatchEvent(std::move(event));
}

void KeyboardInputController::DispatchText(const PendingEvent& event) {
  FML_DCHECK(!event.session.empty());
  const bool is_printable =
      IsPrintable(static_cast<uint32_t>(event.session.back().wparam));
  if (event.character != 0 && is_printable) {
    const auto text = EncodeUtf16(event.character);
    delegate_->OnText(text);
  }
}

UINT KeyboardInputController::PeekNextMessageType(UINT w_msg_filter_min,
                                                  UINT w_msg_filter_max) {
  MSG next_message = {};
  const BOOL has_msg = delegate_->Win32PeekMessage(
      &next_message, w_msg_filter_min, w_msg_filter_max, PM_NOREMOVE);
  if (!has_msg) {
    return 0;
  }
  return next_message.message;
}

}  // namespace windows_embedder
}  // namespace flutter
