// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_RENDER_SURFACE_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_RENDER_SURFACE_MANAGER_H_

#include <windows.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/egl/window_surface.h"
#include "flutter/shell/platform/windows/windows_proc_table.h"

namespace flutter {

class FlutterWindowsEngine;
class FlutterWindowsViewSizingDelegate;

// Manages the EGL window surface and platform/raster thread resize
// synchronization for a FlutterWindowsView.
class RenderSurfaceManager {
 public:
  RenderSurfaceManager(
      FlutterWindowsEngine* engine,
      std::shared_ptr<WindowsProcTable> windows_proc_table,
      std::function<HWND()> get_window_handle,
      FlutterWindowsViewSizingDelegate* sizing_delegate = nullptr);

  ~RenderSurfaceManager();

  // Returns true if the surface will be updated as part of the resize process.
  //
  // This is called on window resize to determine if the platform thread needs
  // to be blocked until the frame with the right size has been rendered. It
  // should be kept in-sync with how the engine deals with a new surface request
  // as seen in `CreateOrUpdateSurface` in `GPUSurfaceGL`.
  static bool SurfaceWillUpdate(size_t cur_width,
                                size_t cur_height,
                                size_t target_width,
                                size_t target_height);

  // Create a rendering surface for the view with the given physical dimensions.
  // This is a no-op if using software rasterization.
  void CreateRenderSurface(size_t width, size_t height);

  // Destroys the rendering surface if one exists.
  // If the engine is running, destruction is posted to the raster thread.
  void DestroyRenderSurface();

  // Updates the surface's swap interval to match |NeedsVsync()|.
  void UpdateVsync();

  // If true, rendering to the window should synchronize with the vsync
  // to prevent screen tearing.
  bool NeedsVsync() const;

  // Called on the raster thread when |CompositorOpenGL| receives an empty
  // frame. Returns true if the frame can be presented.
  bool OnEmptyFrameGenerated();

  // Called on the raster thread when |CompositorOpenGL| receives a frame.
  // Returns true if the frame can be presented.
  bool OnFrameGenerated(size_t width, size_t height, bool is_sized_to_content);

  // Called on the raster thread after |CompositorOpenGL| presents a frame.
  // Completes a view resize if one is pending.
  void OnFramePresented();

  // Called on the platform thread when the window size changes.
  // Invokes |send_window_metrics| and, when using OpenGL surface resizing,
  // blocks until the raster thread presents the resized frame or times out.
  bool OnWindowSizeChanged(size_t width,
                           size_t height,
                           const std::function<void()>& send_window_metrics);

  // Tells the engine to generate a new frame if no resize is pending.
  void ForceRedraw();

  // Get the EGL surface that backs the view.
  // This might be nullptr or an invalid surface.
  egl::WindowSurface* surface() const;

  // Overrides the EGL surface in tests.
  void SetSurfaceForTesting(std::unique_ptr<egl::WindowSurface> surface);

 private:
  // States a resize event can be in.
  enum class ResizeState {
    // When a resize event has started but is in progress.
    kResizeStarted,
    // After a resize event starts and the framework has been notified to
    // generate a frame for the right size.
    kFrameGenerated,
    // Default state for when no resize is in progress. Also used to indicate
    // that during a resize event, a frame with the right size has been rendered
    // and the buffers have been swapped.
    kDone,
  };

  // Resize the surface to the desired size.
  //
  // If the dimensions have changed, this destroys the original surface and
  // creates a new one.
  //
  // This must be run on the raster thread. This binds the surface to the
  // current thread.
  //
  // Width and height are the surface's desired physical pixel dimensions.
  bool ResizeRenderSurface(size_t width, size_t height);

  FlutterWindowsEngine* engine_ = nullptr;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  std::function<HWND()> get_window_handle_;
  FlutterWindowsViewSizingDelegate* sizing_delegate_ = nullptr;

  // The EGL surface backing the view.
  //
  // Null if using software rasterization, the surface hasn't been created yet,
  // or if surface creation failed.
  std::unique_ptr<egl::WindowSurface> surface_;

  // Protects resize_status_, resize_target_width_, resize_target_height_,
  // and surface_ updates.
  mutable std::mutex resize_mutex_;

  // Indicates the state of a window resize event. Platform thread will be
  // blocked while this is not done. Guarded by resize_mutex_.
  ResizeState resize_status_ = ResizeState::kDone;

  // Target for the window width. Valid when resize is pending. Guarded by
  // resize_mutex_.
  size_t resize_target_width_ = 0;

  // Target for the window height. Valid when resize is pending. Guarded by
  // resize_mutex_.
  size_t resize_target_height_ = 0;

  FML_DISALLOW_COPY_AND_ASSIGN(RenderSurfaceManager);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_RENDER_SURFACE_MANAGER_H_
