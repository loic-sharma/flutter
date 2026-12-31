// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/egl/composition_surface.h"

#include <wrl/wrappers/corewrappers.h>
#include <utility>

#include "flutter/fml/logging.h"

namespace flutter {
namespace egl {

namespace {

// The longest to wait for the GPU before displaying a swapchain. This is only a
// safeguard against a hung GPU.
constexpr DWORD kGpuTimeoutMilliseconds = 1000;

// Blocks until the GPU has finished all work submitted to the swapchain's
// device, including presents.
bool WaitForGpu(IDXGISwapChain1* swap_chain) {
  Microsoft::WRL::ComPtr<IDXGIDevice2> device;
  HRESULT result = swap_chain->GetDevice(IID_PPV_ARGS(&device));
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Getting the composition swapchain's device failed: "
                   << std::hex << result;
    return false;
  }

  Microsoft::WRL::Wrappers::Event event(::CreateEvent(
      nullptr, /*bManualReset=*/FALSE, /*bInitialState=*/FALSE, nullptr));
  if (!event.IsValid()) {
    FML_LOG(ERROR) << "Creating the GPU event failed: " << ::GetLastError();
    return false;
  }

  // This also flushes the device's pending commands.
  result = device->EnqueueSetEvent(event.Get());
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Enqueuing the GPU event failed: " << std::hex << result;
    return false;
  }

  if (::WaitForSingleObject(event.Get(), kGpuTimeoutMilliseconds) !=
      WAIT_OBJECT_0) {
    FML_LOG(ERROR) << "Waiting for the GPU failed.";
    return false;
  }
  return true;
}

}  // namespace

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
    // Attach after the first frame is ready so that an empty swapchain is never
    // displayed. |Present| only queues the frame. If the tree is committed
    // before the GPU finishes, DWM can compose the new swapchain while it is
    // still empty. Every resize creates a swapchain, so the window would flash
    // while it is being resized.
    //
    // If the wait fails, display the swapchain anyway. A flash is better than
    // stale content.
    WaitForGpu(swap_chain_.Get());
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
