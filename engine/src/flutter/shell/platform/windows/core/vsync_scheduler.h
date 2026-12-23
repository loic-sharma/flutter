// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VSYNC_SCHEDULER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VSYNC_SCHEDULER_H_

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

// Computes vsync frame intervals and target presentation timestamps using DWM
// composition timing info.
class VsyncScheduler {
 public:
  explicit VsyncScheduler(std::shared_ptr<WindowsProcTable> proc_table);
  ~VsyncScheduler();

  std::chrono::nanoseconds FrameInterval() const;

  // Returns {frame_start_time_nanos, frame_target_time_nanos}.
  std::pair<int64_t, int64_t> ComputeNextFrameTimes(
      uint64_t current_time_nanos) const;

  static std::chrono::nanoseconds SnapToNextTick(
      std::chrono::nanoseconds value,
      std::chrono::nanoseconds tick_phase,
      std::chrono::nanoseconds tick_interval);

  void SetStartTime(std::chrono::nanoseconds start_time) {
    start_time_ = start_time;
  }

  void SetFrameIntervalOverride(
      std::optional<std::chrono::nanoseconds> interval) {
    frame_interval_override_ = interval;
  }

 private:
  std::shared_ptr<WindowsProcTable> proc_table_;
  std::chrono::nanoseconds start_time_ = std::chrono::nanoseconds::zero();
  std::optional<std::chrono::nanoseconds> frame_interval_override_;

  FML_DISALLOW_COPY_AND_ASSIGN(VsyncScheduler);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VSYNC_SCHEDULER_H_
