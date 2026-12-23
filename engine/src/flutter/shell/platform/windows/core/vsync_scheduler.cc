// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/vsync_scheduler.h"

#include <dwmapi.h>

#include <utility>

namespace flutter {
namespace windows_embedder {

namespace {
constexpr uint64_t kDefaultFrameIntervalNanos = 16600000;
}  // namespace

VsyncScheduler::VsyncScheduler(std::shared_ptr<WindowsProcTable> proc_table)
    : proc_table_(std::move(proc_table)) {}

VsyncScheduler::~VsyncScheduler() = default;

// static
std::chrono::nanoseconds VsyncScheduler::SnapToNextTick(
    std::chrono::nanoseconds value,
    std::chrono::nanoseconds tick_phase,
    std::chrono::nanoseconds tick_interval) {
  std::chrono::nanoseconds offset = (tick_phase - value) % tick_interval;
  if (offset != std::chrono::nanoseconds::zero()) {
    offset = offset + tick_interval;
  }
  return value + offset;
}

std::chrono::nanoseconds VsyncScheduler::FrameInterval() const {
  if (frame_interval_override_.has_value()) {
    return frame_interval_override_.value();
  }

  uint64_t interval = kDefaultFrameIntervalNanos;
  DWM_TIMING_INFO timing_info = {};
  timing_info.cbSize = sizeof(timing_info);
  HRESULT result =
      proc_table_->DwmGetCompositionTimingInfo(nullptr, &timing_info);
  if (result == S_OK && timing_info.rateRefresh.uiDenominator > 0 &&
      timing_info.rateRefresh.uiNumerator > 0) {
    interval = static_cast<uint64_t>(
        static_cast<double>(timing_info.rateRefresh.uiDenominator *
                            1000000000.0) /
        static_cast<double>(timing_info.rateRefresh.uiNumerator));
  }
  return std::chrono::nanoseconds(interval);
}

std::pair<int64_t, int64_t> VsyncScheduler::ComputeNextFrameTimes(
    uint64_t current_time_nanos) const {
  std::chrono::nanoseconds current_time(current_time_nanos);
  std::chrono::nanoseconds interval = FrameInterval();
  std::chrono::nanoseconds next =
      SnapToNextTick(current_time, start_time_, interval);
  return {next.count(), (next + interval).count()};
}

}  // namespace windows_embedder
}  // namespace flutter
