// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/ime_composition_handler.h"

#include <optional>

#include "flutter/shell/platform/windows/text_input_manager.h"

namespace flutter {

namespace {

int GetCursorPositionForComposition(const TextInputManager& manager,
                                    LPARAM lparam,
                                    size_t text_length) {
  if (!(lparam & GCS_CURSORPOS)) {
    // Some IMEs update the composition string without reporting an explicit
    // cursor position. In that case, keep the framework caret at the end of
    // the latest composition text.
    return static_cast<int>(text_length);
  }

  int position = static_cast<int>(manager.GetComposingCursorPosition());
  if (position < 0 || static_cast<size_t>(position) > text_length) {
    return static_cast<int>(text_length);
  }
  return position;
}

}  // namespace

ImeCompositionHandler::ImeCompositionHandler(Delegate* delegate)
    : delegate_(delegate) {}

void ImeCompositionHandler::OnImeSetContext(UINT const message,
                                            WPARAM const wparam,
                                            LPARAM const lparam) {
  if (!delegate_) {
    return;
  }
  if (wparam != 0) {
    if (TextInputManager* manager = delegate_->GetTextInputManager()) {
      manager->CreateImeWindow();
    }
  }
}

void ImeCompositionHandler::OnImeStartComposition(UINT const message,
                                                  WPARAM const wparam,
                                                  LPARAM const lparam) {
  if (!delegate_) {
    return;
  }
  if (ime_end_composition_deferred_) {
    // The result that the previous composition's end is waiting for has not
    // arrived yet. End that composition before starting a new one.
    EndImeComposition();
  }
  if (ime_composing_implicitly_) {
    // A WM_IME_COMPOSITION message has already begun this composition.
    ime_composing_implicitly_ = false;
    return;
  }
  BeginImeComposition();
}

void ImeCompositionHandler::OnImeComposition(UINT const message,
                                             WPARAM const wparam,
                                             LPARAM const lparam) {
  if (!delegate_) {
    return;
  }
  TextInputManager* text_input_manager = delegate_->GetTextInputManager();
  if (text_input_manager != nullptr) {
    // Update the IME window position.
    text_input_manager->UpdateImeWindow();
  }

  if (ime_composing_ && lparam == 0) {
    delegate_->OnComposeChange(u"", 0);
    delegate_->OnComposeCommit();
  }

  // The strings below are readable only while the IME window is active, so a
  // string that arrives after the composition has ended is ignored. The legacy
  // Microsoft Korean IME may send the composing text that way when the window
  // loses focus.

  // Process GCS_RESULTSTR at first, because Google Japanese Input and ATOK
  // send both GCS_RESULTSTR and GCS_COMPSTR to commit composed text and send
  // new composing text.
  if (text_input_manager != nullptr && (lparam & GCS_RESULTSTR)) {
    // Read the committed composing string.
    std::optional<std::u16string> text = text_input_manager->GetResultString();
    if (text) {
      if (!ime_composing_) {
        // No WM_IME_STARTCOMPOSITION preceded this message.
        BeginImeComposition();
        ime_composing_implicitly_ = true;
      }
      // Commit but don't end composing.
      int pos = GetCursorPositionForComposition(*text_input_manager, lparam,
                                                text->length());
      delegate_->OnComposeChange(*text, pos);
      delegate_->OnComposeCommit();
    }
  }
  std::optional<std::u16string> composing_text;
  if (text_input_manager != nullptr && (lparam & GCS_COMPSTR)) {
    // Read the in-progress composing string.
    composing_text = text_input_manager->GetComposingString();
    if (composing_text) {
      if (!ime_composing_) {
        BeginImeComposition();
        ime_composing_implicitly_ = true;
      }
      int pos = GetCursorPositionForComposition(*text_input_manager, lparam,
                                                composing_text->length());
      delegate_->OnComposeChange(*composing_text, pos);
    }
  }

  if (ime_end_composition_deferred_) {
    // This is the result that WM_IME_ENDCOMPOSITION was waiting for.
    EndImeComposition();
  } else if (ime_composing_implicitly_) {
    if (text_input_manager != nullptr && !(lparam & GCS_COMPSTR)) {
      // A message without GCS_COMPSTR, such as one that only moves the cursor,
      // says nothing about the composing text, so read it.
      composing_text = text_input_manager->GetComposingString();
    }
    if (!composing_text || composing_text->empty()) {
      // WM_IME_ENDCOMPOSITION may never arrive for a composition that was begun
      // implicitly, so end it once no composing text is left. The IME window
      // stays active so that later strings can still be read.
      ime_composing_ = false;
      ime_composing_implicitly_ = false;
      delegate_->OnComposeEnd();
    }
  }
}

void ImeCompositionHandler::OnImeEndComposition(UINT const message,
                                                WPARAM const wparam,
                                                LPARAM const lparam) {
  if (!delegate_) {
    return;
  }
  if (HasQueuedImeResult()) {
    // The legacy Microsoft Korean IME sends WM_IME_ENDCOMPOSITION before the
    // result string when a non-Hangul key such as space, a digit or
    // punctuation ends the composition. In the 3-beolsik layouts the result
    // also carries that key's character, which arrives in no other message.
    // Ending the composition now would deactivate the IME window, leaving the
    // result unreadable, so wait for the result.
    // See https://github.com/flutter/flutter/issues/140537.
    if (!ime_composing_) {
      // The 3-beolsik layouts send the same messages, without
      // WM_IME_STARTCOMPOSITION, when nothing is being composed.
      BeginImeComposition();
    }
    ime_end_composition_deferred_ = true;
    return;
  }
  EndImeComposition();
}

void ImeCompositionHandler::AbortImeComposing() {
  if (!delegate_) {
    return;
  }
  if (TextInputManager* manager = delegate_->GetTextInputManager()) {
    manager->AbortComposing();
  }
}

void ImeCompositionHandler::UpdateCursorRect(const Rect& rect) {
  if (!delegate_) {
    return;
  }
  if (TextInputManager* manager = delegate_->GetTextInputManager()) {
    manager->UpdateCaretRect(rect);
  }
}

void ImeCompositionHandler::ResetComposing() {
  AbortImeComposing();
  if (ime_end_composition_deferred_) {
    EndImeComposition();
  }
  // The text input client is no longer composing, whether or not the IME goes
  // on to end the composition.
  ime_composing_ = false;
  ime_composing_implicitly_ = false;
}

void ImeCompositionHandler::BeginImeComposition() {
  if (!delegate_ || ime_composing_) {
    // Beginning the composition again would leave the composing text applied
    // so far behind as plain text.
    return;
  }
  ime_composing_ = true;
  if (TextInputManager* manager = delegate_->GetTextInputManager()) {
    manager->CreateImeWindow();
  }
  delegate_->OnComposeBegin();
}

void ImeCompositionHandler::EndImeComposition() {
  ime_end_composition_deferred_ = false;
  ime_composing_ = false;
  ime_composing_implicitly_ = false;
  if (!delegate_) {
    return;
  }
  if (TextInputManager* manager = delegate_->GetTextInputManager()) {
    manager->DestroyImeWindow();
  }
  delegate_->OnComposeEnd();
}

bool ImeCompositionHandler::HasQueuedImeResult() {
  if (!delegate_) {
    return false;
  }
  MSG next_message;
  if (!delegate_->Win32PeekMessage(&next_message, WM_IME_COMPOSITION,
                                   WM_IME_COMPOSITION, PM_NOREMOVE)) {
    return false;
  }
  return (next_message.lParam & GCS_RESULTSTR) != 0;
}

}  // namespace flutter
