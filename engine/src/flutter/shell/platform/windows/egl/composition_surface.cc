// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/egl/composition_surface.h"

#include <utility>

#include "flutter/fml/logging.h"

namespace flutter {
namespace egl {

CompositionSurface::CompositionSurface(
    EGLDisplay display,
    EGLContext context,
    EGLSurface surface,
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain,
    std::shared_ptr<DirectCompositionTree> tree,
    size_t width,
    size_t height)
    : WindowSurface(display, context, surface, width, height),
      swap_chain_(std::move(swap_chain)),
      tree_(std::move(tree)) {}

bool CompositionSurface::Destroy() {
  if (!WindowSurface::Destroy()) {
    return false;
  }

  // If attached, the tree keeps the swapchain alive and on screen until its
  // content is replaced.
  swap_chain_.Reset();
  tree_.reset();
  return true;
}

bool CompositionSurface::SwapBuffers() const {
  if (!IsValid()) {
    return false;
  }

  HRESULT result = swap_chain_->Present(composition_vsync_enabled_ ? 1 : 0, 0);
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Presenting the composition swapchain failed: "
                   << std::hex << result;
    return false;
  }

  if (!attached_) {
    // Attach after presenting so that an empty swapchain is never displayed.
    if (!tree_->SetFlutterLayerContent(swap_chain_.Get()) || !tree_->Commit()) {
      return false;
    }
    attached_ = true;
  }

  return true;
}

bool CompositionSurface::SetVSyncEnabled(bool enabled) {
  // The swap interval is an argument to |IDXGISwapChain::Present|. ANGLE's
  // swap interval has no effect as ANGLE does not present this surface.
  composition_vsync_enabled_ = enabled;
  return true;
}

bool CompositionSurface::vsync_enabled() const {
  return composition_vsync_enabled_;
}

}  // namespace egl
}  // namespace flutter
