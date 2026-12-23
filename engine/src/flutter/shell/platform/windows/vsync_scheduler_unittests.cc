// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/vsync_scheduler.h"

#include <chrono>

#include "gtest/gtest.h"

namespace flutter {
namespace testing {

TEST(VsyncSchedulerTest, SnapToNextTickExactAlignment) {
  constexpr std::chrono::nanoseconds kInterval(16600000);
  constexpr std::chrono::nanoseconds kPhase(1000);

  EXPECT_EQ(VsyncScheduler::SnapToNextTick(kPhase, kPhase, kInterval), kPhase);
  EXPECT_EQ(
      VsyncScheduler::SnapToNextTick(kPhase + kInterval * 3, kPhase, kInterval),
      kPhase + kInterval * 3);
}

TEST(VsyncSchedulerTest, SnapToNextTickMidInterval) {
  constexpr std::chrono::nanoseconds kInterval(16600000);

  EXPECT_EQ(VsyncScheduler::SnapToNextTick(std::chrono::nanoseconds(1),
                                           std::chrono::nanoseconds::zero(),
                                           kInterval),
            kInterval);

  constexpr std::chrono::nanoseconds kPhase(500);
  EXPECT_EQ(VsyncScheduler::SnapToNextTick(std::chrono::nanoseconds(1000),
                                           kPhase, kInterval),
            kPhase + kInterval);
}

TEST(VsyncSchedulerTest, SnapToNextTickBeforePhaseDoesNotSkipInterval) {
  constexpr std::chrono::nanoseconds kInterval(16);
  constexpr std::chrono::nanoseconds kPhase(100);

  EXPECT_EQ(VsyncScheduler::SnapToNextTick(std::chrono::nanoseconds(50), kPhase,
                                           kInterval),
            std::chrono::nanoseconds(52));
  EXPECT_EQ(VsyncScheduler::SnapToNextTick(std::chrono::nanoseconds(52), kPhase,
                                           kInterval),
            std::chrono::nanoseconds(52));
}

TEST(VsyncSchedulerTest, SnapToNextTickNonPositiveInterval) {
  constexpr std::chrono::nanoseconds kValue(12345);
  EXPECT_EQ(
      VsyncScheduler::SnapToNextTick(kValue, std::chrono::nanoseconds::zero(),
                                     std::chrono::nanoseconds::zero()),
      kValue);
  EXPECT_EQ(
      VsyncScheduler::SnapToNextTick(kValue, std::chrono::nanoseconds::zero(),
                                     std::chrono::nanoseconds(-100)),
      kValue);
}

TEST(VsyncSchedulerTest, FrameIntervalOverrideAndFallback) {
  VsyncScheduler scheduler;

  // Without an override, FrameInterval() queries DWM or falls back to ~60Hz.
  EXPECT_GT(scheduler.FrameInterval(), std::chrono::nanoseconds::zero());

  constexpr std::chrono::nanoseconds kCustomInterval(8333333);
  scheduler.SetFrameInterval(kCustomInterval);
  EXPECT_EQ(scheduler.FrameInterval(), kCustomInterval);

  scheduler.SetFrameInterval(std::nullopt);
  EXPECT_GT(scheduler.FrameInterval(), std::chrono::nanoseconds::zero());
}

TEST(VsyncSchedulerTest, ComputeNextVsyncUsesStartTimeAndInterval) {
  VsyncScheduler scheduler;
  scheduler.SetStartTime(std::chrono::nanoseconds(1000));
  scheduler.SetFrameInterval(std::chrono::nanoseconds(16000000));

  auto timings = scheduler.ComputeNextVsync(std::chrono::nanoseconds(2000));
  EXPECT_EQ(timings.frame_start_time, std::chrono::nanoseconds(16001000));
  EXPECT_EQ(timings.frame_target_time, std::chrono::nanoseconds(32001000));
}

}  // namespace testing
}  // namespace flutter
