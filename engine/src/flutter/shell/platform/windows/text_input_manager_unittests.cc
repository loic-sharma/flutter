// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/text_input_manager.h"

#include <Windows.h>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

class TestableTextInputManager : public TextInputManager {
 public:
  using TextInputManager::ReadImmString;
};

HWND CreateHiddenMessageWindow() {
  return ::CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                           nullptr, ::GetModuleHandle(nullptr), nullptr);
}

}  // namespace

TEST(TextInputManagerTest, NullWindowHandleBehavior) {
  TestableTextInputManager manager;

  EXPECT_EQ(manager.GetComposingCursorPosition(), -1);
  EXPECT_FALSE(manager.GetComposingString().has_value());
  EXPECT_FALSE(manager.GetResultString().has_value());
  EXPECT_FALSE(manager.ReadImmString(GCS_COMPSTR).has_value());
  EXPECT_FALSE(manager.ReadImmString(GCS_RESULTSTR).has_value());

  // These should be safe no-ops when no window handle is set.
  manager.CreateImeWindow();
  manager.UpdateImeWindow();
  manager.UpdateCaretRect(Rect({0, 0}, {10, 20}));
  manager.AbortComposing();
  manager.DestroyImeWindow();
  EXPECT_EQ(manager.GetComposingCursorPosition(), -1);
}

TEST(TextInputManagerTest, InactiveImeReturnsNulloptStrings) {
  HWND hwnd = CreateHiddenMessageWindow();
  ASSERT_NE(hwnd, nullptr);

  TestableTextInputManager manager;
  manager.SetWindowHandle(hwnd);

  EXPECT_FALSE(manager.GetComposingString().has_value());
  EXPECT_FALSE(manager.GetResultString().has_value());

  // Calling ReadImmString directly when no composition is active must handle
  // IMM_ERROR_NODATA (-1) / 0 without unsigned promotion or OOM.
  std::optional<std::u16string> comp = manager.ReadImmString(GCS_COMPSTR);
  if (comp.has_value()) {
    EXPECT_TRUE(comp->empty());
  }
  std::optional<std::u16string> result = manager.ReadImmString(GCS_RESULTSTR);
  if (result.has_value()) {
    EXPECT_TRUE(result->empty());
  }

  ::DestroyWindow(hwnd);
}

TEST(TextInputManagerTest, ActiveImeLifecycleWithMessageWindow) {
  HWND hwnd = CreateHiddenMessageWindow();
  ASSERT_NE(hwnd, nullptr);

  TestableTextInputManager manager;
  manager.SetWindowHandle(hwnd);

  manager.CreateImeWindow();
  manager.UpdateCaretRect(Rect({5, 10}, {2, 16}));
  manager.UpdateImeWindow();

  // Cursor position should be either -1 (IMM_ERROR_NODATA) or >= 0.
  long cursor_pos = manager.GetComposingCursorPosition();
  EXPECT_GE(cursor_pos, -1);

  std::optional<std::u16string> comp = manager.GetComposingString();
  if (comp.has_value()) {
    EXPECT_TRUE(comp->empty());
  }

  manager.AbortComposing();
  manager.DestroyImeWindow();

  // After DestroyImeWindow, IME is inactive so GetComposingString returns
  // std::nullopt.
  EXPECT_FALSE(manager.GetComposingString().has_value());
  EXPECT_FALSE(manager.GetResultString().has_value());

  manager.SetWindowHandle(nullptr);
  EXPECT_EQ(manager.GetComposingCursorPosition(), -1);

  ::DestroyWindow(hwnd);
}

}  // namespace testing
}  // namespace flutter
