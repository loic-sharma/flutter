// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/pointer_input_controller.h"

#include <cmath>
#include <memory>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

class MockPointerInputDelegate : public PointerInputDelegate {
 public:
  MockPointerInputDelegate() {
    ON_CALL(*this, GetViewId).WillByDefault(Return(0));
    ON_CALL(*this, GetWindowHandle)
        .WillByDefault(Return(reinterpret_cast<HWND>(0x1234)));
    ON_CALL(*this, GetMessageExtraInfo).WillByDefault(Return(0));
    ON_CALL(*this, GetCapture).WillByDefault(Return(nullptr));
    ON_CALL(*this, SetCapture).WillByDefault(Return(nullptr));
    ON_CALL(*this, ReleaseCapture).WillByDefault(Return(TRUE));
    ON_CALL(*this, TrackMouseEvent).WillByDefault(Return(TRUE));
    ON_CALL(*this, GetCursorPos).WillByDefault([](LPPOINT pt) {
      if (pt) {
        pt->x = 12;
        pt->y = 24;
      }
      return TRUE;
    });
    ON_CALL(*this, ScreenToClient).WillByDefault(Return(TRUE));
    ON_CALL(*this, GetWheelScrollLines).WillByDefault(Return(3));
  }
  ~MockPointerInputDelegate() override = default;

  MOCK_METHOD(FlutterViewId, GetViewId, (), (const, override));
  MOCK_METHOD(void,
              SendPointerEvent,
              (const FlutterPointerEvent& event),
              (override));
  MOCK_METHOD(void, SyncModifiersIfNeeded, (int modifiers_state), (override));
  MOCK_METHOD(HWND, GetWindowHandle, (), (const, override));
  MOCK_METHOD(LPARAM, GetMessageExtraInfo, (), (const, override));
  MOCK_METHOD(HWND, GetCapture, (), (const, override));
  MOCK_METHOD(HWND, SetCapture, (HWND hwnd), (override));
  MOCK_METHOD(BOOL, ReleaseCapture, (), (override));
  MOCK_METHOD(BOOL, TrackMouseEvent, (LPTRACKMOUSEEVENT tme), (override));
  MOCK_METHOD(BOOL, GetCursorPos, (LPPOINT point), (const, override));
  MOCK_METHOD(BOOL,
              ScreenToClient,
              (HWND hwnd, LPPOINT point),
              (const, override));
  MOCK_METHOD(UINT, GetWheelScrollLines, (), (const, override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockPointerInputDelegate);
};

}  // namespace

TEST(PointerInputControllerTest, StylusLifecycleRotationPressureAndHover) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockPointerInputDelegate> delegate;
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  EXPECT_CALL(*proc_table, GetPointerInfo(_, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT;
        return TRUE;
      })
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT | POINTER_FLAG_UPDATE;
        return TRUE;
      })
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_UP;
        return TRUE;
      })
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_UPDATE;
        return TRUE;
      })
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_UP;
        return TRUE;
      });

  EXPECT_CALL(*proc_table, GetPointerPenInfo(_, _))
      .WillRepeatedly([](UINT32 pointer_id, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 512;
        pen_info->rotation = 90;
        pen_info->penFlags = PEN_FLAG_BARREL;
        return TRUE;
      });

  MockWindow window(proc_table);
  PointerInputController controller(&delegate, proc_table);
  controller.RegisterMessageHandlers(window.message_router());

  const WPARAM wparam = 1;
  const LPARAM lparam = MAKELPARAM(40, 50);
  window.InjectWindowMessage(WM_POINTERDOWN, wparam, lparam);
  window.InjectWindowMessage(WM_POINTERUPDATE, wparam, lparam);
  window.InjectWindowMessage(WM_POINTERUP, wparam, lparam);
  window.InjectWindowMessage(WM_POINTERUPDATE, wparam, lparam);
  window.InjectWindowMessage(WM_POINTERLEAVE, wparam, lparam);

  // Expect kAdd + kDown, kMove, kUp, kHover (hover after up!), kRemove.
  ASSERT_EQ(events.size(), 6u);
  const int32_t expected_device =
      (static_cast<int32_t>(kFlutterPointerDeviceKindStylus) << 28) | 0;

  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[0].device_kind, kFlutterPointerDeviceKindStylus);
  EXPECT_EQ(events[0].device, expected_device);

  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kDown);
  EXPECT_EQ(events[1].buttons, kFlutterPointerButtonStylusContact |
                                   kFlutterPointerButtonStylusPrimary);
  EXPECT_DOUBLE_EQ(events[1].pressure, 512.0);
  EXPECT_DOUBLE_EQ(events[1].pressure_min, 0.0);
  EXPECT_DOUBLE_EQ(events[1].pressure_max, 1024.0);
  EXPECT_NEAR(events[1].rotation, M_PI / 2.0, 1e-6);

  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kMove);
  EXPECT_EQ(events[3].phase, FlutterPointerPhase::kUp);
  EXPECT_EQ(events[4].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[5].phase, FlutterPointerPhase::kRemove);

  controller.UnregisterMessageHandlers(window.message_router());
}

TEST(PointerInputControllerTest, InvertedStylusAndEraserFlags) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockPointerInputDelegate> delegate;
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  EXPECT_CALL(*proc_table, GetPointerInfo(_, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerPenInfo(_, _))
      .WillOnce([](UINT32 pointer_id, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 720;
        pen_info->rotation = 0;
        pen_info->penFlags = PEN_FLAG_INVERTED | PEN_FLAG_ERASER;
        return TRUE;
      });

  PointerInputController controller(&delegate, proc_table);
  controller.HandleWindowMessage(delegate.GetWindowHandle(), WM_POINTERDOWN, 1,
                                 MAKELPARAM(10, 10));

  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[1].device_kind, kFlutterPointerDeviceKindInvertedStylus);
  EXPECT_EQ(events[1].buttons, kFlutterPointerButtonStylusContact |
                                   kFlutterPointerButtonStylusSecondary);
}

TEST(PointerInputControllerTest, TouchPointerIdSequentialReuseOnLeave) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockPointerInputDelegate> delegate;
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  ON_CALL(*proc_table, GetPointerInfo(_, _))
      .WillByDefault([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_TOUCH;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON;
        return TRUE;
      });

  PointerInputController controller(&delegate, proc_table);
  HWND hwnd = delegate.GetWindowHandle();
  controller.HandleWindowMessage(hwnd, WM_POINTERDOWN, 42, MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_POINTERLEAVE, 42, MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_POINTERDOWN, 99, MAKELPARAM(20, 20));

  ASSERT_GE(events.size(), 5u);
  const int32_t expected_id_0 =
      (static_cast<int32_t>(kFlutterPointerDeviceKindTouch) << 28) | 0;
  EXPECT_EQ(events[1].device, expected_id_0);
  EXPECT_EQ(events[4].device, expected_id_0);
}

TEST(PointerInputControllerTest, FiltersSynthesizedMouseEventsViaExtraInfo) {
  NiceMock<MockPointerInputDelegate> delegate;
  PointerInputController controller(&delegate);
  HWND hwnd = delegate.GetWindowHandle();

  // Touch-synthesized mouse event (0xFF515780) and stylus-synthesized
  // (0xFF515700) must be ignored in mouse message handlers.
  EXPECT_CALL(delegate, GetMessageExtraInfo)
      .WillOnce(Return(0xFF515780))
      .WillOnce(Return(0xFF515701));
  EXPECT_CALL(delegate, SendPointerEvent).Times(0);

  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON,
                                 MAKELPARAM(10, 10));
}

TEST(PointerInputControllerTest, MouseCaptureAndMidDragWindowSwitchGuard) {
  NiceMock<MockPointerInputDelegate> delegate;
  PointerInputController controller(&delegate);
  HWND hwnd = delegate.GetWindowHandle();
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  // Button move without capture is ignored (#189583).
  EXPECT_CALL(delegate, GetCapture).WillOnce(Return(nullptr));
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON,
                                 MAKELPARAM(10, 10));
  EXPECT_TRUE(events.empty());

  // Press left button to acquire capture and transition to down state.
  EXPECT_CALL(delegate, SetCapture(hwnd)).Times(1);
  controller.HandleWindowMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON,
                                 MAKELPARAM(10, 10));
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kDown);

  // Button move with capture is dispatched as kMove.
  EXPECT_CALL(delegate, GetCapture).WillOnce(Return(hwnd));
  EXPECT_CALL(delegate, SyncModifiersIfNeeded(1 << 3)).Times(1);
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON | MK_CONTROL,
                                 MAKELPARAM(15, 15));
  ASSERT_EQ(events.size(), 3u);
  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kMove);

  // Button move when capture is lost is ignored (#189583).
  EXPECT_CALL(delegate, GetCapture).WillOnce(Return(nullptr));
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, MK_LBUTTON,
                                 MAKELPARAM(20, 20));
  EXPECT_EQ(events.size(), 3u);

  // Release left button to release capture.
  EXPECT_CALL(delegate, ReleaseCapture()).Times(1);
  controller.HandleWindowMessage(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(15, 15));
  ASSERT_EQ(events.size(), 4u);
  EXPECT_EQ(events[3].phase, FlutterPointerPhase::kUp);

  // Capture acquired on down, released only when last button is up.
  EXPECT_CALL(delegate, SetCapture(hwnd)).Times(2);
  EXPECT_CALL(delegate, ReleaseCapture()).Times(1);
  controller.HandleWindowMessage(hwnd, WM_RBUTTONDOWN, MK_RBUTTON,
                                 MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON | MK_RBUTTON,
                                 MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_RBUTTONUP, MK_LBUTTON,
                                 MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
}

TEST(PointerInputControllerTest, MouseWheelAndPanZoomEvents) {
  NiceMock<MockPointerInputDelegate> delegate;
  PointerInputController controller(&delegate);
  HWND hwnd = delegate.GetWindowHandle();
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  EXPECT_CALL(delegate, GetWheelScrollLines).WillOnce(Return(3));
  controller.HandleWindowMessage(hwnd, WM_MOUSEWHEEL,
                                 MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(0, 0));

  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[1].signal_kind,
            FlutterPointerSignalKind::kFlutterPointerSignalKindScroll);
  EXPECT_DOUBLE_EQ(events[1].scroll_delta_y, -100.0);

  events.clear();
  controller.OnPointerPanZoomStart(7);
  controller.OnPointerPanZoomUpdate(7, 15.0, -5.0, 1.25, 0.0);
  controller.OnScrollInertiaCancel(7);
  controller.OnPointerPanZoomEnd(7);

  ASSERT_EQ(events.size(), 5u);  // kAdd + Start + Update + InertiaCancel + End
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kPanZoomStart);
  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kPanZoomUpdate);
  EXPECT_DOUBLE_EQ(events[2].pan_x, 15.0);
  EXPECT_DOUBLE_EQ(events[2].scale, 1.25);
  EXPECT_EQ(
      events[3].signal_kind,
      FlutterPointerSignalKind::kFlutterPointerSignalKindScrollInertiaCancel);
  EXPECT_EQ(events[4].phase, FlutterPointerPhase::kPanZoomEnd);
}

TEST(PointerInputControllerTest, MouseLeaveSendsRemoveAndRearmsTracking) {
  NiceMock<MockPointerInputDelegate> delegate;
  PointerInputController controller(&delegate);
  HWND hwnd = delegate.GetWindowHandle();
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  EXPECT_CALL(delegate, TrackMouseEvent(_))
      .Times(2)
      .WillRepeatedly(Return(TRUE));

  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(18, 27));
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(32, 44));
  controller.HandleWindowMessage(hwnd, WM_MOUSELEAVE, 0, 0);
  // Subsequent move must re-arm TrackMouseEvent and re-add the pointer.
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(5, 6));

  ASSERT_EQ(events.size(), 6u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
  EXPECT_DOUBLE_EQ(events[1].x, 18.0);
  EXPECT_DOUBLE_EQ(events[1].y, 27.0);
  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[3].phase, FlutterPointerPhase::kRemove);
  EXPECT_DOUBLE_EQ(events[3].x, 32.0);
  EXPECT_DOUBLE_EQ(events[3].y, 44.0);
  EXPECT_EQ(events[4].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[5].phase, FlutterPointerPhase::kHover);
}

TEST(PointerInputControllerTest, FiltersSynthesizedMouseLeaveViaExtraInfo) {
  NiceMock<MockPointerInputDelegate> delegate;
  PointerInputController controller(&delegate);
  HWND hwnd = delegate.GetWindowHandle();
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  EXPECT_CALL(delegate, GetMessageExtraInfo)
      .WillOnce(Return(0))
      .WillOnce(Return(0xFF515780))
      .WillOnce(Return(0));
  EXPECT_CALL(delegate, TrackMouseEvent(_))
      .Times(2)
      .WillRepeatedly(Return(TRUE));

  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(10, 20));
  // Touch-synthesized WM_MOUSELEAVE must not emit kRemove, yet must reset
  // tracking_mouse_leave_ so the next mouse move re-arms TrackMouseEvent.
  controller.HandleWindowMessage(hwnd, WM_MOUSELEAVE, 0, 0);
  controller.HandleWindowMessage(hwnd, WM_MOUSEMOVE, 0, MAKELPARAM(12, 22));

  ASSERT_EQ(events.size(), 3u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kHover);
}

TEST(PointerInputControllerTest,
     MousePointerDownHorizontalWheelAndScreenToClient) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockPointerInputDelegate> delegate;
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  // Offset ScreenToClient by (-25, -35) to verify screen->client mapping.
  ON_CALL(delegate, ScreenToClient).WillByDefault([](HWND, LPPOINT pt) {
    if (pt) {
      pt->x -= 25;
      pt->y -= 35;
    }
    return TRUE;
  });
  ON_CALL(delegate, GetCursorPos).WillByDefault([](LPPOINT pt) {
    if (pt) {
      pt->x = 40;
      pt->y = 55;
    }
    return TRUE;
  });
  EXPECT_CALL(delegate, GetWheelScrollLines).WillOnce(Return(3));

  EXPECT_CALL(*proc_table, GetPointerInfo(7, _))
      .WillOnce([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_MOUSE;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON;
        return TRUE;
      });

  PointerInputController controller(&delegate, proc_table);
  HWND hwnd = delegate.GetWindowHandle();
  controller.HandleWindowMessage(hwnd, WM_POINTERDOWN, 7, MAKELPARAM(70, 95));
  controller.HandleWindowMessage(hwnd, WM_MOUSEHWHEEL,
                                 MAKEWPARAM(0, WHEEL_DELTA), 0);

  ASSERT_EQ(events.size(), 3u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[0].device_kind, kFlutterPointerDeviceKindMouse);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kDown);
  EXPECT_EQ(events[1].device_kind, kFlutterPointerDeviceKindMouse);
  EXPECT_EQ(events[1].buttons, kFlutterPointerButtonMousePrimary);
  EXPECT_DOUBLE_EQ(events[1].x, 45.0);
  EXPECT_DOUBLE_EQ(events[1].y, 60.0);

  EXPECT_EQ(events[2].signal_kind,
            FlutterPointerSignalKind::kFlutterPointerSignalKindScroll);
  EXPECT_DOUBLE_EQ(events[2].x, 15.0);
  EXPECT_DOUBLE_EQ(events[2].y, 20.0);
  EXPECT_DOUBLE_EQ(events[2].scroll_delta_x, 100.0);
  EXPECT_DOUBLE_EQ(events[2].scroll_delta_y, 0.0);
}

TEST(PointerInputControllerTest, StylusBarrelButtonToggleMidStroke) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockPointerInputDelegate> delegate;
  std::vector<FlutterPointerEvent> events;
  ON_CALL(delegate, SendPointerEvent)
      .WillByDefault(
          [&](const FlutterPointerEvent& e) { events.push_back(e); });

  ON_CALL(*proc_table, GetPointerInfo(_, _))
      .WillByDefault([](UINT32 pointer_id, POINTER_INFO* info) {
        info->pointerType = PT_PEN;
        info->pointerId = pointer_id;
        info->pointerFlags = POINTER_FLAG_INCONTACT;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerPenInfo(_, _))
      .WillOnce([](UINT32, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 720;
        pen_info->rotation = 0;
        pen_info->penFlags = 0;
        return TRUE;
      })
      .WillOnce([](UINT32, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 720;
        pen_info->rotation = 0;
        pen_info->penFlags = PEN_FLAG_BARREL;
        return TRUE;
      })
      .WillOnce([](UINT32, POINTER_PEN_INFO* pen_info) {
        pen_info->pressure = 720;
        pen_info->rotation = 0;
        pen_info->penFlags = 0;
        return TRUE;
      });

  PointerInputController controller(&delegate, proc_table);
  HWND hwnd = delegate.GetWindowHandle();
  controller.HandleWindowMessage(hwnd, WM_POINTERDOWN, 1, MAKELPARAM(10, 10));
  controller.HandleWindowMessage(hwnd, WM_POINTERUPDATE, 1, MAKELPARAM(12, 12));
  controller.HandleWindowMessage(hwnd, WM_POINTERUPDATE, 1, MAKELPARAM(14, 14));

  ASSERT_EQ(events.size(), 4u);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kDown);
  EXPECT_EQ(events[1].buttons, kFlutterPointerButtonStylusContact);
  EXPECT_EQ(events[2].phase, FlutterPointerPhase::kMove);
  EXPECT_EQ(events[2].buttons, kFlutterPointerButtonStylusContact |
                                   kFlutterPointerButtonStylusPrimary);
  EXPECT_EQ(events[3].phase, FlutterPointerPhase::kMove);
  EXPECT_EQ(events[3].buttons, kFlutterPointerButtonStylusContact);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
