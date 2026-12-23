// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_VSYNC_SCHEDULER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_VSYNC_SCHEDULER_H_

#include <chrono>
#include <optional>

#include "flutter/fml/macros.h"

namespace flutter {

// Computes vsync frame timing intervals aligned to a reference start time.
class VsyncScheduler {
 public:
  struct VsyncTimings {
    std::chrono::nanoseconds frame_start_time;
    std::chrono::nanoseconds frame_target_time;
  };

  VsyncScheduler() = default;
  ~VsyncScheduler() = default;

  // Snaps |value| forward to the next tick aligned with |tick_phase| and
  // spaced by |tick_interval|.
  static std::chrono::nanoseconds SnapToNextTick(
      std::chrono::nanoseconds value,
      std::chrono::nanoseconds tick_phase,
      std::chrono::nanoseconds tick_interval);

  // Returns the approximate time between vblank events.
  std::chrono::nanoseconds FrameInterval() const;

  // Computes the next vsync frame start and target timestamps for
  // |current_time|.
  VsyncTimings ComputeNextVsync(std::chrono::nanoseconds current_time) const;

  // Sets the start time used to align frames.
  void SetStartTime(std::chrono::nanoseconds start_time) {
    start_time_ = start_time;
  }

  // Overrides the frame interval (or clears the override with std::nullopt).
  void SetFrameInterval(
      std::optional<std::chrono::nanoseconds> frame_interval) {
    frame_interval_override_ = frame_interval;
  }

 private:
  // The start time used to align frames.
  std::chrono::nanoseconds start_time_ = std::chrono::nanoseconds::zero();

  // An override of the frame interval used by EngineModifier for testing.
  std::optional<std::chrono::nanoseconds> frame_interval_override_ =
      std::nullopt;

  FML_DISALLOW_COPY_AND_ASSIGN(VsyncScheduler);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_VSYNC_SCHEDULER_H_
