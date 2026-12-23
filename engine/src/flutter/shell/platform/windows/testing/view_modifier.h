// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_VIEW_MODIFIER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_VIEW_MODIFIER_H_

#include <memory>
#include <utility>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/graphics/egl/window_surface.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"

namespace flutter {
namespace windows_embedder {

// Test utility providing access to private FlutterView internals for
// deterministic unit testing.
class ViewModifier {
 public:
  explicit ViewModifier(FlutterView* view) : view_(view) {}

  void SetSurface(std::unique_ptr<egl::WindowSurface> surface) {
    view_->render_surface_->SetSurfaceForTesting(std::move(surface));
  }

 private:
  FlutterView* view_;

  FML_DISALLOW_COPY_AND_ASSIGN(ViewModifier);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_VIEW_MODIFIER_H_
