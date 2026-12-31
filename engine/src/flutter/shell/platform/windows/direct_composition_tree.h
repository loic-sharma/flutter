// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_

#include <d3d11.h>
#include <dcomp.h>
#include <windows.h>
#include <wrl/client.h>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "flutter/fml/macros.h"

namespace flutter {

// The DirectComposition visual tree that displays a Flutter view.
//
// This is independent of how content is rendered: a layer's content is any
// object that |IDCompositionVisual::SetContent| accepts.
//
// The tree outlives the content it displays. In particular, it is kept when the
// view is resized, as an HWND can only have one composition target per z-order
// position, and so that the previous content remains on screen until its
// replacement is committed.
//
// Flutter layers and platform views are sibling visuals:
//
//   HWND -> target -> root visual -> Flutter layer visual
//                                 -> clip visual -> platform view visual
//                                 -> Flutter layer visual
//                                 -> ...
//
// Platform views are not implemented yet. They are displayed as a solid color.
//
// See: https://github.com/flutter/flutter/issues/31713
class DirectCompositionTree {
 public:
  // The kind of object that Flutter layers are drawn to.
  enum class ContentType {
    // Swapchains. Presenting one is not synchronized with |Commit|.
    kSwapChain,
    // DirectComposition surfaces. Their updates are applied by |Commit|,
    // together with all other changes to the tree.
    kSurface,
  };

  // A child of the root visual. All units are physical pixels relative to the
  // view's top left corner.
  struct Layer {
    // The Flutter layer's content. Null if this is a platform view.
    Microsoft::WRL::ComPtr<IUnknown> content;

    // The remaining fields are only used by platform views.
    int64_t platform_view_id = 0;
    D2D_RECT_F bounds = {};
    D2D_RECT_F clip = {};
  };

  // The color that is displayed in place of platform views.
  static constexpr float kPlatformViewColor[4] = {1.0f, 0.0f, 1.0f, 1.0f};

  // Creates a tree that is displayed by |hwnd|.
  //
  // Returns nullptr on failure.
  static std::unique_ptr<DirectCompositionTree> Create(
      ID3D11Device* device,
      HWND hwnd,
      ContentType content_type = ContentType::kSwapChain);

  ContentType content_type() const { return content_type_; }

  // Creates a surface that can be used as a Flutter layer's content.
  //
  // Returns nullptr on failure.
  Microsoft::WRL::ComPtr<IDCompositionSurface> CreateSurface(UINT width,
                                                             UINT height);

  // Replaces the tree's layers, ordered from bottom to top. Has no visible
  // effect until |Commit| is called.
  bool SetLayers(const std::vector<Layer>& layers);

  // Atomically applies all pending changes to the tree, including updates to
  // surfaces from |CreateSurface|.
  bool Commit();

 private:
  struct PlatformView {
    Microsoft::WRL::ComPtr<IDCompositionVisual> clip;
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
    UINT width = 0;
    UINT height = 0;
  };

  struct FlutterLayer {
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
    Microsoft::WRL::ComPtr<IUnknown> content;
  };

  DirectCompositionTree() = default;

  // Updates a platform view's visuals, and creates them if necessary.
  bool UpdatePlatformView(const Layer& layer);

  ContentType content_type_ = ContentType::kSwapChain;
  Microsoft::WRL::ComPtr<IDCompositionDevice> device_;
  Microsoft::WRL::ComPtr<IDCompositionTarget> target_;
  Microsoft::WRL::ComPtr<IDCompositionVisual> root_;

  // The Flutter layers from bottom to top. Entries are kept if a frame has
  // fewer layers, as layers tend to come and go while scrolling.
  std::vector<FlutterLayer> flutter_layers_;
  std::map<int64_t, PlatformView> platform_views_;

  // The root visual's children from bottom to top.
  std::vector<IDCompositionVisual*> children_;

  FML_DISALLOW_COPY_AND_ASSIGN(DirectCompositionTree);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_
