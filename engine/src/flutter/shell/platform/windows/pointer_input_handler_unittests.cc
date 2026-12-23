// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/pointer_input_handler.h"

#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/keyboard_utils.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

using ::testing::_;
using ::testing::Return;

namespace {

constexpr int32_t kDefaultPointerDeviceId = 0;

class MockPointerInputDelegate : public PointerInputHandler::Delegate {
 public:
  MockPointerInputDelegate() = default;
  ~MockPointerInputDelegate() override = default;

  MOCK_METHOD(HWND, GetWindowHandle, (), (override));
  MOCK_METHOD(float, GetScrollOffsetMultiplier, (), (override));
  MOCK_METHOD(void,
              OnPointerMove,
              (double,
               double,
               FlutterPointerDeviceKind,
               int32_t,
               uint64_t,
               uint32_t,
               uint32_t,
               int),
              (override));
  MOCK_METHOD(void,
              OnPointerDown,
              (double,
               double,
               FlutterPointerDeviceKind,
               int32_t,
               uint64_t,
               uint32_t,
               uint32_t),
              (override));
  MOCK_METHOD(void,
              OnPointerUp,
              (double, double, FlutterPointerDeviceKind, int32_t, uint64_t),
              (override));
  MOCK_METHOD(void,
              OnPointerLeave,
              (double, double, FlutterPointerDeviceKind, int32_t),
              (override));
  MOCK_METHOD(void,
              OnScroll,
              (double, double, FlutterPointerDeviceKind, int32_t),
              (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockPointerInputDelegate);
};

}  // namespace

TEST(PointerInputHandlerTest, UnhandledMessageReturnsFalse) {
  MockPointerInputDelegate delegate;
  PointerInputHandler handler(&delegate);
  EXPECT_FALSE(handler.HandleMessage(WM_PAINT, 0, 0));
  EXPECT_FALSE(handler.HandleMessage(WM_KEYDOWN, 0, 0));
}

TEST(PointerInputHandlerTest, MouseMoveAndLeaveWithModifiers) {
  MockPointerInputDelegate delegate;
  ON_CALL(delegate, GetWindowHandle()).WillByDefault(Return(nullptr));

  EXPECT_CALL(
      delegate,
      OnPointerMove(12.0, 34.0, kFlutterPointerDeviceKindMouse,
                    kDefaultPointerDeviceId, 0, 0, 0, kControl | kShift))
      .Times(1);
  EXPECT_CALL(delegate,
              OnPointerLeave(12.0, 34.0, kFlutterPointerDeviceKindMouse,
                             kDefaultPointerDeviceId))
      .Times(1);

  PointerInputHandler handler(&delegate);
  EXPECT_TRUE(handler.HandleMessage(WM_MOUSEMOVE, MK_CONTROL | MK_SHIFT,
                                    MAKELPARAM(12, 34)));
  EXPECT_TRUE(handler.HandleMessage(WM_MOUSELEAVE, 0, 0));
}

TEST(PointerInputHandlerTest, MouseMoveWithButtonIgnoredWithoutCapture) {
  MockPointerInputDelegate delegate;
  HWND test_hwnd =
      ::CreateWindowEx(0, L"STATIC", L"", WS_POPUP, 0, 0, 100, 100, nullptr,
                       nullptr, ::GetModuleHandle(nullptr), nullptr);
  ASSERT_NE(test_hwnd, nullptr);
  ON_CALL(delegate, GetWindowHandle()).WillByDefault(Return(test_hwnd));
  ::ReleaseCapture();

  EXPECT_CALL(delegate, OnPointerMove(_, _, _, _, _, _, _, _)).Times(0);

  PointerInputHandler handler(&delegate);
  EXPECT_TRUE(
      handler.HandleMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(10, 20)));

  ::DestroyWindow(test_hwnd);
}

TEST(PointerInputHandlerTest, MouseButtonsAndCaptureLifecycle) {
  MockPointerInputDelegate delegate;
  HWND test_hwnd =
      ::CreateWindowEx(0, L"STATIC", L"", WS_POPUP, 0, 0, 100, 100, nullptr,
                       nullptr, ::GetModuleHandle(nullptr), nullptr);
  ASSERT_NE(test_hwnd, nullptr);
  ON_CALL(delegate, GetWindowHandle()).WillByDefault(Return(test_hwnd));
  ::ReleaseCapture();

  PointerInputHandler handler(&delegate);

  EXPECT_CALL(delegate,
              OnPointerDown(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                            kDefaultPointerDeviceId,
                            kFlutterPointerButtonMouseMiddle, 0, 0))
      .Times(1);
  EXPECT_TRUE(
      handler.HandleMessage(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(15, 25)));
  EXPECT_EQ(::GetCapture(), test_hwnd);

  EXPECT_CALL(delegate,
              OnPointerDown(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                            kDefaultPointerDeviceId,
                            kFlutterPointerButtonMouseForward, 0, 0))
      .Times(1);
  EXPECT_TRUE(handler.HandleMessage(
      WM_XBUTTONDOWN, MAKEWPARAM(MK_MBUTTON | MK_XBUTTON2, XBUTTON2),
      MAKELPARAM(15, 25)));
  EXPECT_EQ(::GetCapture(), test_hwnd);

  // Releasing middle button while XBUTTON2 stays down keeps capture.
  EXPECT_CALL(delegate, OnPointerUp(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                                    kDefaultPointerDeviceId,
                                    kFlutterPointerButtonMouseMiddle))
      .Times(1);
  EXPECT_TRUE(
      handler.HandleMessage(WM_MBUTTONUP, MK_XBUTTON2, MAKELPARAM(15, 25)));
  EXPECT_EQ(::GetCapture(), test_hwnd);

  // Releasing final button releases capture.
  EXPECT_CALL(delegate, OnPointerUp(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                                    kDefaultPointerDeviceId,
                                    kFlutterPointerButtonMouseForward))
      .Times(1);
  EXPECT_TRUE(handler.HandleMessage(WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON2),
                                    MAKELPARAM(15, 25)));
  EXPECT_EQ(::GetCapture(), nullptr);

  ::DestroyWindow(test_hwnd);
}

TEST(PointerInputHandlerTest, ScrollEventsAndMultiplier) {
  MockPointerInputDelegate delegate;
  PointerInputHandler handler(&delegate);
  EXPECT_GT(handler.scroll_offset_multiplier(), 0.0f);

  EXPECT_CALL(delegate, OnScroll(0.0, -1.0, kFlutterPointerDeviceKindMouse,
                                 kDefaultPointerDeviceId))
      .Times(1);
  EXPECT_CALL(delegate, OnScroll(0.5, 0.0, kFlutterPointerDeviceKindMouse,
                                 kDefaultPointerDeviceId))
      .Times(1);

  EXPECT_TRUE(
      handler.HandleMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0));
  EXPECT_TRUE(
      handler.HandleMessage(WM_MOUSEHWHEEL, MAKEWPARAM(0, WHEEL_DELTA / 2), 0));
}

TEST(PointerInputHandlerTest, PointerMessageTouchTrackpadAndStylusConversion) {
  MockPointerInputDelegate delegate;
  ON_CALL(delegate, GetWindowHandle()).WillByDefault(Return(nullptr));

  auto proc_table = std::make_shared<MockWindowsProcTable>();
  EXPECT_CALL(*proc_table, GetPointerInfo(10, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerId = pointer_id;
        info->pointerType = PT_TOUCH;
        info->pointerFlags = POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON;
        return TRUE;
      })
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerId = pointer_id;
        info->pointerType = PT_TOUCH;
        info->pointerFlags = POINTER_FLAG_UP;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerInfo(20, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerId = pointer_id;
        info->pointerType = PT_TOUCHPAD;
        info->pointerFlags = POINTER_FLAG_INCONTACT | POINTER_FLAG_SECONDBUTTON;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerInfo(30, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerId = pointer_id;
        info->pointerType = PT_PEN;
        info->pointerFlags = POINTER_FLAG_INCONTACT;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerPenInfo(30, _))
      .WillOnce([](UINT32, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 512;
        pen_info->rotation = 45;
        pen_info->penFlags = PEN_FLAG_INVERTED | PEN_FLAG_ERASER;
        return TRUE;
      });

  // Pointer 10 gets ID 0, leaves and releases ID 0; pointer 20 gets ID 0;
  // pointer 30 gets ID 1.
  EXPECT_CALL(delegate,
              OnPointerDown(5.0, 6.0, kFlutterPointerDeviceKindTouch, 0,
                            kFlutterPointerButtonMousePrimary, 0, 0))
      .Times(1);
  EXPECT_CALL(delegate,
              OnPointerLeave(5.0, 6.0, kFlutterPointerDeviceKindTouch, 0))
      .Times(1);
  EXPECT_CALL(delegate,
              OnPointerMove(7.0, 8.0, kFlutterPointerDeviceKindTrackpad, 0,
                            kFlutterPointerButtonMouseSecondary, 0, 0, 0))
      .Times(1);
  EXPECT_CALL(
      delegate,
      OnPointerDown(9.0, 10.0, kFlutterPointerDeviceKindInvertedStylus, 1,
                    kFlutterPointerButtonStylusContact |
                        kFlutterPointerButtonStylusSecondary,
                    45, 512))
      .Times(1);

  PointerInputHandler handler(&delegate, proc_table);
  EXPECT_TRUE(handler.HandleMessage(WM_POINTERDOWN, 10, MAKELPARAM(5, 6)));
  EXPECT_TRUE(handler.HandleMessage(WM_POINTERLEAVE, 10, MAKELPARAM(5, 6)));
  EXPECT_TRUE(handler.HandleMessage(WM_POINTERUPDATE, 20, MAKELPARAM(7, 8)));
  EXPECT_TRUE(handler.HandleMessage(WM_POINTERDOWN, 30, MAKELPARAM(9, 10)));
}

TEST(PointerInputHandlerTest, NullProcTableSafelyIgnoresPointerMessages) {
  MockPointerInputDelegate delegate;
  ON_CALL(delegate, GetWindowHandle()).WillByDefault(Return(nullptr));

  EXPECT_CALL(delegate, OnPointerDown(_, _, _, _, _, _, _)).Times(0);

  PointerInputHandler handler(&delegate, nullptr);
  EXPECT_TRUE(handler.HandleMessage(WM_POINTERDOWN, 1, MAKELPARAM(10, 10)));
}

}  // namespace testing
}  // namespace flutter
