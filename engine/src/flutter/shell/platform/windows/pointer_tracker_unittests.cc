// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/pointer_tracker.h"

#include <cmath>
#include <vector>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {
constexpr FlutterViewId kTestViewId = 42;
constexpr double kPi = 3.14159265358979323846;
}  // namespace

TEST(PointerTrackerTest, SynthesizesAddBeforeMoveAndTracksHover) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  tracker.OnPointerMove(100.0, 200.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/1, /*buttons=*/0, /*rotation=*/90,
                        /*pressure=*/512);

  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[0].x, 100.0);
  EXPECT_EQ(events[0].y, 200.0);
  EXPECT_EQ(events[0].view_id, kTestViewId);
  EXPECT_EQ(events[0].device_kind, kFlutterPointerDeviceKindMouse);
  EXPECT_EQ(events[0].buttons, 0u);
  EXPECT_EQ(events[0].struct_size, sizeof(FlutterPointerEvent));

  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[1].x, 100.0);
  EXPECT_EQ(events[1].y, 200.0);
  EXPECT_EQ(events[1].view_id, kTestViewId);
  EXPECT_EQ(events[1].buttons, 0u);
  EXPECT_EQ(events[1].pressure, 512.0);
  EXPECT_EQ(events[1].pressure_min, 0.0);
  EXPECT_EQ(events[1].pressure_max, 1024.0);
  EXPECT_NEAR(events[1].rotation, 90.0 * (kPi / 180.0), 1e-6);

  // Subsequent move should not synthesize another kAdd.
  events.clear();
  tracker.OnPointerMove(150.0, 250.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/1, /*buttons=*/0, /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[0].x, 150.0);
  EXPECT_EQ(events[0].y, 250.0);
}

TEST(PointerTrackerTest, MultiButtonPressAndReleaseTransitions) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  // Zero-button down is ignored.
  tracker.OnPointerDown(10.0, 20.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/0, /*buttons=*/0, /*rotation=*/0,
                        /*pressure=*/0);
  EXPECT_TRUE(events.empty());

  // Primary button down synthesizes kAdd + kDown.
  tracker.OnPointerDown(10.0, 20.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/0, kFlutterPointerButtonMousePrimary,
                        /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kDown);
  EXPECT_EQ(events[1].buttons,
            static_cast<int64_t>(kFlutterPointerButtonMousePrimary));

  // Secondary button down while primary is held emits kMove with both buttons.
  events.clear();
  tracker.OnPointerDown(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/0, kFlutterPointerButtonMouseSecondary,
                        /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kMove);
  EXPECT_EQ(events[0].buttons,
            static_cast<int64_t>(kFlutterPointerButtonMousePrimary |
                                 kFlutterPointerButtonMouseSecondary));

  // Releasing primary while secondary stays held emits kMove.
  events.clear();
  tracker.OnPointerUp(15.0, 25.0, kFlutterPointerDeviceKindMouse,
                      /*device_id=*/0, kFlutterPointerButtonMousePrimary);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kMove);
  EXPECT_EQ(events[0].buttons,
            static_cast<int64_t>(kFlutterPointerButtonMouseSecondary));

  // Releasing remaining button with buttons=0 emits kUp and clears down state.
  events.clear();
  tracker.OnPointerUp(20.0, 30.0, kFlutterPointerDeviceKindMouse,
                      /*device_id=*/0, /*buttons=*/0);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kUp);
  EXPECT_EQ(events[0].buttons, 0);

  // Move after kUp is kHover again.
  events.clear();
  tracker.OnPointerMove(25.0, 35.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/0, /*buttons=*/0, /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kHover);
}

TEST(PointerTrackerTest, PointerLeaveRemovesStateAndResynthesizesAdd) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  tracker.OnPointerMove(10.0, 10.0, kFlutterPointerDeviceKindTouch,
                        /*device_id=*/3, /*buttons=*/0, /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);

  events.clear();
  tracker.OnPointerLeave(10.0, 10.0, kFlutterPointerDeviceKindTouch,
                         /*device_id=*/3);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kRemove);

  // Moving again after leave should synthesize a fresh kAdd.
  events.clear();
  tracker.OnPointerMove(20.0, 20.0, kFlutterPointerDeviceKindTouch,
                        /*device_id=*/3, /*buttons=*/0, /*rotation=*/0,
                        /*pressure=*/0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
}

TEST(PointerTrackerTest, DistinctDeviceKindsDoNotCollide) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  tracker.OnPointerDown(10.0, 10.0, kFlutterPointerDeviceKindMouse,
                        /*device_id=*/5, kFlutterPointerButtonMousePrimary, 0,
                        0);
  tracker.OnPointerDown(20.0, 20.0, kFlutterPointerDeviceKindStylus,
                        /*device_id=*/5, kFlutterPointerButtonMousePrimary, 0,
                        0);

  ASSERT_EQ(events.size(), 4u);
  EXPECT_EQ(events[1].device_kind, kFlutterPointerDeviceKindMouse);
  EXPECT_EQ(events[3].device_kind, kFlutterPointerDeviceKindStylus);
  EXPECT_NE(events[1].device, events[3].device);
}

TEST(PointerTrackerTest, PanZoomLifecyclePreservesStartCoordinates) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  tracker.OnPointerPanZoomStart(/*device_id=*/7, 120.0, 240.0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kPanZoomStart);
  EXPECT_EQ(events[1].device_kind, kFlutterPointerDeviceKindTrackpad);
  EXPECT_EQ(events[1].x, 120.0);
  EXPECT_EQ(events[1].y, 240.0);

  events.clear();
  tracker.OnPointerPanZoomUpdate(/*device_id=*/7, /*pan_x=*/15.0,
                                 /*pan_y=*/-30.0, /*scale=*/1.5,
                                 /*rotation=*/0.25);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kPanZoomUpdate);
  EXPECT_EQ(events[0].x, 120.0);
  EXPECT_EQ(events[0].y, 240.0);
  EXPECT_EQ(events[0].pan_x, 15.0);
  EXPECT_EQ(events[0].pan_y, -30.0);
  EXPECT_EQ(events[0].scale, 1.5);
  EXPECT_EQ(events[0].rotation, 0.25);

  events.clear();
  tracker.OnPointerPanZoomEnd(/*device_id=*/7);
  ASSERT_EQ(events.size(), 1u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kPanZoomEnd);
  EXPECT_EQ(events[0].x, 120.0);
  EXPECT_EQ(events[0].y, 240.0);
}

TEST(PointerTrackerTest, ScrollAndScrollInertiaCancel) {
  std::vector<FlutterPointerEvent> events;
  PointerTracker tracker(kTestViewId, [&](const FlutterPointerEvent& event) {
    events.push_back(event);
  });

  tracker.OnScroll(50.0, 60.0, /*delta_x=*/2.0, /*delta_y=*/-3.0,
                   /*scroll_offset_multiplier=*/120,
                   kFlutterPointerDeviceKindMouse, /*device_id=*/0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[1].signal_kind,
            FlutterPointerSignalKind::kFlutterPointerSignalKindScroll);
  EXPECT_EQ(events[1].scroll_delta_x, 240.0);
  EXPECT_EQ(events[1].scroll_delta_y, -360.0);

  events.clear();
  tracker.OnScrollInertiaCancel(/*device_id=*/9, 75.0, 85.0);
  ASSERT_EQ(events.size(), 2u);
  EXPECT_EQ(events[0].phase, FlutterPointerPhase::kAdd);
  EXPECT_EQ(events[1].phase, FlutterPointerPhase::kHover);
  EXPECT_EQ(events[1].device_kind, kFlutterPointerDeviceKindTrackpad);
  EXPECT_EQ(
      events[1].signal_kind,
      FlutterPointerSignalKind::kFlutterPointerSignalKindScrollInertiaCancel);
  EXPECT_EQ(events[1].x, 75.0);
  EXPECT_EQ(events[1].y, 85.0);
}

}  // namespace testing
}  // namespace flutter
