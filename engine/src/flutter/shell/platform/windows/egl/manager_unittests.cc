// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/egl/manager.h"

#include "flutter/shell/platform/windows/egl/context.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

// Whether ANGLE can create an OpenGL ES context of |client_version| on
// |manager|'s display.
bool CanCreateGLESContext(const egl::Manager& manager, EGLint client_version) {
  const EGLint attributes[] = {EGL_CONTEXT_CLIENT_VERSION, client_version,
                               EGL_NONE};
  EGLContext context = ::eglCreateContext(
      manager.egl_display(), manager.egl_config(), EGL_NO_CONTEXT, attributes);
  if (context == EGL_NO_CONTEXT) {
    ::eglGetError();  // Clear the error.
    return false;
  }
  ::eglDestroyContext(manager.egl_display(), context);
  return true;
}

}  // namespace

TEST(EGLManagerTest, FeatureLevel10CapLimitsToOpenGLES2) {
  // Create an uncapped manager first to verify this machine supports OpenGL ES
  // 3.0; otherwise the cap has nothing to limit and the test proves nothing.
  auto uncapped = egl::Manager::Create(egl::GpuPreference::NoPreference,
                                       /*allow_inverted_surface=*/false);
  ASSERT_NE(uncapped, nullptr);
  if (!CanCreateGLESContext(*uncapped, 3)) {
    GTEST_SKIP() << "This machine only supports OpenGL ES 2.0.";
  }

  auto capped = egl::Manager::Create(egl::GpuPreference::NoPreference,
                                     /*allow_inverted_surface=*/false,
                                     egl::D3DFeatureLevel{10, 0});
  ASSERT_NE(capped, nullptr);
  EXPECT_TRUE(CanCreateGLESContext(*capped, 2));
  EXPECT_FALSE(CanCreateGLESContext(*capped, 3));
}

TEST(EGLManagerTest, ContextDestructorHandlesPartialInvalidHandles) {
  {
    egl::Context both_invalid(EGL_NO_DISPLAY, EGL_NO_CONTEXT);
    EXPECT_EQ(both_invalid.GetHandle(), EGL_NO_CONTEXT);
  }
  {
    egl::Context no_display(EGL_NO_DISPLAY,
                            reinterpret_cast<EGLContext>(0x1234));
    EXPECT_EQ(no_display.GetHandle(), reinterpret_cast<EGLContext>(0x1234));
  }
  {
    egl::Context no_context(reinterpret_cast<EGLDisplay>(0x1234),
                            EGL_NO_CONTEXT);
    EXPECT_EQ(no_context.GetHandle(), EGL_NO_CONTEXT);
  }
}

TEST(EGLManagerTest, ContextMakeCurrentAndClearCurrent) {
  auto manager = egl::Manager::Create(egl::GpuPreference::NoPreference,
                                      /*allow_inverted_surface=*/false);
  ASSERT_NE(manager, nullptr);
  ASSERT_NE(manager->render_context(), nullptr);
  ASSERT_NE(manager->resource_context(), nullptr);

  EXPECT_TRUE(manager->render_context()->MakeCurrent());
  EXPECT_TRUE(manager->render_context()->IsCurrent());
  EXPECT_TRUE(manager->HasContextCurrent());

  EXPECT_TRUE(manager->render_context()->ClearCurrent());
  EXPECT_FALSE(manager->render_context()->IsCurrent());
  EXPECT_FALSE(manager->HasContextCurrent());
}

}  // namespace testing
}  // namespace flutter
