// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/render_surface_manager.h"

#include <chrono>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/make_copyable.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"

namespace flutter {

namespace {
// The maximum duration to block the Windows event loop while waiting
// for a window resize operation to complete.
constexpr std::chrono::milliseconds kWindowResizeTimeout{100};
}  // namespace

RenderSurfaceManager::RenderSurfaceManager(
    FlutterWindowsEngine* engine,
    std::shared_ptr<WindowsProcTable> windows_proc_table,
    std::function<HWND()> get_window_handle,
    FlutterWindowsViewSizingDelegate* sizing_delegate)
    : engine_(engine),
      windows_proc_table_(std::move(windows_proc_table)),
      get_window_handle_(std::move(get_window_handle)),
      sizing_delegate_(sizing_delegate) {
  if (windows_proc_table_ == nullptr) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }
}

RenderSurfaceManager::~RenderSurfaceManager() {
  DestroyRenderSurface();
}

bool RenderSurfaceManager::SurfaceWillUpdate(size_t cur_width,
                                             size_t cur_height,
                                             size_t target_width,
                                             size_t target_height) {
  // TODO (https://github.com/flutter/flutter/issues/65061) : Avoid special
  // handling for zero dimensions.
  bool non_zero_target_dims = target_height > 0 && target_width > 0;
  bool not_same_size =
      (cur_height != target_height) || (cur_width != target_width);
  return non_zero_target_dims && not_same_size;
}

void RenderSurfaceManager::CreateRenderSurface(size_t width, size_t height) {
  FML_DCHECK(surface_ == nullptr);

  if (engine_->egl_manager()) {
    {
      std::unique_lock<std::mutex> lock(resize_mutex_);
      surface_ = engine_->egl_manager()->CreateWindowSurface(
          get_window_handle_(), width, height);
      resize_target_width_ = width;
      resize_target_height_ = height;
    }

    UpdateVsync();
  }
}

void RenderSurfaceManager::DestroyRenderSurface() {
  std::unique_ptr<egl::WindowSurface> surface_to_destroy;
  {
    std::unique_lock<std::mutex> lock(resize_mutex_);
    surface_to_destroy = std::move(surface_);
  }
  if (!surface_to_destroy) {
    return;
  }

  // EGL surfaces are used on the raster thread if the engine is running.
  // There may be pending raster tasks that use this surface. Destroy the
  // surface on the raster thread to avoid concurrent uses.
  if (engine_->running()) {
    engine_->PostRasterThreadTask(fml::MakeCopyable(
        [surface = std::move(surface_to_destroy)] { surface->Destroy(); }));
  } else {
    // There's no raster thread if engine isn't running. The surface can be
    // destroyed on the platform thread.
    surface_to_destroy->Destroy();
  }
}

void RenderSurfaceManager::UpdateVsync() {
  egl::Manager* egl_manager = engine_->egl_manager();
  if (!egl_manager) {
    return;
  }

  egl::WindowSurface* surface = nullptr;
  {
    std::unique_lock<std::mutex> lock(resize_mutex_);
    surface = surface_.get();
  }
  bool needs_vsync = NeedsVsync();

  auto update_vsync = [egl_manager, surface, needs_vsync]() {
    if (!surface || !surface->IsValid()) {
      return;
    }

    if (!surface->MakeCurrent()) {
      FML_LOG(ERROR) << "Unable to make the render surface current to update "
                        "the swap interval";
      return;
    }

    if (!surface->SetVSyncEnabled(needs_vsync)) {
      FML_LOG(ERROR) << "Unable to update the render surface's swap interval";
    }

    if (!egl_manager->render_context()->ClearCurrent()) {
      FML_LOG(ERROR) << "Unable to clear current surface after updating "
                        "the swap interval";
    }
  };

  // Updating the vsync makes the EGL context and render surface current.
  // If the engine is running, the render surface should only be made current on
  // the raster thread. If the engine is initializing, the raster thread doesn't
  // exist yet and the render surface can be made current on the platform
  // thread.
  if (engine_->running()) {
    engine_->PostRasterThreadTask(update_vsync);
  } else {
    update_vsync();
  }
}

bool RenderSurfaceManager::NeedsVsync() const {
  // If the Desktop Window Manager composition is enabled,
  // the system itself synchronizes with vsync.
  // See: https://learn.microsoft.com/windows/win32/dwm/composition-ovw
  return !windows_proc_table_->DwmIsCompositionEnabled();
}

bool RenderSurfaceManager::OnEmptyFrameGenerated() {
  // Called on the raster thread.
  std::unique_lock<std::mutex> lock(resize_mutex_);

  if (surface_ == nullptr || !surface_->IsValid()) {
    return false;
  }

  if (resize_status_ != ResizeState::kResizeStarted) {
    return true;
  }

  if (!ResizeRenderSurface(resize_target_width_, resize_target_height_)) {
    return false;
  }

  // Platform thread is blocked for the entire duration until the
  // resize_status_ is set to kDone by |OnFramePresented|.
  resize_status_ = ResizeState::kFrameGenerated;
  return true;
}

bool RenderSurfaceManager::OnFrameGenerated(size_t width,
                                            size_t height,
                                            bool is_sized_to_content) {
  // Called on the raster thread.
  std::unique_lock<std::mutex> lock(resize_mutex_);

  if (surface_ == nullptr || !surface_->IsValid()) {
    return false;
  }

  if (is_sized_to_content) {
    if (!ResizeRenderSurface(width, height)) {
      return false;
    }

    if (sizing_delegate_) {
      sizing_delegate_->DidUpdateViewSize(width, height);
    }
    return true;
  }

  if (resize_status_ != ResizeState::kResizeStarted) {
    return true;
  }

  if (resize_target_width_ != width || resize_target_height_ != height) {
    return false;
  }

  if (!ResizeRenderSurface(resize_target_width_, resize_target_height_)) {
    return false;
  }

  // Platform thread is blocked for the entire duration until the
  // resize_status_ is set to kDone by |OnFramePresented|.
  resize_status_ = ResizeState::kFrameGenerated;
  return true;
}

void RenderSurfaceManager::OnFramePresented() {
  std::unique_lock<std::mutex> lock(resize_mutex_);

  switch (resize_status_) {
    case ResizeState::kResizeStarted:
      // The caller must first call |OnFrameGenerated| or
      // |OnEmptyFrameGenerated| before calling this method. This
      // indicates one of the following:
      //
      // 1. The caller did not call these methods.
      // 2. The caller ignored these methods' result.
      // 3. The platform thread started a resize after the caller called these
      //    methods. We might have presented a frame of the wrong size to the
      //    view.
      return;
    case ResizeState::kFrameGenerated: {
      // A frame was generated for a pending resize.
      resize_status_ = ResizeState::kDone;
      // Unblock the platform thread.
      engine_->task_runner()->PostTask([] {});

      auto proc_table = windows_proc_table_;
      lock.unlock();

      // Blocking the raster thread until DWM flushes alleviates glitches where
      // previous size surface is stretched over current size view.
      proc_table->DwmFlush();
      return;
    }
    case ResizeState::kDone:
      return;
  }
}

bool RenderSurfaceManager::OnWindowSizeChanged(
    size_t width,
    size_t height,
    const std::function<void()>& send_window_metrics) {
  if (!engine_->egl_manager()) {
    send_window_metrics();
    return true;
  }

  {
    std::unique_lock<std::mutex> lock(resize_mutex_);
    if (!surface_ || !surface_->IsValid()) {
      lock.unlock();
      send_window_metrics();
      return true;
    }

    // We're using OpenGL rendering. Resizing the surface must happen on the
    // raster thread.
    if (!SurfaceWillUpdate(surface_->width(), surface_->height(), width,
                           height)) {
      lock.unlock();
      send_window_metrics();
      return true;
    }

    resize_status_ = ResizeState::kResizeStarted;
    resize_target_width_ = width;
    resize_target_height_ = height;
  }

  send_window_metrics();

  const auto deadline = std::chrono::steady_clock::now() + kWindowResizeTimeout;

  while (true) {
    std::unique_lock<std::mutex> lock(resize_mutex_);
    if (resize_status_ == ResizeState::kDone) {
      return true;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      // Reset resize_status_ so ForceRedraw() is not permanently blocked after
      // a resize timeout.
      resize_status_ = ResizeState::kDone;
      return false;
    }
    const auto remaining =
        std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
    lock.unlock();
    engine_->task_runner()->PollOnce(remaining);
  }
}

void RenderSurfaceManager::ForceRedraw() {
  bool is_done = false;
  {
    std::unique_lock<std::mutex> lock(resize_mutex_);
    is_done = (resize_status_ == ResizeState::kDone);
  }
  if (is_done) {
    // Request new frame.
    engine_->ScheduleFrame();
  }
}

egl::WindowSurface* RenderSurfaceManager::surface() const {
  std::unique_lock<std::mutex> lock(resize_mutex_);
  return surface_.get();
}

void RenderSurfaceManager::SetSurfaceForTesting(
    std::unique_ptr<egl::WindowSurface> surface) {
  std::unique_lock<std::mutex> lock(resize_mutex_);
  surface_ = std::move(surface);
}

bool RenderSurfaceManager::ResizeRenderSurface(size_t width, size_t height) {
  FML_DCHECK(surface_ != nullptr);

  // No-op if the surface is already the desired size.
  if (width == surface_->width() && height == surface_->height()) {
    return true;
  }

  auto const existing_vsync = surface_->vsync_enabled();

  // TODO: Destroying the surface and re-creating it is expensive.
  // Ideally this would use ANGLE's automatic surface sizing instead.
  // See: https://github.com/flutter/flutter/issues/79427
  if (!surface_->Destroy()) {
    FML_LOG(ERROR) << "View resize failed to destroy surface";
    return false;
  }

  std::unique_ptr<egl::WindowSurface> resized_surface =
      engine_->egl_manager()->CreateWindowSurface(get_window_handle_(), width,
                                                  height);
  if (!resized_surface) {
    FML_LOG(ERROR) << "View resize failed to create surface";
    return false;
  }

  if (!resized_surface->MakeCurrent() ||
      !resized_surface->SetVSyncEnabled(existing_vsync)) {
    // Surfaces block until the v-blank by default.
    // Failing to update the vsync might result in unnecessary blocking.
    // This regresses performance but not correctness.
    FML_LOG(ERROR) << "View resize failed to set vsync";
  }

  surface_ = std::move(resized_surface);
  return true;
}

}  // namespace flutter
