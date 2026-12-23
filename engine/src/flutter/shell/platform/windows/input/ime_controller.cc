// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/ime_controller.h"

#include <imm.h>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

namespace {

// RAII wrapper for the Win32 Input Method Manager context.
class ImmContext {
 public:
  explicit ImmContext(HWND window_handle)
      : window_handle_(window_handle),
        context_(::ImmGetContext(window_handle)) {
    FML_DCHECK(window_handle_);
  }

  ~ImmContext() {
    if (context_ != nullptr) {
      ::ImmReleaseContext(window_handle_, context_);
    }
  }

  bool IsValid() const { return context_ != nullptr; }

  HIMC get() const {
    FML_DCHECK(context_);
    return context_;
  }

 private:
  HWND window_handle_;
  HIMC context_;

  FML_DISALLOW_COPY_AND_ASSIGN(ImmContext);
};

int GetCursorPositionForComposition(const ImeController& controller,
                                    LPARAM lparam,
                                    size_t text_length) {
  if (!(lparam & GCS_CURSORPOS)) {
    // Some IMEs update the composition string without reporting an explicit
    // cursor position. Keep the framework caret at the end of the text.
    return static_cast<int>(text_length);
  }

  const long position = controller.GetComposingCursorPosition();
  if (position < 0 || static_cast<size_t>(position) > text_length) {
    return static_cast<int>(text_length);
  }
  return static_cast<int>(position);
}

}  // namespace

ImeController::ImeController(Delegate* delegate, HWND window_handle)
    : delegate_(delegate), window_handle_(window_handle) {}

ImeController::~ImeController() = default;

void ImeController::RegisterMessageHandlers(WindowMessageRouter& router) {
  router.RegisterHandler(WM_NCCREATE, this);
  router.RegisterHandler(WM_NCDESTROY, this);
  router.RegisterHandler(WM_SETFOCUS, this);
  router.RegisterHandler(WM_KILLFOCUS, this);
  router.RegisterHandler(WM_INPUTLANGCHANGE, this);
  router.RegisterHandler(WM_IME_SETCONTEXT, this);
  router.RegisterHandler(WM_IME_STARTCOMPOSITION, this);
  router.RegisterHandler(WM_IME_COMPOSITION, this);
  router.RegisterHandler(WM_IME_ENDCOMPOSITION, this);
  router.RegisterHandler(WM_IME_REQUEST, this);
}

std::optional<LRESULT> ImeController::HandleWindowMessage(HWND hwnd,
                                                          UINT message,
                                                          WPARAM wparam,
                                                          LPARAM lparam) {
  switch (message) {
    case WM_NCCREATE:
      SetWindowHandle(hwnd);
      return std::nullopt;
    case WM_NCDESTROY:
      SetWindowHandle(nullptr);
      return std::nullopt;
    case WM_SETFOCUS:
      if (hwnd != nullptr) {
        CreateSystemCaret(hwnd);
      }
      return std::nullopt;
    case WM_KILLFOCUS:
      DestroySystemCaret();
      return std::nullopt;
    case WM_INPUTLANGCHANGE:
      return std::nullopt;
    case WM_IME_SETCONTEXT: {
      OnImeSetContext(message, wparam, lparam);
      // Strip ISC_SHOWUICOMPOSITIONWINDOW so the default system composition
      // window stays hidden (Flutter renders composing text itself).
      const LPARAM result_lparam = lparam & ~ISC_SHOWUICOMPOSITIONWINDOW;
      if (delegate_) {
        return delegate_->Win32DefWindowProc(hwnd, message, wparam,
                                             result_lparam);
      }
      return ::DefWindowProcW(hwnd, message, wparam, result_lparam);
    }
    case WM_IME_STARTCOMPOSITION:
      OnImeStartComposition(message, wparam, lparam);
      // Suppress DefWindowProc so the system IME style configured in
      // WM_IME_SETCONTEXT is preserved.
      return TRUE;
    case WM_IME_COMPOSITION:
      OnImeComposition(message, wparam, lparam);
      if ((lparam & GCS_RESULTSTR) || (lparam & GCS_COMPSTR)) {
        // Suppress DefWindowProc so it does not also emit WM_CHAR for the
        // result string; otherwise allow DefWindowProc for non-composing
        // WM_CHAR fallback.
        return TRUE;
      }
      return std::nullopt;
    case WM_IME_ENDCOMPOSITION:
      OnImeEndComposition(message, wparam, lparam);
      return TRUE;
    case WM_IME_REQUEST:
      OnImeRequest(message, wparam, lparam);
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

void ImeController::SetWindowHandle(HWND window_handle) {
  window_handle_ = window_handle;
}

void ImeController::CreateImeWindow() {
  if (window_handle_ == nullptr) {
    return;
  }

  // Some IMEs ignore ::ImmSetCandidateWindow() and use ::GetCaretPos()
  // instead, so maintain a temporary 1x1 system caret.
  if (!ime_active_) {
    CreateSystemCaret(window_handle_);
  }
  ime_active_ = true;

  UpdateImeWindow();
}

void ImeController::DestroyImeWindow() {
  if (window_handle_ == nullptr) {
    return;
  }

  if (ime_active_) {
    DestroySystemCaret();
  }
  ime_active_ = false;
}

void ImeController::UpdateImeWindow() {
  if (window_handle_ == nullptr) {
    return;
  }

  ImmContext imm_context(window_handle_);
  if (imm_context.IsValid()) {
    MoveImeWindow(imm_context.get());
  }
}

void ImeController::UpdateCaretRect(const Rect& rect) {
  caret_rect_ = rect;

  if (window_handle_ == nullptr) {
    return;
  }

  ImmContext imm_context(window_handle_);
  if (imm_context.IsValid()) {
    MoveImeWindow(imm_context.get());
  }
}

void ImeController::OnCursorRectUpdated(const Rect& rect, float dpi_scale) {
  const Point origin(rect.left() * dpi_scale, rect.top() * dpi_scale);
  const Size size(rect.width() * dpi_scale, rect.height() * dpi_scale);
  UpdateCaretRect(Rect(origin, size));
}

void ImeController::ResetComposing() {
  AbortComposing();
  if (ime_end_composition_deferred_) {
    EndImeComposition();
  }
  ime_composing_ = false;
  ime_composing_implicitly_ = false;
}

long ImeController::GetComposingCursorPosition() const {
  if (window_handle_ == nullptr) {
    return -1;
  }

  ImmContext imm_context(window_handle_);
  if (imm_context.IsValid()) {
    return ::ImmGetCompositionString(imm_context.get(), GCS_CURSORPOS, nullptr,
                                     0);
  }
  return -1;
}

std::optional<std::u16string> ImeController::GetComposingString() const {
  return GetString(GCS_COMPSTR);
}

std::optional<std::u16string> ImeController::GetResultString() const {
  return GetString(GCS_RESULTSTR);
}

void ImeController::AbortComposing() {
  if (window_handle_ == nullptr || !ime_active_) {
    return;
  }

  ImmContext imm_context(window_handle_);
  if (imm_context.IsValid()) {
    ::ImmNotifyIME(imm_context.get(), NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    ::ImmNotifyIME(imm_context.get(), NI_CLOSECANDIDATE, 0, 0);

    wchar_t composition_str[] = L"";
    wchar_t reading_str[] = L"";
    ::ImmSetCompositionStringW(imm_context.get(), SCS_SETSTR, composition_str,
                               sizeof(wchar_t), reading_str, sizeof(wchar_t));
  }
}

std::optional<std::u16string> ImeController::GetString(int type) const {
  if (window_handle_ == nullptr || !ime_active_) {
    return std::nullopt;
  }
  return ReadImmString(type);
}

std::optional<std::u16string> ImeController::ReadImmString(int type) const {
  if (window_handle_ == nullptr) {
    return std::nullopt;
  }
  ImmContext imm_context(window_handle_);
  if (imm_context.IsValid()) {
    const LONG compose_bytes =
        ::ImmGetCompositionString(imm_context.get(), type, nullptr, 0);
    if (compose_bytes < 0) {
      return std::nullopt;
    }
    const size_t compose_length =
        static_cast<size_t>(compose_bytes) / sizeof(wchar_t);

    std::u16string text(compose_length, '\0');
    if (compose_bytes > 0) {
      ::ImmGetCompositionString(imm_context.get(), type, &text[0],
                                compose_bytes);
    }
    return text;
  }
  return std::nullopt;
}

void ImeController::CreateSystemCaret(HWND hwnd) {
  ::CreateCaret(hwnd, nullptr, 1, 1);
}

void ImeController::DestroySystemCaret() {
  ::DestroyCaret();
}

void ImeController::MoveImeWindow(HIMC imm_context) {
  if (::GetFocus() != window_handle_ || !ime_active_) {
    return;
  }
  const LONG left = static_cast<LONG>(caret_rect_.left());
  const LONG top = static_cast<LONG>(caret_rect_.top());
  const LONG right = static_cast<LONG>(caret_rect_.right());
  const LONG bottom = static_cast<LONG>(caret_rect_.bottom());
  ::SetCaretPos(left, bottom);

  COMPOSITIONFORM composition_form = {CFS_POINT, {left, top}};
  ::ImmSetCompositionWindow(imm_context, &composition_form);

  CANDIDATEFORM candidate_form = {
      0, CFS_EXCLUDE, {left, bottom}, {left, top, right, bottom}};
  ::ImmSetCandidateWindow(imm_context, &candidate_form);
}

void ImeController::OnImeSetContext(UINT /*message*/,
                                    WPARAM wparam,
                                    LPARAM /*lparam*/) {
  if (wparam != 0) {
    CreateImeWindow();
  }
}

void ImeController::OnImeStartComposition(UINT /*message*/,
                                          WPARAM /*wparam*/,
                                          LPARAM /*lparam*/) {
  if (ime_end_composition_deferred_) {
    // End the previous deferred composition before starting a new one.
    EndImeComposition();
  }
  if (ime_composing_implicitly_) {
    // A WM_IME_COMPOSITION message already began this composition.
    ime_composing_implicitly_ = false;
    return;
  }
  BeginImeComposition();
}

void ImeController::OnImeComposition(UINT /*message*/,
                                     WPARAM /*wparam*/,
                                     LPARAM lparam) {
  UpdateImeWindow();

  if (ime_composing_ && lparam == 0) {
    if (delegate_) {
      delegate_->OnComposeChange(u"", 0);
      delegate_->OnComposeCommit();
    }
  }

  // Process GCS_RESULTSTR before GCS_COMPSTR because Google Japanese Input and
  // ATOK send both in one message to commit old text and start new composing.
  if (lparam & GCS_RESULTSTR) {
    std::optional<std::u16string> text = GetResultString();
    if (text) {
      if (!ime_composing_) {
        BeginImeComposition();
        ime_composing_implicitly_ = true;
      }
      const int pos =
          GetCursorPositionForComposition(*this, lparam, text->length());
      if (delegate_) {
        delegate_->OnComposeChange(*text, pos);
        delegate_->OnComposeCommit();
      }
    }
  }

  std::optional<std::u16string> composing_text;
  if (lparam & GCS_COMPSTR) {
    composing_text = GetComposingString();
    if (composing_text) {
      if (!ime_composing_) {
        BeginImeComposition();
        ime_composing_implicitly_ = true;
      }
      const int pos = GetCursorPositionForComposition(*this, lparam,
                                                      composing_text->length());
      if (delegate_) {
        delegate_->OnComposeChange(*composing_text, pos);
      }
    }
  }

  if (ime_end_composition_deferred_) {
    EndImeComposition();
  } else if (ime_composing_implicitly_) {
    if (!(lparam & GCS_COMPSTR)) {
      composing_text = GetComposingString();
    }
    if (!composing_text || composing_text->empty()) {
      // WM_IME_ENDCOMPOSITION may never arrive for an implicit composition;
      // end it once no composing text remains while keeping ime_active_ so
      // subsequent strings can still be read.
      ime_composing_ = false;
      ime_composing_implicitly_ = false;
      if (delegate_) {
        delegate_->OnComposeEnd();
      }
    }
  }
}

void ImeController::OnImeEndComposition(UINT /*message*/,
                                        WPARAM /*wparam*/,
                                        LPARAM /*lparam*/) {
  if (HasQueuedImeResult()) {
    // Legacy Microsoft Korean IME sends WM_IME_ENDCOMPOSITION before the
    // queued WM_IME_COMPOSITION(GCS_RESULTSTR). Defer ending until that
    // result message is processed
    // (https://github.com/flutter/flutter/issues/140537).
    if (!ime_composing_) {
      BeginImeComposition();
    }
    ime_end_composition_deferred_ = true;
    return;
  }
  EndImeComposition();
}

void ImeController::OnImeRequest(UINT /*message*/,
                                 WPARAM /*wparam*/,
                                 LPARAM /*lparam*/) {}

void ImeController::BeginImeComposition() {
  if (ime_composing_) {
    return;
  }
  ime_composing_ = true;
  CreateImeWindow();
  if (delegate_) {
    delegate_->OnComposeBegin();
  }
}

void ImeController::EndImeComposition() {
  ime_end_composition_deferred_ = false;
  ime_composing_ = false;
  ime_composing_implicitly_ = false;
  DestroyImeWindow();
  if (delegate_) {
    delegate_->OnComposeEnd();
  }
}

bool ImeController::HasQueuedImeResult() {
  if (!delegate_) {
    return false;
  }
  MSG next_message = {};
  if (!delegate_->Win32PeekMessage(&next_message, WM_IME_COMPOSITION,
                                   WM_IME_COMPOSITION, PM_NOREMOVE)) {
    return false;
  }
  return (next_message.lParam & GCS_RESULTSTR) != 0;
}

}  // namespace windows_embedder
}  // namespace flutter
