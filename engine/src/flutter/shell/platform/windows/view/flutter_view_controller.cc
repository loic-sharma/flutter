// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/flutter_view_controller.h"

#include <utility>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

FlutterViewController::FlutterViewController(std::unique_ptr<Engine> engine,
                                             std::unique_ptr<FlutterView> view)
    : engine_(std::move(engine)), view_(std::move(view)) {}

FlutterViewController::~FlutterViewController() {
  Destroy();
}

bool FlutterViewController::HandleTopLevelWindowProc(HWND hwnd,
                                                     UINT message,
                                                     WPARAM wparam,
                                                     LPARAM lparam,
                                                     LRESULT* result) {
  Engine* target_engine = engine();
  if (!target_engine || !target_engine->window_proc_delegate_manager()) {
    return false;
  }
  std::optional<LRESULT> delegate_result =
      target_engine->window_proc_delegate_manager()->OnTopLevelWindowProc(
          hwnd, message, wparam, lparam);
  if (delegate_result.has_value()) {
    if (result != nullptr) {
      *result = *delegate_result;
    }
    return true;
  }
  return false;
}

void FlutterViewController::Destroy() {
  if (view_) {
    Engine* target_engine = view_->GetEngine();
    if (target_engine && target_engine->running()) {
      target_engine->RemoveView(view_->view_id());
    } else if (target_engine) {
      target_engine->view_registry()->UnregisterViewIfPresent(view_->view_id());
    }
    view_.reset();
  }
  engine_.reset();
}

}  // namespace windows_embedder
}  // namespace flutter
