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
    size_t width,
    size_t height)
    : WindowSurface(display, context, surface, width, height),
      swap_chain_(std::move(swap_chain)) {}

CompositionSurface::CompositionSurface(
    EGLDisplay display,
    EGLContext context,
    EGLSurface surface,
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture,
    Microsoft::WRL::ComPtr<IDCompositionSurface> composition_surface,
    size_t width,
    size_t height)
    : WindowSurface(display, context, surface, width, height),
      texture_(std::move(texture)),
      composition_surface_(std::move(composition_surface)) {}

bool CompositionSurface::Destroy() {
  if (!WindowSurface::Destroy()) {
    return false;
  }

  // If displayed, the tree keeps the content alive until it is replaced.
  swap_chain_.Reset();
  texture_.Reset();
  composition_surface_.Reset();
  return true;
}

bool CompositionSurface::SwapBuffers() const {
  if (!IsValid()) {
    return false;
  }

  if (composition_surface_) {
    return UpdateCompositionSurface();
  }

  HRESULT result = swap_chain_->Present(composition_vsync_enabled_ ? 1 : 0, 0);
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Presenting the composition swapchain failed: "
                   << std::hex << result;
    return false;
  }

  if (!presented_) {
    // |Present| only queues the frame. If the tree is committed before the GPU
    // finishes, DWM can compose the new swapchain while it is still empty.
    // Every resize creates a swapchain, so the window would flash while it is
    // being resized.
    //
    // If the wait fails, display the swapchain anyway. A flash is better than
    // stale content.
    WaitForGpu(swap_chain_.Get());
    presented_ = true;
  }

  return true;
}

bool CompositionSurface::UpdateCompositionSurface() const {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> target;
  POINT offset = {};
  HRESULT result = composition_surface_->BeginDraw(
      /*updateRect=*/nullptr, IID_PPV_ARGS(&target), &offset);
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Beginning to update the composition surface failed: "
                   << std::hex << result;
    return false;
  }

  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  texture_->GetDevice(&device);
  device->GetImmediateContext(&context);
  context->CopySubresourceRegion(target.Get(), 0, offset.x, offset.y, 0,
                                 texture_.Get(), 0, nullptr);

  result = composition_surface_->EndDraw();
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Updating the composition surface failed: " << std::hex
                   << result;
    return false;
  }
  return true;
}

IUnknown* CompositionSurface::content() const {
  if (composition_surface_) {
    return composition_surface_.Get();
  }
  return swap_chain_.Get();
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
