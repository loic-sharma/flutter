// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/vsync_scheduler.h"

#include <dwmapi.h>

namespace flutter {

// static
std::chrono::nanoseconds VsyncScheduler::SnapToNextTick(
    std::chrono::nanoseconds value,
    std::chrono::nanoseconds tick_phase,
    std::chrono::nanoseconds tick_interval) {
  if (tick_interval <= std::chrono::nanoseconds::zero()) {
    return value;
  }
  std::chrono::nanoseconds offset = (tick_phase - value) % tick_interval;
  if (offset < std::chrono::nanoseconds::zero()) {
    offset = offset + tick_interval;
  }
  return value + offset;
}

std::chrono::nanoseconds VsyncScheduler::FrameInterval() const {
  if (frame_interval_override_.has_value()) {
    return frame_interval_override_.value();
  }
  uint64_t interval = 16600000;

  DWM_TIMING_INFO timing_info = {};
  timing_info.cbSize = sizeof(timing_info);
  HRESULT result = DwmGetCompositionTimingInfo(NULL, &timing_info);
  if (result == S_OK && timing_info.rateRefresh.uiDenominator > 0 &&
      timing_info.rateRefresh.uiNumerator > 0) {
    interval = static_cast<uint64_t>(
        static_cast<double>(timing_info.rateRefresh.uiDenominator *
                            1000000000.0) /
        static_cast<double>(timing_info.rateRefresh.uiNumerator));
  }

  return std::chrono::nanoseconds(interval);
}

VsyncScheduler::VsyncTimings VsyncScheduler::ComputeNextVsync(
    std::chrono::nanoseconds current_time) const {
  std::chrono::nanoseconds frame_interval = FrameInterval();
  auto next = SnapToNextTick(current_time, start_time_, frame_interval);
  return {next, next + frame_interval};
}

}  // namespace flutter
