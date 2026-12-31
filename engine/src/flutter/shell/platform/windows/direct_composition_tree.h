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
#include <mutex>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"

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
//                                 -> platform view root -> mutators -> content
//                                 -> Flutter layer visual
//                                 -> ...
//
// Platform views that weren't added by |AddPlatformView| are displayed as a
// solid color.
//
// The tree is used by the raster thread, except where noted otherwise.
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

    // The platform view's size before mutations.
    float width = 0;
    float height = 0;

    // The platform view's position. Only used if there are no mutations.
    float x = 0;
    float y = 0;

    // The mutations to apply, starting with the outermost. They convert from
    // logical to physical pixels, so |scale| is the device pixel ratio.
    std::vector<FlutterPlatformViewMutation> mutations;
    float scale = 1;
  };

  // The color that is displayed in place of unknown platform views.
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

  // Adds a platform view and returns the visual that displays it. It is only
  // displayed by frames whose layers include it. Can be called on any thread.
  //
  // Returns nullptr on failure.
  Microsoft::WRL::ComPtr<IDCompositionVisual> AddPlatformView(int64_t id);

  // Removes a platform view once a frame no longer includes it. Can be called
  // on any thread.
  void RemovePlatformView(int64_t id);

  // Replaces the tree's layers, ordered from bottom to top. Has no visible
  // effect until |Commit| is called.
  bool SetLayers(const std::vector<Layer>& layers);

  // Atomically applies all pending changes to the tree, including updates to
  // surfaces from |CreateSurface|.
  bool Commit();

 private:
  // A visual that applies one mutation to its descendants.
  struct Mutator {
    FlutterPlatformViewMutationType type;
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
    // Only set for rounded rectangles.
    Microsoft::WRL::ComPtr<IDCompositionRectangleClip> clip;
    // Only set for opacity.
    Microsoft::WRL::ComPtr<IDCompositionEffectGroup> effect;
  };

  // root -> mutators, outermost first -> position -> content.
  struct PlatformView {
    Microsoft::WRL::ComPtr<IDCompositionVisual> root;
    std::vector<Mutator> mutators;
    Microsoft::WRL::ComPtr<IDCompositionVisual> position;
    Microsoft::WRL::ComPtr<IDCompositionVisual> content;

    // Whether this was added by |AddPlatformView| and not yet removed.
    bool in_use = false;

    // The size of the solid color. Zero if the platform view has other content.
    UINT placeholder_width = 0;
    UINT placeholder_height = 0;
  };

  struct FlutterLayer {
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual;
    Microsoft::WRL::ComPtr<IUnknown> content;
  };

  DirectCompositionTree() = default;

  // Creates a platform view's visuals. Returns false on failure.
  bool CreatePlatformView(PlatformView* view);

  // Updates a platform view's visuals to match |layer|.
  bool UpdatePlatformView(PlatformView* view, const Layer& layer);

  // Replaces a platform view's mutator visuals.
  bool RebuildMutators(PlatformView* view, const Layer& layer);

  bool UpdatePlaceholder(PlatformView* view, const Layer& layer);

  ContentType content_type_ = ContentType::kSwapChain;
  Microsoft::WRL::ComPtr<IDCompositionDevice> device_;
  Microsoft::WRL::ComPtr<IDCompositionTarget> target_;
  Microsoft::WRL::ComPtr<IDCompositionVisual> root_;

  // The Flutter layers from bottom to top. Entries are kept if a frame has
  // fewer layers, as layers tend to come and go while scrolling.
  std::vector<FlutterLayer> flutter_layers_;

  // Guards the members below.
  std::mutex platform_views_mutex_;
  std::map<int64_t, PlatformView> platform_views_;

  // The root visual's children from bottom to top. Cleared if a child may have
  // been destroyed, which forces the children to be replaced.
  std::vector<IDCompositionVisual*> children_;

  FML_DISALLOW_COPY_AND_ASSIGN(DirectCompositionTree);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_
