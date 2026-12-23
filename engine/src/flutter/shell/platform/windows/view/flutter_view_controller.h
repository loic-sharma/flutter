// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_CONTROLLER_H_

#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"

namespace flutter {
namespace windows_embedder {

// Controller for a FlutterView and optionally the owning Engine.
class FlutterViewController {
 public:
  FlutterViewController(std::unique_ptr<Engine> engine,
                        std::unique_ptr<FlutterView> view);
  virtual ~FlutterViewController();

  // Returns the Engine associated with the controlled view, whether owned or
  // borrowed.
  Engine* engine() const {
    return engine_ ? engine_.get() : (view_ ? view_->GetEngine() : nullptr);
  }

  FlutterView* view() const { return view_.get(); }

  // Forwards top-level window messages to registered WindowProc delegates
  // (including LifecycleManager and DisplayManager).
  bool HandleTopLevelWindowProc(HWND hwnd,
                                UINT message,
                                WPARAM wparam,
                                LPARAM lparam,
                                LRESULT* result);

  // Destroys the controlled view (removing it from a running engine if needed)
  // and then destroys the owned engine, if any.
  void Destroy();

 private:
  std::unique_ptr<Engine> engine_;
  std::unique_ptr<FlutterView> view_;

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterViewController);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_CONTROLLER_H_
