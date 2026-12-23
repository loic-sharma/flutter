// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_INPUT_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_INPUT_CONTROLLER_H_

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

// Consumes raw Win32 keyboard and character messages via WindowMessageHandler,
// pairs WM_KEYDOWN with WM_CHAR/WM_DEADCHAR, buffers UTF-16 surrogate pairs,
// applies the Shift lParam normalization and AltGr CtrlLeft-up workaround,
// dispatches to Delegate::OnKey / Delegate::OnText, and redispatches unhandled
// non-system messages with loop protection.
class KeyboardInputController : public WindowMessageHandler {
 public:
  class Delegate {
   public:
    using KeyEventCallback = std::function<void(bool)>;

    virtual ~Delegate() = default;

    // Called when text input occurs.
    virtual void OnText(const std::u16string& text) = 0;

    // Called when raw keyboard input occurs.
    // The |callback| must be called exactly once.
    virtual void OnKey(int key,
                       int scancode,
                       int action,
                       char32_t character,
                       bool extended,
                       bool was_down,
                       KeyEventCallback callback) = 0;

    virtual BOOL Win32PeekMessage(LPMSG lp_msg,
                                  UINT w_msg_filter_min,
                                  UINT w_msg_filter_max,
                                  UINT w_remove_msg) = 0;

    virtual uint32_t Win32MapVkToChar(uint32_t virtual_key) = 0;

    virtual UINT Win32DispatchMessage(UINT msg,
                                      WPARAM wparam,
                                      LPARAM lparam) = 0;
  };

  using KeyEventCallback = Delegate::KeyEventCallback;

  explicit KeyboardInputController(Delegate* delegate);
  ~KeyboardInputController() override;

  // Registers keyboard and character Win32 messages on |router|.
  void RegisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

  // Processes Win32 keyboard and character messages directly.
  // Returns true if this controller consumes the message synchronously;
  // false if the message should fall through to DefWindowProc (for example
  // redispatched messages, VK_PACKET, or WM_SYS* except WM_SYSKEYUP).
  bool HandleMessage(UINT message, WPARAM wparam, LPARAM lparam);

 protected:
  struct Win32Message {
    UINT action;
    WPARAM wparam;
    LPARAM lparam;

    bool IsHighSurrogate() const { return IS_HIGH_SURROGATE(wparam); }
    bool IsLowSurrogate() const { return IS_LOW_SURROGATE(wparam); }
    bool IsGeneralKeyDown() const {
      return action == WM_KEYDOWN || action == WM_SYSKEYDOWN;
    }
  };

  struct PendingEvent {
    WPARAM key = 0;
    uint8_t scancode = 0;
    UINT action = 0;
    char32_t character = 0;
    bool extended = false;
    bool was_down = false;

    std::vector<Win32Message> session;
  };

  virtual void RedispatchEvent(std::unique_ptr<PendingEvent> event);

 private:
  void ProcessNextEvent();
  void PerformProcessEvent(std::unique_ptr<PendingEvent> event,
                           std::function<void()> callback);
  void HandleOnKeyResult(std::unique_ptr<PendingEvent> event,
                         bool framework_handled);
  void DispatchText(const PendingEvent& event);
  UINT PeekNextMessageType(UINT w_msg_filter_min, UINT w_msg_filter_max);
  bool RemoveRedispatchedMessage(UINT action, WPARAM wparam, LPARAM lparam);

  Delegate* delegate_;
  std::shared_ptr<bool> alive_flag_;

  std::vector<Win32Message> current_session_;

  // AltGr workaround state (https://github.com/flutter/flutter/issues/78005).
  bool last_key_is_ctrl_left_down_ = false;
  uint8_t ctrl_left_scancode_ = 0;
  bool should_synthesize_ctrl_left_up_ = false;

  std::deque<std::unique_ptr<PendingEvent>> pending_events_;
  std::atomic<bool> processing_event_{false};
  std::deque<Win32Message> pending_redispatches_;

  FML_DISALLOW_COPY_AND_ASSIGN(KeyboardInputController);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_INPUT_CONTROLLER_H_
