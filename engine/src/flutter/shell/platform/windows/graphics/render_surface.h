// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_RENDER_SURFACE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_RENDER_SURFACE_H_

#include <windows.h>

#include <cstddef>
#include <functional>
#include <memory>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "flutter/shell/platform/windows/graphics/egl/window_surface.h"

namespace flutter {
namespace windows_embedder {

// Owns and manages the EGL window surface backing a FlutterView.
class RenderSurface {
 public:
  using PostRasterTaskFn = std::function<bool(fml::closure)>;

  explicit RenderSurface(egl::Manager* egl_manager);
  ~RenderSurface();

  egl::WindowSurface* surface() const { return surface_.get(); }
  bool HasValidSurface() const { return surface_ && surface_->IsValid(); }

  bool Create(HWND hwnd,
              size_t width,
              size_t height,
              bool needs_vsync,
              bool engine_running,
              const PostRasterTaskFn& post_raster_task);

  // Destroys and recreates the EGL window surface for |width|x|height| on the
  // raster thread.
  bool Resize(HWND hwnd, size_t width, size_t height);

  void UpdateVsync(bool needs_vsync,
                   bool engine_running,
                   const PostRasterTaskFn& post_raster_task);

  void Destroy(bool engine_running, const PostRasterTaskFn& post_raster_task);

  // Test hook used by ViewModifier.
  void SetSurfaceForTesting(std::unique_ptr<egl::WindowSurface> surface);

 private:
  egl::Manager* egl_manager_;
  std::unique_ptr<egl::WindowSurface> surface_;

  FML_DISALLOW_COPY_AND_ASSIGN(RenderSurface);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_RENDER_SURFACE_H_
