// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_IME_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_IME_CONTROLLER_H_

#include <windows.h>

#include <optional>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

// Manages Win32 IMM32 context, system caret, and the IME composition state
// machine (replacing legacy TextInputManager and FlutterWindow IME handlers).
class ImeController : public WindowMessageHandler {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    virtual void OnComposeBegin() = 0;
    virtual void OnComposeCommit() = 0;
    virtual void OnComposeEnd() = 0;
    virtual void OnComposeChange(const std::u16string& text,
                                 int cursor_pos) = 0;

    virtual BOOL Win32PeekMessage(LPMSG lp_msg,
                                  UINT w_msg_filter_min,
                                  UINT w_msg_filter_max,
                                  UINT w_remove_msg) = 0;

    virtual LRESULT Win32DefWindowProc(HWND hwnd,
                                       UINT msg,
                                       WPARAM wparam,
                                       LPARAM lparam) = 0;
  };

  explicit ImeController(Delegate* delegate = nullptr,
                         HWND window_handle = nullptr);
  ~ImeController() override;

  // Registers IME and focus messages on |router|.
  void RegisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

  // Sets the window handle with which the IME is associated.
  void SetWindowHandle(HWND window_handle);
  HWND window_handle() const { return window_handle_; }

  // Creates a new IME window and 1x1 system caret.
  void CreateImeWindow();

  // Destroys the current IME window and system caret.
  void DestroyImeWindow();

  // Updates the current IME window and system caret position.
  void UpdateImeWindow();

  // Updates the system caret rect in device pixels and repositions IME windows.
  void UpdateCaretRect(const Rect& rect);

  // Scales |rect| from logical coordinates using |dpi_scale| and updates the
  // IME caret rect.
  void OnCursorRectUpdated(const Rect& rect, float dpi_scale);

  // Aborts active IME composing and resets composing state (e.g., on
  // TextInput.clearClient).
  void ResetComposing();

  // Aborts composing, closes the candidate window, and clears composing string.
  void AbortComposing();

  // Returns the cursor position relative to the start of the composing range.
  virtual long GetComposingCursorPosition() const;

  // Returns the in-progress composing string if IME composing is active.
  virtual std::optional<std::u16string> GetComposingString() const;

  // Returns the committed result string if IME composing is active.
  virtual std::optional<std::u16string> GetResultString() const;

 protected:
  // Reads the string selected by |type| from the IMM context of the window.
  virtual std::optional<std::u16string> ReadImmString(int type) const;

  // System caret hooks exposed for unit testing.
  virtual void CreateSystemCaret(HWND hwnd);
  virtual void DestroySystemCaret();

  virtual void OnImeSetContext(UINT message, WPARAM wparam, LPARAM lparam);
  virtual void OnImeStartComposition(UINT message,
                                     WPARAM wparam,
                                     LPARAM lparam);
  virtual void OnImeComposition(UINT message, WPARAM wparam, LPARAM lparam);
  virtual void OnImeEndComposition(UINT message, WPARAM wparam, LPARAM lparam);
  virtual void OnImeRequest(UINT message, WPARAM wparam, LPARAM lparam);

 private:
  std::optional<std::u16string> GetString(int type) const;
  void MoveImeWindow(HIMC imm_context);
  bool HasQueuedImeResult();
  void BeginImeComposition();
  void EndImeComposition();

  Delegate* delegate_ = nullptr;
  HWND window_handle_ = nullptr;

  bool ime_active_ = false;
  Rect caret_rect_ = {{0, 0}, {0, 0}};

  bool ime_composing_ = false;
  bool ime_composing_implicitly_ = false;
  bool ime_end_composition_deferred_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(ImeController);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_IME_CONTROLLER_H_
