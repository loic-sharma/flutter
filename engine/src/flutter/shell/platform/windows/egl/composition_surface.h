// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_

#include <EGL/egl.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/egl/window_surface.h"

namespace flutter {
namespace egl {

// A window surface that is displayed using a |DirectCompositionTree| owned by
// Flutter, instead of a swapchain that ANGLE creates for the HWND.
//
// Presenting does not add the surface to the tree or commit the tree. That is
// up to the caller, as all of a frame's layers should be displayed together.
//
// The surface draws to one of:
//
//  * A swapchain. The EGL surface wraps its back buffer. Direct3D 11 rotates
//  the
//    buffers of flip model swapchains such that buffer 0 is always the current
//    back buffer, so it only needs to be wrapped once.
//  * A DirectComposition surface. These provide a different texture and offset
//    for each update. The EGL surface wraps a texture that is copied to it.
class CompositionSurface : public WindowSurface {
 public:
  CompositionSurface(EGLDisplay display,
                     EGLContext context,
                     EGLSurface surface,
                     Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain,
                     size_t width,
                     size_t height);

  CompositionSurface(
      EGLDisplay display,
      EGLContext context,
      EGLSurface surface,
      Microsoft::WRL::ComPtr<ID3D11Texture2D> texture,
      Microsoft::WRL::ComPtr<IDCompositionSurface> composition_surface,
      size_t width,
      size_t height);

  // |Surface|
  bool Destroy() override;

  // Presents the swapchain, or updates the DirectComposition surface. The first
  // present of a swapchain blocks until the GPU is done, as it would be empty
  // if it was displayed earlier.
  //
  // |Surface|
  bool SwapBuffers() const override;

  // |WindowSurface|
  bool SetVSyncEnabled(bool enabled) override;

  // |WindowSurface|
  bool vsync_enabled() const override;

  // The content to display. Null if the surface was destroyed.
  IUnknown* content() const;

  // The swapchain that backs this surface, if any.
  IDXGISwapChain1* swap_chain() const { return swap_chain_.Get(); }

  // The texture that is copied to the DirectComposition surface, if any.
  ID3D11Texture2D* texture() const { return texture_.Get(); }

 private:
  bool UpdateCompositionSurface() const;

  Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain_;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
  Microsoft::WRL::ComPtr<IDCompositionSurface> composition_surface_;
  bool composition_vsync_enabled_ = true;

  mutable bool presented_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(CompositionSurface);
};

}  // namespace egl
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_
