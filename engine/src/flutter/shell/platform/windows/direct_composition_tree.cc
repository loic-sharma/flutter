// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/direct_composition_tree.h"

#include <d3d11_1.h>
#include <dxgi.h>
#include <algorithm>
#include <cmath>

#include "flutter/fml/logging.h"

namespace flutter {

namespace {

bool Succeeded(HRESULT result, const char* operation) {
  if (FAILED(result)) {
    FML_LOG(ERROR) << "DirectComposition: " << operation
                   << " failed: " << std::hex << result;
    return false;
  }
  return true;
}

// Fills |surface| with a color.
bool FillSurface(IDCompositionSurface* surface,
                 UINT width,
                 UINT height,
                 const float (&color)[4]) {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  POINT offset = {};
  if (!Succeeded(surface->BeginDraw(nullptr, IID_PPV_ARGS(&texture), &offset),
                 "beginning to draw a platform view")) {
    return false;
  }

  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
  texture->GetDevice(&device);
  device->GetImmediateContext(&context);
  bool success =
      Succeeded(context.As(&context1), "querying the context") &&
      Succeeded(device->CreateRenderTargetView(texture.Get(), nullptr, &target),
                "creating a platform view's render target");
  if (success) {
    // The texture can be shared with other surfaces, so only clear our part.
    const D3D11_RECT rect = {offset.x, offset.y,
                             offset.x + static_cast<LONG>(width),
                             offset.y + static_cast<LONG>(height)};
    context1->ClearView(target.Get(), color, &rect, 1);
  }
  return Succeeded(surface->EndDraw(), "drawing a platform view") && success;
}

}  // namespace

std::unique_ptr<DirectCompositionTree> DirectCompositionTree::Create(
    ID3D11Device* device,
    HWND hwnd,
    ContentType content_type) {
  Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
  if (!Succeeded(device->QueryInterface(IID_PPV_ARGS(&dxgi_device)),
                 "querying the DXGI device")) {
    return nullptr;
  }

  std::unique_ptr<DirectCompositionTree> tree(new DirectCompositionTree());
  tree->content_type_ = content_type;
  if (!Succeeded(::DCompositionCreateDevice(dxgi_device.Get(),
                                            IID_PPV_ARGS(&tree->device_)),
                 "creating the device")) {
    return nullptr;
  }

  // Not topmost: the tree is displayed below the window's child windows.
  if (!Succeeded(tree->device_->CreateTargetForHwnd(hwnd, /*topmost=*/FALSE,
                                                    &tree->target_),
                 "creating the target") ||
      !Succeeded(tree->device_->CreateVisual(&tree->root_),
                 "creating the root visual") ||
      !Succeeded(tree->target_->SetRoot(tree->root_.Get()),
                 "setting the root visual")) {
    return nullptr;
  }

  return tree;
}

Microsoft::WRL::ComPtr<IDCompositionSurface>
DirectCompositionTree::CreateSurface(UINT width, UINT height) {
  Microsoft::WRL::ComPtr<IDCompositionSurface> surface;
  if (!Succeeded(
          device_->CreateSurface(width, height, DXGI_FORMAT_B8G8R8A8_UNORM,
                                 DXGI_ALPHA_MODE_PREMULTIPLIED, &surface),
          "creating a surface")) {
    return nullptr;
  }
  return surface;
}

bool DirectCompositionTree::SetLayers(const std::vector<Layer>& layers) {
  std::vector<IDCompositionVisual*> children;
  std::map<int64_t, PlatformView> removed_platform_views;
  removed_platform_views.swap(platform_views_);

  size_t flutter_layer_count = 0;
  for (const Layer& layer : layers) {
    if (!layer.content) {
      auto node = removed_platform_views.extract(layer.platform_view_id);
      if (node) {
        platform_views_.insert(std::move(node));
      }
      if (!UpdatePlatformView(layer)) {
        return false;
      }
      children.push_back(platform_views_[layer.platform_view_id].clip.Get());
      continue;
    }

    if (flutter_layer_count == flutter_layers_.size()) {
      FlutterLayer flutter_layer;
      if (!Succeeded(device_->CreateVisual(&flutter_layer.visual),
                     "creating a Flutter layer visual")) {
        return false;
      }
      flutter_layers_.push_back(std::move(flutter_layer));
    }
    FlutterLayer& flutter_layer = flutter_layers_[flutter_layer_count++];
    if (flutter_layer.content != layer.content) {
      if (!Succeeded(flutter_layer.visual->SetContent(layer.content.Get()),
                     "setting a Flutter layer's content")) {
        return false;
      }
      flutter_layer.content = layer.content;
    }
    children.push_back(flutter_layer.visual.Get());
  }

  if (children == children_) {
    return true;
  }

  // Nothing is displayed until the next commit, so replacing all children does
  // not flicker.
  children_.clear();
  if (!Succeeded(root_->RemoveAllVisuals(), "removing the visuals")) {
    return false;
  }
  IDCompositionVisual* below = nullptr;
  for (IDCompositionVisual* child : children) {
    // With no reference visual, FALSE inserts above all other children. There
    // are none when the first child is added.
    if (!Succeeded(root_->AddVisual(child, /*insertAbove=*/below != nullptr,
                                    /*referenceVisual=*/below),
                   "adding a visual")) {
      return false;
    }
    below = child;
  }
  children_ = std::move(children);
  return true;
}

bool DirectCompositionTree::UpdatePlatformView(const Layer& layer) {
  PlatformView& view = platform_views_[layer.platform_view_id];
  if (!view.clip) {
    if (!Succeeded(device_->CreateVisual(&view.visual),
                   "creating a platform view visual") ||
        !Succeeded(device_->CreateVisual(&view.clip),
                   "creating a clip visual") ||
        !Succeeded(view.clip->AddVisual(view.visual.Get(), FALSE, nullptr),
                   "adding a platform view visual")) {
      view = {};
      return false;
    }
  }

  const UINT width = static_cast<UINT>(
      std::max(1.0f, std::round(layer.bounds.right - layer.bounds.left)));
  const UINT height = static_cast<UINT>(
      std::max(1.0f, std::round(layer.bounds.bottom - layer.bounds.top)));
  if (view.width != width || view.height != height) {
    auto surface = CreateSurface(width, height);
    if (!surface ||
        !FillSurface(surface.Get(), width, height, kPlatformViewColor) ||
        !Succeeded(view.visual->SetContent(surface.Get()),
                   "setting a platform view's content")) {
      return false;
    }
    view.width = width;
    view.height = height;
  }

  // The clip visual is not offset, so its clip is relative to the root visual.
  return Succeeded(view.clip->SetClip(layer.clip), "clipping") &&
         Succeeded(view.visual->SetOffsetX(layer.bounds.left), "moving") &&
         Succeeded(view.visual->SetOffsetY(layer.bounds.top), "moving");
}

bool DirectCompositionTree::Commit() {
  return Succeeded(device_->Commit(), "commit");
}

}  // namespace flutter
