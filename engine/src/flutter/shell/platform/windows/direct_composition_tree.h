// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_

#include <d3d11.h>
#include <dcomp.h>
#include <windows.h>
#include <wrl/client.h>
#include <memory>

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
// This currently hosts a single Flutter layer:
//
//   HWND -> target -> root visual -> Flutter layer visual
//
// See: https://github.com/flutter/flutter/issues/31713
class DirectCompositionTree {
 public:
  // Creates a tree that is displayed by |hwnd|.
  //
  // Returns nullptr on failure.
  static std::unique_ptr<DirectCompositionTree> Create(ID3D11Device* device,
                                                       HWND hwnd);

  // Sets the content of the Flutter layer. Has no visible effect until
  // |Commit| is called.
  bool SetFlutterLayerContent(IUnknown* content);

  // Atomically applies all pending changes to the tree.
  bool Commit();

 private:
  DirectCompositionTree() = default;

  Microsoft::WRL::ComPtr<IDCompositionDevice> device_;
  Microsoft::WRL::ComPtr<IDCompositionTarget> target_;
  Microsoft::WRL::ComPtr<IDCompositionVisual> root_;
  Microsoft::WRL::ComPtr<IDCompositionVisual> flutter_layer_;

  FML_DISALLOW_COPY_AND_ASSIGN(DirectCompositionTree);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_DIRECT_COMPOSITION_TREE_H_
