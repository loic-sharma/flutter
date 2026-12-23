// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_WINDOW_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_WINDOW_H_

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/win32_window.h"
#include "gmock/gmock.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

class MockWindowMessageHandler : public WindowMessageHandler {
 public:
  MockWindowMessageHandler() = default;
  ~MockWindowMessageHandler() override = default;

  MOCK_METHOD(std::optional<LRESULT>,
              HandleWindowMessage,
              (HWND, UINT, WPARAM, LPARAM),
              (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockWindowMessageHandler);
};

// Mock for Win32Window providing message injection and Win32 call seams.
class MockWindow : public Win32Window {
 public:
  explicit MockWindow(std::shared_ptr<WindowsProcTable> proc_table = nullptr)
      : Win32Window(std::move(proc_table)) {}
  ~MockWindow() override = default;

  LRESULT InjectWindowMessage(UINT message, WPARAM wparam, LPARAM lparam) {
    return HandleMessage(message, wparam, lparam);
  }

  MOCK_METHOD(bool, ClearSoftwareBitmap, (), (override));
  MOCK_METHOD(bool,
              PresentSoftwareBitmap,
              (const void*, size_t, size_t),
              (override));

  MOCK_METHOD(LRESULT,
              Win32DefWindowProc,
              (HWND, UINT, WPARAM, LPARAM),
              (override));
  MOCK_METHOD(BOOL, Win32PeekMessage, (LPMSG, UINT, UINT, UINT), (override));
  MOCK_METHOD(uint32_t, Win32MapVkToChar, (uint32_t), (override));
  MOCK_METHOD(UINT, Win32DispatchMessage, (UINT, WPARAM, LPARAM), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockWindow);
};

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_WINDOW_H_
