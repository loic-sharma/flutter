// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_RESIZE_COORDINATOR_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_RESIZE_COORDINATOR_H_

#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

enum class ResizeState {
  kIdle,
  kResizeStarted,
  kFrameGenerated,
  kDone,
};

// Synchronizes platform-thread HWND resizing with raster-thread backing-surface
// generation/presentation without blocking on condition variables (which would
// deadlock merged UI/platform thread mode).
class ResizeCoordinator {
 public:
  static constexpr std::chrono::milliseconds kDefaultResizeTimeout{100};

  using PostTaskFn = std::function<void(fml::closure)>;
  using PollOnceFn = std::function<void(std::chrono::milliseconds)>;
  using ResizeSurfaceFn = std::function<bool(size_t width, size_t height)>;

  ResizeCoordinator(std::shared_ptr<WindowsProcTable> proc_table,
                    PostTaskFn post_task,
                    PollOnceFn poll_once,
                    ResizeSurfaceFn resize_surface,
                    std::chrono::milliseconds timeout = kDefaultResizeTimeout);
  ~ResizeCoordinator();

  // Returns true if a synchronous resize wait is required for the given state
  // and dimensions.
  static bool ShouldSyncResize(bool is_sized_to_content,
                               bool has_valid_surface,
                               size_t current_width,
                               size_t current_height,
                               size_t target_width,
                               size_t target_height);

  // Called on the platform thread. Marks resize started, invokes |send_metrics|
  // to inform the engine of the new bounds, and pumps |PollOnce| until the
  // matching frame is presented or the timeout expires.
  bool BeginResizeAndWait(size_t target_width,
                          size_t target_height,
                          const std::function<void()>& send_metrics);

  // Called on the raster thread when a frame of |width|x|height| is generated.
  bool OnFrameGenerated(size_t width, size_t height);

  // Called on the raster thread when an empty frame is generated.
  bool OnEmptyFrameGenerated();

  // Called on the raster thread after the frame is presented.
  void OnFramePresented();

  ResizeState state() const;
  bool IsResizePending() const;

 private:
  std::shared_ptr<WindowsProcTable> proc_table_;
  PostTaskFn post_task_;
  PollOnceFn poll_once_;
  ResizeSurfaceFn resize_surface_;
  std::chrono::milliseconds timeout_;

  mutable std::mutex mutex_;
  ResizeState state_ = ResizeState::kIdle;
  size_t target_width_ = 0;
  size_t target_height_ = 0;
  std::shared_ptr<std::atomic<bool>> alive_flag_;

  FML_DISALLOW_COPY_AND_ASSIGN(ResizeCoordinator);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_RESIZE_COORDINATOR_H_
