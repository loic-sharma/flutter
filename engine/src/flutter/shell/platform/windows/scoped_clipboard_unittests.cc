// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/scoped_clipboard.h"

#include <cstring>
#include <string>
#include <variant>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

TEST(ScopedClipboardTest, ScopedGlobalMemoryLockAndRelease) {
  const std::wstring text = L"flutter";
  const size_t bytes = sizeof(wchar_t) * (text.size() + 1);
  ScopedGlobalMemory memory(GMEM_MOVEABLE, bytes);
  ASSERT_NE(memory.get(), nullptr);

  {
    ScopedGlobalLock lock(memory.get());
    ASSERT_NE(lock.get(), nullptr);
    memcpy(lock.get(), text.c_str(), bytes);
  }

  {
    ScopedGlobalLock lock(memory.get());
    ASSERT_NE(lock.get(), nullptr);
    EXPECT_EQ(std::wstring(static_cast<const wchar_t*>(lock.get())), text);
  }

  HGLOBAL raw = memory.release();
  EXPECT_NE(raw, nullptr);
  EXPECT_EQ(memory.get(), nullptr);
  EXPECT_EQ(::GlobalFree(raw), nullptr);
}

TEST(ScopedClipboardTest, ScopedGlobalLockHandlesNull) {
  ScopedGlobalLock lock(nullptr);
  EXPECT_EQ(lock.get(), nullptr);
}

TEST(ScopedClipboardTest, DestructorWithoutOpenDoesNotCrash) {
  ScopedClipboard clipboard;
}

TEST(ScopedClipboardTest, SetAndGetStringRoundTrip) {
  HWND hwnd = ::CreateWindowEx(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                               nullptr, ::GetModuleHandle(nullptr), nullptr);
  ASSERT_NE(hwnd, nullptr);

  ScopedClipboard clipboard;
  int open_result = clipboard.Open(hwnd);
  if (open_result == ERROR_ACCESS_DENIED) {
    ::DestroyWindow(hwnd);
    GTEST_SKIP() << "Clipboard is currently locked by another process.";
  }
  ASSERT_EQ(open_result, 0);

  const std::wstring expected = L"Hello Flutter Clipboard";
  EXPECT_EQ(clipboard.SetString(expected), 0);
  EXPECT_TRUE(clipboard.HasString());

  std::variant<std::wstring, int> result = clipboard.GetString();
  ASSERT_TRUE(std::holds_alternative<std::wstring>(result));
  EXPECT_EQ(std::get<std::wstring>(result), expected);

  ::DestroyWindow(hwnd);
}

}  // namespace testing
}  // namespace flutter
