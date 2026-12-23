// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/win32_window.h"

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

TEST(Win32WindowTest, CreateAndDestroyChild) {
  Win32Window window;
  ASSERT_TRUE(window.InitializeChild("FLUTTERVIEW", 320, 240));
  HWND hwnd = window.GetWindowHandle();
  ASSERT_NE(hwnd, nullptr);
  EXPECT_TRUE(::IsWindow(hwnd));
  EXPECT_EQ(Win32Window::FromHandle(hwnd), &window);
  EXPECT_EQ(window.width(), 320u);
  EXPECT_EQ(window.height(), 240u);

  window.Destroy();
  EXPECT_EQ(window.GetWindowHandle(), nullptr);
  EXPECT_FALSE(::IsWindow(hwnd));
}

TEST(Win32WindowTest, MultiWindowClassRegistrationDoesNotLeakLastError) {
  Win32Window window1;
  Win32Window window2;

  ASSERT_TRUE(window1.InitializeChild("FLUTTERVIEW", 100, 100));
  ASSERT_TRUE(window2.InitializeChild("FLUTTERVIEW", 200, 200));

  ::SetLastError(ERROR_SUCCESS);
  window1.Destroy();
  EXPECT_EQ(::GetLastError(), static_cast<DWORD>(ERROR_SUCCESS));
  EXPECT_TRUE(::IsWindow(window2.GetWindowHandle()));

  window2.Destroy();
  EXPECT_EQ(::GetLastError(), static_cast<DWORD>(ERROR_SUCCESS));
}

TEST(Win32WindowTest, NcCreateEnablesNonClientDpiScaling) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, EnableNonClientDpiScaling(_)).Times(1);

  Win32Window window(proc_table);
  ASSERT_TRUE(window.InitializeChild("FLUTTERVIEW_DPI_TEST", 120, 80));
  window.Destroy();
}

TEST(Win32WindowTest, MessageRouterRoutesExactRangeFallbackAndUnregisters) {
  NiceMock<MockWindow> window;
  ON_CALL(window, Win32DefWindowProc(_, _, _, _)).WillByDefault(Return(999));

  MockWindowMessageHandler exact_handler;
  MockWindowMessageHandler range_handler;
  MockWindowMessageHandler fallback_handler;

  window.message_router().RegisterHandler(WM_USER + 1, &exact_handler);
  window.message_router().RegisterRangeHandler(WM_USER, WM_USER + 10,
                                               &range_handler);
  window.message_router().RegisterFallbackHandler(&fallback_handler);

  // Exact handler wins when it returns a value.
  EXPECT_CALL(exact_handler, HandleWindowMessage(_, WM_USER + 1, 10, 20))
      .WillOnce(Return(42));
  EXPECT_CALL(range_handler, HandleWindowMessage(_, _, _, _)).Times(0);
  EXPECT_EQ(window.InjectWindowMessage(WM_USER + 1, 10, 20), 42);

  // Range handler runs when exact handler returns nullopt.
  EXPECT_CALL(exact_handler, HandleWindowMessage(_, WM_USER + 1, 1, 2))
      .WillOnce(Return(std::nullopt));
  EXPECT_CALL(range_handler, HandleWindowMessage(_, WM_USER + 1, 1, 2))
      .WillOnce(Return(77));
  EXPECT_EQ(window.InjectWindowMessage(WM_USER + 1, 1, 2), 77);

  // Fallback handler runs for messages outside exact/range handlers.
  EXPECT_CALL(fallback_handler, HandleWindowMessage(_, WM_APP + 1, 3, 4))
      .WillOnce(Return(88));
  EXPECT_EQ(window.InjectWindowMessage(WM_APP + 1, 3, 4), 88);

  // Unregistering stops delivery.
  window.message_router().UnregisterHandler(&exact_handler);
  window.message_router().UnregisterHandler(&range_handler);
  window.message_router().UnregisterHandler(&fallback_handler);

  EXPECT_CALL(exact_handler, HandleWindowMessage(_, _, _, _)).Times(0);
  EXPECT_CALL(range_handler, HandleWindowMessage(_, _, _, _)).Times(0);
  EXPECT_CALL(fallback_handler, HandleWindowMessage(_, _, _, _)).Times(0);
  EXPECT_EQ(window.InjectWindowMessage(WM_USER + 1, 0, 0), 999);
}

TEST(Win32WindowTest, DpiChangedAndSizeUpdateState) {
  NiceMock<MockWindow> window;
  ON_CALL(window, Win32DefWindowProc(_, _, _, _)).WillByDefault(Return(0));

  window.InjectWindowMessage(WM_DPICHANGED, MAKEWPARAM(144, 144), 0);
  EXPECT_EQ(window.GetDpi(), 144u);
  EXPECT_FLOAT_EQ(window.GetDpiScale(), 1.5f);

  window.InjectWindowMessage(WM_SIZE, SIZE_RESTORED, MAKELPARAM(640, 480));
  EXPECT_EQ(window.width(), 640u);
  EXPECT_EQ(window.height(), 480u);
  RECT client = window.GetClientArea();
  EXPECT_EQ(client.right, 640);
  EXPECT_EQ(client.bottom, 480);
}

TEST(Win32WindowTest, PresentSoftwareBitmapDoesNotLeakGdiHandles) {
  Win32Window window;
  ASSERT_TRUE(window.InitializeChild("FLUTTERVIEW_SW", 100, 100));

  const int before_handles =
      ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);

  constexpr size_t kRowBytes = 100 * 4;
  constexpr size_t kHeight = 100;
  std::array<char, kRowBytes * kHeight> buffer{};
  EXPECT_TRUE(window.PresentSoftwareBitmap(buffer.data(), kRowBytes, kHeight));
  EXPECT_TRUE(window.ClearSoftwareBitmap());

  const int after_handles =
      ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
  EXPECT_EQ(before_handles, after_handles);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
