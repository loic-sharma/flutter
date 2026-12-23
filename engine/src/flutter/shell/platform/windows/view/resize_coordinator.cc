// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/resize_coordinator.h"

#include <utility>

namespace flutter {
namespace windows_embedder {

ResizeCoordinator::ResizeCoordinator(
    std::shared_ptr<WindowsProcTable> proc_table,
    PostTaskFn post_task,
    PollOnceFn poll_once,
    ResizeSurfaceFn resize_surface,
    std::chrono::milliseconds timeout)
    : proc_table_(std::move(proc_table)),
      post_task_(std::move(post_task)),
      poll_once_(std::move(poll_once)),
      resize_surface_(std::move(resize_surface)),
      timeout_(timeout),
      alive_flag_(std::make_shared<std::atomic<bool>>(true)) {
  if (!proc_table_) {
    proc_table_ = std::make_shared<WindowsProcTable>();
  }
}

ResizeCoordinator::~ResizeCoordinator() {
  alive_flag_->store(false);
}

// static
bool ResizeCoordinator::ShouldSyncResize(bool is_sized_to_content,
                                         bool has_valid_surface,
                                         size_t current_width,
                                         size_t current_height,
                                         size_t target_width,
                                         size_t target_height) {
  if (is_sized_to_content || !has_valid_surface) {
    return false;
  }
  const bool non_zero_target_dims = target_width > 0 && target_height > 0;
  const bool size_changed =
      (current_width != target_width) || (current_height != target_height);
  return non_zero_target_dims && size_changed;
}

bool ResizeCoordinator::BeginResizeAndWait(
    size_t target_width,
    size_t target_height,
    const std::function<void()>& send_metrics) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_ = ResizeState::kResizeStarted;
    target_width_ = target_width;
    target_height_ = target_height;
  }

  if (send_metrics) {
    send_metrics();
  }

  const auto deadline = std::chrono::steady_clock::now() + timeout_;
  while (true) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (state_ == ResizeState::kDone) {
        return true;
      }
    }

    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      return false;
    }

    auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    if (remaining.count() <= 0) {
      remaining = std::chrono::milliseconds(1);
    }
    if (poll_once_) {
      poll_once_(remaining);
    } else {
      return false;
    }
  }
}

bool ResizeCoordinator::OnFrameGenerated(size_t width, size_t height) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ != ResizeState::kResizeStarted) {
    return true;
  }

  if (target_width_ != width || target_height_ != height) {
    return false;
  }

  if (!resize_surface_ || !resize_surface_(target_width_, target_height_)) {
    return false;
  }

  state_ = ResizeState::kFrameGenerated;
  return true;
}

bool ResizeCoordinator::OnEmptyFrameGenerated() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (state_ != ResizeState::kResizeStarted) {
    return true;
  }

  if (!resize_surface_ || !resize_surface_(target_width_, target_height_)) {
    return false;
  }

  state_ = ResizeState::kFrameGenerated;
  return true;
}

void ResizeCoordinator::OnFramePresented() {
  std::unique_lock<std::mutex> lock(mutex_);
  switch (state_) {
    case ResizeState::kFrameGenerated: {
      state_ = ResizeState::kDone;
      auto alive = alive_flag_;
      auto post_task = post_task_;
      lock.unlock();

      if (post_task) {
        post_task([alive]() { (void)alive->load(); });
      }
      if (proc_table_) {
        proc_table_->DwmFlush();
      }
      break;
    }
    case ResizeState::kIdle:
    case ResizeState::kResizeStarted:
    case ResizeState::kDone:
      break;
  }
}

ResizeState ResizeCoordinator::state() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

bool ResizeCoordinator::IsResizePending() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_ == ResizeState::kResizeStarted ||
         state_ == ResizeState::kFrameGenerated;
}

}  // namespace windows_embedder
}  // namespace flutter
