// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/direct_composition_tree.h"

#include <dxgi.h>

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

}  // namespace

std::unique_ptr<DirectCompositionTree> DirectCompositionTree::Create(
    ID3D11Device* device,
    HWND hwnd) {
  Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
  if (!Succeeded(device->QueryInterface(IID_PPV_ARGS(&dxgi_device)),
                 "querying the DXGI device")) {
    return nullptr;
  }

  std::unique_ptr<DirectCompositionTree> tree(new DirectCompositionTree());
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
      !Succeeded(tree->device_->CreateVisual(&tree->flutter_layer_),
                 "creating the Flutter layer visual") ||
      !Succeeded(tree->root_->AddVisual(tree->flutter_layer_.Get(),
                                        /*insertAbove=*/TRUE,
                                        /*referenceVisual=*/nullptr),
                 "adding the Flutter layer visual") ||
      !Succeeded(tree->target_->SetRoot(tree->root_.Get()),
                 "setting the root visual")) {
    return nullptr;
  }

  return tree;
}

bool DirectCompositionTree::SetFlutterLayerContent(IUnknown* content) {
  return Succeeded(flutter_layer_->SetContent(content), "setting the content");
}

bool DirectCompositionTree::Commit() {
  return Succeeded(device_->Commit(), "commit");
}

}  // namespace flutter
