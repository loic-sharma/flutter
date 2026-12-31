// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/direct_composition_tree.h"

#include <d3d11_1.h>
#include <dxgi.h>
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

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

D2D_RECT_F ToD2DRect(const FlutterRect& rect) {
  return {static_cast<float>(rect.left), static_cast<float>(rect.top),
          static_cast<float>(rect.right), static_cast<float>(rect.bottom)};
}

bool UpdateClip(IDCompositionRectangleClip* clip,
                const FlutterRoundedRect& rounded_rect) {
  const D2D_RECT_F rect = ToD2DRect(rounded_rect.rect);
  const FlutterSize& top_left = rounded_rect.upper_left_corner_radius;
  const FlutterSize& top_right = rounded_rect.upper_right_corner_radius;
  const FlutterSize& bottom_right = rounded_rect.lower_right_corner_radius;
  const FlutterSize& bottom_left = rounded_rect.lower_left_corner_radius;
  const HRESULT results[] = {
      clip->SetLeft(rect.left),
      clip->SetTop(rect.top),
      clip->SetRight(rect.right),
      clip->SetBottom(rect.bottom),
      clip->SetTopLeftRadiusX(static_cast<float>(top_left.width)),
      clip->SetTopLeftRadiusY(static_cast<float>(top_left.height)),
      clip->SetTopRightRadiusX(static_cast<float>(top_right.width)),
      clip->SetTopRightRadiusY(static_cast<float>(top_right.height)),
      clip->SetBottomRightRadiusX(static_cast<float>(bottom_right.width)),
      clip->SetBottomRightRadiusY(static_cast<float>(bottom_right.height)),
      clip->SetBottomLeftRadiusX(static_cast<float>(bottom_left.width)),
      clip->SetBottomLeftRadiusY(static_cast<float>(bottom_left.height)),
  };
  for (HRESULT result : results) {
    if (!Succeeded(result, "updating a rounded clip")) {
      return false;
    }
  }
  return true;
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

Microsoft::WRL::ComPtr<IDCompositionVisual>
DirectCompositionTree::AddPlatformView(int64_t id) {
  PlatformView view;
  if (!CreatePlatformView(&view)) {
    return nullptr;
  }
  view.in_use = true;
  Microsoft::WRL::ComPtr<IDCompositionVisual> content = view.content;

  std::scoped_lock lock(platform_views_mutex_);
  platform_views_.insert_or_assign(id, std::move(view));
  children_.clear();
  return content;
}

void DirectCompositionTree::RemovePlatformView(int64_t id) {
  std::scoped_lock lock(platform_views_mutex_);
  auto view = platform_views_.find(id);
  if (view != platform_views_.end()) {
    // Frames that are in flight can still include the platform view, so it is
    // destroyed by the first frame that doesn't.
    view->second.in_use = false;
  }
}

bool DirectCompositionTree::SetLayers(const std::vector<Layer>& layers) {
  std::scoped_lock lock(platform_views_mutex_);
  std::vector<IDCompositionVisual*> children;
  std::set<int64_t> visible_platform_views;

  size_t flutter_layer_count = 0;
  for (const Layer& layer : layers) {
    if (!layer.content) {
      PlatformView& view = platform_views_[layer.platform_view_id];
      if (!view.root) {
        if (!CreatePlatformView(&view)) {
          return false;
        }
        view.placeholder_width = 1;
      }
      if (!UpdatePlatformView(&view, layer)) {
        return false;
      }
      visible_platform_views.insert(layer.platform_view_id);
      children.push_back(view.root.Get());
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

  bool replace_children = children != children_;
  for (auto view = platform_views_.begin(); view != platform_views_.end();) {
    if (!view->second.in_use && !visible_platform_views.contains(view->first)) {
      view = platform_views_.erase(view);
      replace_children = true;
    } else {
      ++view;
    }
  }

  if (!replace_children) {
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

bool DirectCompositionTree::CreatePlatformView(PlatformView* view) {
  return Succeeded(device_->CreateVisual(&view->root),
                   "creating a platform view's root visual") &&
         Succeeded(device_->CreateVisual(&view->position),
                   "creating a platform view's position visual") &&
         Succeeded(device_->CreateVisual(&view->content),
                   "creating a platform view's content visual") &&
         Succeeded(
             view->position->AddVisual(view->content.Get(), FALSE, nullptr),
             "adding a platform view's content") &&
         Succeeded(view->root->AddVisual(view->position.Get(), FALSE, nullptr),
                   "adding a platform view's position visual");
}

bool DirectCompositionTree::RebuildMutators(PlatformView* view,
                                            const Layer& layer) {
  // A visual can only have one parent, so detach the position visual first.
  IDCompositionVisual* parent = view->mutators.empty()
                                    ? view->root.Get()
                                    : view->mutators.back().visual.Get();
  if (!Succeeded(parent->RemoveAllVisuals(), "detaching a platform view") ||
      !Succeeded(view->root->RemoveAllVisuals(), "removing the mutators")) {
    return false;
  }
  view->mutators.clear();

  parent = view->root.Get();
  for (const FlutterPlatformViewMutation& mutation : layer.mutations) {
    Mutator mutator = {.type = mutation.type};
    if (!Succeeded(device_->CreateVisual(&mutator.visual),
                   "creating a mutator visual") ||
        !Succeeded(parent->AddVisual(mutator.visual.Get(), FALSE, nullptr),
                   "adding a mutator visual")) {
      return false;
    }
    if (mutation.type == kFlutterPlatformViewMutationTypeClipRoundedRect &&
        (!Succeeded(device_->CreateRectangleClip(&mutator.clip),
                    "creating a clip") ||
         !Succeeded(mutator.visual->SetClip(mutator.clip.Get()),
                    "setting a clip"))) {
      return false;
    }
    if (mutation.type == kFlutterPlatformViewMutationTypeOpacity &&
        (!Succeeded(device_->CreateEffectGroup(&mutator.effect),
                    "creating an effect") ||
         !Succeeded(mutator.visual->SetEffect(mutator.effect.Get()),
                    "setting an effect"))) {
      return false;
    }
    parent = mutator.visual.Get();
    view->mutators.push_back(std::move(mutator));
  }
  return Succeeded(parent->AddVisual(view->position.Get(), FALSE, nullptr),
                   "attaching a platform view");
}

bool DirectCompositionTree::UpdatePlatformView(PlatformView* view,
                                               const Layer& layer) {
  if (view->placeholder_width > 0 && !UpdatePlaceholder(view, layer)) {
    return false;
  }

  const bool same_mutators = std::equal(
      view->mutators.begin(), view->mutators.end(), layer.mutations.begin(),
      layer.mutations.end(), [](const Mutator& mutator, const auto& mutation) {
        return mutator.type == mutation.type;
      });
  if (!same_mutators && !RebuildMutators(view, layer)) {
    return false;
  }

  for (size_t i = 0; i < layer.mutations.size(); ++i) {
    const FlutterPlatformViewMutation& mutation = layer.mutations[i];
    const Mutator& mutator = view->mutators[i];
    bool success = true;
    switch (mutation.type) {
      case kFlutterPlatformViewMutationTypeOpacity:
        success = Succeeded(
            mutator.effect->SetOpacity(static_cast<float>(mutation.opacity)),
            "setting the opacity");
        break;
      case kFlutterPlatformViewMutationTypeClipRect:
        success = Succeeded(
            mutator.visual->SetClip(ToD2DRect(mutation.clip_rect)), "clipping");
        break;
      case kFlutterPlatformViewMutationTypeClipRoundedRect:
        success = UpdateClip(mutator.clip.Get(), mutation.clip_rounded_rect);
        break;
      case kFlutterPlatformViewMutationTypeTransformation: {
        // Perspective is not supported.
        const FlutterTransformation& transform = mutation.transformation;
        success = Succeeded(mutator.visual->SetTransform(D2D_MATRIX_3X2_F{
                                static_cast<float>(transform.scaleX),
                                static_cast<float>(transform.skewY),
                                static_cast<float>(transform.skewX),
                                static_cast<float>(transform.scaleY),
                                static_cast<float>(transform.transX),
                                static_cast<float>(transform.transY)}),
                            "transforming");
        break;
      }
    }
    if (!success) {
      return false;
    }
  }

  // The content is in physical pixels, but the mutations expect logical pixels.
  const bool has_mutations = !layer.mutations.empty();
  const float scale = has_mutations ? 1.0f / layer.scale : 1.0f;
  return Succeeded(view->position->SetTransform(D2D_MATRIX_3X2_F{
                       scale, 0, 0, scale, has_mutations ? 0 : layer.x,
                       has_mutations ? 0 : layer.y}),
                   "positioning a platform view");
}

bool DirectCompositionTree::UpdatePlaceholder(PlatformView* view,
                                              const Layer& layer) {
  const UINT width = static_cast<UINT>(std::max(1.0f, std::round(layer.width)));
  const UINT height =
      static_cast<UINT>(std::max(1.0f, std::round(layer.height)));
  if (view->placeholder_width == width && view->placeholder_height == height) {
    return true;
  }

  auto surface = CreateSurface(width, height);
  if (!surface ||
      !FillSurface(surface.Get(), width, height, kPlatformViewColor) ||
      !Succeeded(view->content->SetContent(surface.Get()),
                 "setting a platform view's content")) {
    return false;
  }
  view->placeholder_width = width;
  view->placeholder_height = height;
  return true;
}

bool DirectCompositionTree::Commit() {
  return Succeeded(device_->Commit(), "commit");
}

}  // namespace flutter
