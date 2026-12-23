// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_EGL_MOCK_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_EGL_MOCK_MANAGER_H_

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "gmock/gmock.h"

namespace flutter {
namespace windows_embedder {
namespace testing {
namespace egl {

/// Mock for the |Manager| base class.
class MockManager : public flutter::windows_embedder::egl::Manager {
 public:
  MockManager() = default;
  ~MockManager() override = default;

  MOCK_METHOD(std::unique_ptr<flutter::windows_embedder::egl::WindowSurface>,
              CreateWindowSurface,
              (HWND, size_t, size_t),
              (override));

  MOCK_METHOD(flutter::windows_embedder::egl::Context*,
              render_context,
              (),
              (const, override));
  MOCK_METHOD(flutter::windows_embedder::egl::Context*,
              resource_context,
              (),
              (const, override));
  MOCK_METHOD(bool, surface_origin_is_top_left, (), (const, override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockManager);
};

}  // namespace egl
}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_EGL_MOCK_MANAGER_H_
