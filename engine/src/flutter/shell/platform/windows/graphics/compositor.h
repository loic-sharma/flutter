// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_COMPOSITOR_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_COMPOSITOR_H_

#include <cstddef>

#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {

namespace egl {
class WindowSurface;
}  // namespace egl

class FlutterView;

// Narrow render-target interface implemented by FlutterView / RenderSurface so
// Compositor implementations remain decoupled from view internals.
class RenderTarget {
 public:
  virtual ~RenderTarget() = default;

  // Returns the EGL window surface backing this render target, or nullptr.
  virtual egl::WindowSurface* surface() const = 0;

  // Called on the raster thread when an empty frame is presented.
  // Returns true if the surface is ready to be cleared and presented.
  virtual bool OnEmptyFrameGenerated() = 0;

  // Called on the raster thread when a frame of |width| x |height| is ready.
  // Returns true if the surface is valid and matches the target dimensions.
  virtual bool OnFrameGenerated(size_t width, size_t height) = 0;

  // Called on the raster thread after the OpenGL frame is presented.
  virtual void OnFramePresented() = 0;

  // Clears a previously presented software surface.
  virtual bool ClearSurface() = 0;

  // Presents a software-rendered RGBA/BGRA bitmap to the target.
  virtual bool PresentSoftwareBitmap(const void* allocation,
                                     size_t row_bytes,
                                     size_t height) = 0;
};

// Enables the Flutter engine to render content on Windows.
//
// The engine uses this to:
//
// 1. Create backing stores used for rendering Flutter content
// 2. Composite and present Flutter content onto a render target
class Compositor {
 public:
  virtual ~Compositor() = default;

  // Creates a backing store used for rendering Flutter content.
  //
  // The backing store's configuration is stored in |backing_store_out|.
  virtual bool CreateBackingStore(const FlutterBackingStoreConfig& config,
                                  FlutterBackingStore* backing_store_out) = 0;

  // Destroys a backing store and releases its resources.
  virtual bool CollectBackingStore(const FlutterBackingStore* store) = 0;

  // Present Flutter content and platform views onto the render target.
  virtual bool Present(RenderTarget* target,
                       const FlutterLayer** layers,
                       size_t layers_count) = 0;
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_COMPOSITOR_H_
