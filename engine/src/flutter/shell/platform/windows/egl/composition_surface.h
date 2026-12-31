// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_

#include <EGL/egl.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/direct_composition_tree.h"
#include "flutter/shell/platform/windows/egl/window_surface.h"

namespace flutter {
namespace egl {

// A window surface that is displayed using a |DirectCompositionTree| owned by
// Flutter, instead of a swapchain that ANGLE creates for the HWND.
//
// The EGL surface wraps the back buffer of a composition swapchain. Direct3D 11
// rotates the buffers of flip model swapchains such that buffer 0 is always the
// current back buffer, so it only needs to be wrapped once.
class CompositionSurface : public WindowSurface {
 public:
  CompositionSurface(EGLDisplay display,
                     EGLContext context,
                     EGLSurface surface,
                     Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain,
                     std::shared_ptr<DirectCompositionTree> tree,
                     size_t width,
                     size_t height);

  // |Surface|
  bool Destroy() override;

  // Presents the swapchain. The first present also makes the swapchain the
  // tree's content, which replaces the content of any previous surface.
  //
  // |Surface|
  bool SwapBuffers() const override;

  // |WindowSurface|
  bool SetVSyncEnabled(bool enabled) override;

  // |WindowSurface|
  bool vsync_enabled() const override;

  // The swapchain that backs this surface. Null if the surface was destroyed.
  IDXGISwapChain1* swap_chain() const { return swap_chain_.Get(); }

 private:
  Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain_;
  std::shared_ptr<DirectCompositionTree> tree_;
  bool composition_vsync_enabled_ = true;

  // Whether |swap_chain_| is the tree's content.
  mutable bool attached_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(CompositionSurface);
};

}  // namespace egl
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_EGL_COMPOSITION_SURFACE_H_
