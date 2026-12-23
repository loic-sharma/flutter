// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_TEXT_INPUT_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_TEXT_INPUT_MANAGER_H_

#include <windows.h>

#include <optional>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/input/ime_controller.h"
#include "gmock/gmock.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

class MockImeDelegate : public ImeController::Delegate {
 public:
  MockImeDelegate() = default;
  ~MockImeDelegate() override = default;

  MOCK_METHOD(void, OnComposeBegin, (), (override));
  MOCK_METHOD(void, OnComposeCommit, (), (override));
  MOCK_METHOD(void, OnComposeEnd, (), (override));
  MOCK_METHOD(void, OnComposeChange, (const std::u16string&, int), (override));
  MOCK_METHOD(BOOL, Win32PeekMessage, (LPMSG, UINT, UINT, UINT), (override));
  MOCK_METHOD(LRESULT,
              Win32DefWindowProc,
              (HWND, UINT, WPARAM, LPARAM),
              (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockImeDelegate);
};

// Mock for ImeController allowing high-level string injection
// (GetComposingString/GetResultString) while exercising state machine logic.
class MockImeController : public ImeController {
 public:
  explicit MockImeController(Delegate* delegate = nullptr,
                             HWND window_handle = nullptr)
      : ImeController(delegate, window_handle) {}
  ~MockImeController() override = default;

  MOCK_METHOD(std::optional<std::u16string>,
              GetComposingString,
              (),
              (const, override));
  MOCK_METHOD(std::optional<std::u16string>,
              GetResultString,
              (),
              (const, override));
  MOCK_METHOD(long, GetComposingCursorPosition, (), (const, override));

  MOCK_METHOD(void, CreateSystemCaret, (HWND), (override));
  MOCK_METHOD(void, DestroySystemCaret, (), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockImeController);
};

// Mock for ImeController that preserves GetComposingString/GetResultString's
// ime_active_ guard while mocking only ReadImmString.
class MockImmImeController : public ImeController {
 public:
  explicit MockImmImeController(Delegate* delegate = nullptr,
                                HWND window_handle = nullptr)
      : ImeController(delegate, window_handle) {}
  ~MockImmImeController() override = default;

  MOCK_METHOD(std::optional<std::u16string>,
              ReadImmString,
              (int),
              (const, override));
  MOCK_METHOD(long, GetComposingCursorPosition, (), (const, override));

  MOCK_METHOD(void, CreateSystemCaret, (HWND), (override));
  MOCK_METHOD(void, DestroySystemCaret, (), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockImmImeController);
};

using MockTextInputManager = MockImeController;

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_TEXT_INPUT_MANAGER_H_
