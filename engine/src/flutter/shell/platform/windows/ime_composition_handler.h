// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_IME_COMPOSITION_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_IME_COMPOSITION_HANDLER_H_

#include <Windows.h>

#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"

namespace flutter {

class TextInputManager;

// Handles Win32 IME composition messages and coordinates composing lifecycle
// events with a |Delegate|.
class ImeCompositionHandler {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Called when IME composing begins.
    virtual void OnComposeBegin() = 0;

    // Called when IME composing text is committed.
    virtual void OnComposeCommit() = 0;

    // Called when IME composing ends.
    virtual void OnComposeEnd() = 0;

    // Called when IME composing text or cursor position changes.
    virtual void OnComposeChange(const std::u16string& text,
                                 int cursor_pos) = 0;

    // Win32's PeekMessage scoped to the associated window.
    virtual BOOL Win32PeekMessage(LPMSG lpMsg,
                                  UINT wMsgFilterMin,
                                  UINT wMsgFilterMax,
                                  UINT wRemoveMsg) = 0;

    // Returns the TextInputManager for the window, or nullptr if unavailable.
    virtual TextInputManager* GetTextInputManager() = 0;
  };

  explicit ImeCompositionHandler(Delegate* delegate);
  ~ImeCompositionHandler() = default;

  // Called when a window is activated in order to configure IME support for
  // multi-step text input.
  void OnImeSetContext(UINT const message,
                       WPARAM const wparam,
                       LPARAM const lparam);

  // Called when multi-step text input begins when using an IME.
  void OnImeStartComposition(UINT const message,
                             WPARAM const wparam,
                             LPARAM const lparam);

  // Called when edits/commit of multi-step text input occurs when using an IME.
  void OnImeComposition(UINT const message,
                        WPARAM const wparam,
                        LPARAM const lparam);

  // Called when multi-step text input ends when using an IME.
  void OnImeEndComposition(UINT const message,
                           WPARAM const wparam,
                           LPARAM const lparam);

  // Aborts IME composing in the underlying TextInputManager.
  void AbortImeComposing();

  // Updates the caret rect in the underlying TextInputManager.
  void UpdateCursorRect(const Rect& rect);

  // Resets IME composing state when the active text input client is cleared
  // or changed.
  void ResetComposing();

 private:
  // Begins an IME composition.
  void BeginImeComposition();

  // Ends the current IME composition.
  void EndImeComposition();

  // Returns true if the next WM_IME_COMPOSITION message queued for this window
  // carries a result string (GCS_RESULTSTR).
  bool HasQueuedImeResult();

  Delegate* delegate_;

  // True while an IME composition is in progress.
  bool ime_composing_ = false;

  // True if the composition in progress was begun by a WM_IME_COMPOSITION
  // message that arrived without WM_IME_STARTCOMPOSITION.
  bool ime_composing_implicitly_ = false;

  // True if WM_IME_ENDCOMPOSITION arrived while the WM_IME_COMPOSITION message
  // carrying the result string was still queued. The composition ends once
  // that message has been processed.
  bool ime_end_composition_deferred_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(ImeCompositionHandler);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_IME_COMPOSITION_HANDLER_H_
