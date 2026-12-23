// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_ENGINE_MODIFIER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_ENGINE_MODIFIER_H_

#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"

namespace flutter {
namespace windows_embedder {

class FlutterView;

// Test utility providing access to private Engine internals for deterministic
// unit testing.
class EngineModifier {
 public:
  explicit EngineModifier(Engine* engine) : engine_(engine) {}

  FlutterEngineProcTable& embedder_api() {
    return engine_->embedder_bridge_->proc_table();
  }

  void SetStartTime(uint64_t start_time_nanos) {
    engine_->vsync_scheduler_->SetStartTime(
        std::chrono::nanoseconds(start_time_nanos));
  }

  void SetFrameInterval(uint64_t frame_interval_nanos) {
    engine_->vsync_scheduler_->SetFrameIntervalOverride(
        std::chrono::nanoseconds(frame_interval_nanos));
  }

  void SetNextViewId(FlutterViewId view_id) {
    engine_->view_registry_->SetNextViewId(view_id);
  }

  void SetEGLManager(std::unique_ptr<egl::Manager> egl_manager) {
    engine_->egl_manager_ = std::move(egl_manager);
  }

  std::unique_ptr<egl::Manager> ReleaseEGLManager() {
    return std::move(engine_->egl_manager_);
  }

  void SetViewById(FlutterView* view, FlutterViewId view_id) {
    engine_->view_registry_->UnregisterViewIfPresent(view_id);
    if (view != nullptr) {
      engine_->view_registry_->RegisterView(view_id, view);
    }
  }

  void SetImplicitView(FlutterView* view) {
    SetViewById(view, kImplicitViewId);
  }

 private:
  Engine* engine_;

  FML_DISALLOW_COPY_AND_ASSIGN(EngineModifier);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_ENGINE_MODIFIER_H_
