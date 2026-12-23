// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <optional>
#include <string>

#include "flutter/impeller/renderer/backend/gles/gles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/graphics/compositor_opengl.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/view/win32_window.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

const impeller::ProcTableGLES::Resolver kEGLResolver =
    [](const char* name) -> void* {
  return reinterpret_cast<void*>(::eglGetProcAddress(name));
};

void ExpectFramebufferComplete(GLuint framebuffer) {
  impeller::ProcTableGLES gl{kEGLResolver};
  ASSERT_TRUE(gl.IsValid());

  gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  EXPECT_EQ(gl.CheckFramebufferStatus(GL_FRAMEBUFFER),
            static_cast<GLenum>(GL_FRAMEBUFFER_COMPLETE));
}

void ExpectNoGLError() {
  auto get_error =
      reinterpret_cast<PFNGLGETERRORPROC>(kEGLResolver("glGetError"));
  ASSERT_NE(get_error, nullptr);
  EXPECT_EQ(get_error(), static_cast<GLenum>(GL_NO_ERROR));
}

struct TestParams {
  const char* name;
  bool enable_impeller;
  std::optional<egl::D3DFeatureLevel> max_feature_level;
};

class CompositorOpenGLANGLEV2Test
    : public flutter::testing::WindowsTest,
      public ::testing::WithParamInterface<TestParams> {
 public:
  CompositorOpenGLANGLEV2Test() = default;
  ~CompositorOpenGLANGLEV2Test() override = default;

 protected:
  void TearDown() override {
    if (engine_ && engine_->egl_manager() &&
        engine_->egl_manager()->render_context()) {
      engine_->egl_manager()->render_context()->ClearCurrent();
    }
    view_.reset();
    engine_.reset();
    WindowsTest::TearDown();
  }

  Engine* engine() { return engine_.get(); }
  FlutterView* view() { return view_.get(); }

  void UseHeadlessEngine() {
    auto egl_manager = egl::Manager::Create(egl::GpuPreference::NoPreference,
                                            /*allow_inverted_surface=*/false,
                                            GetParam().max_feature_level);
    ASSERT_NE(egl_manager, nullptr);

    FlutterWindowsEngineBuilder builder{GetContext()};
    engine_ = builder.Build();
    EngineModifier modifier{engine_.get()};
    modifier.SetEGLManager(std::move(egl_manager));
  }

  void UseEngineWithView() {
    UseHeadlessEngine();

    auto window = std::make_unique<Win32Window>(engine_->windows_proc_table());
    ASSERT_TRUE(window->InitializeChild("FLUTTERVIEW", 320, 240));
    view_ = std::make_unique<FlutterView>(kImplicitViewId, engine_.get(),
                                          std::move(window));
    ASSERT_TRUE(view_->CreateRenderSurface());
  }

 private:
  std::unique_ptr<Engine> engine_;
  std::unique_ptr<FlutterView> view_;

  FML_DISALLOW_COPY_AND_ASSIGN(CompositorOpenGLANGLEV2Test);
};

}  // namespace

INSTANTIATE_TEST_SUITE_P(
    RendererAndFeatureLevel,
    CompositorOpenGLANGLEV2Test,
    ::testing::Values(
        TestParams{.name = "SkiaFeatureLevelDefault",
                   .enable_impeller = false,
                   .max_feature_level = std::nullopt},
        TestParams{.name = "ImpellerFeatureLevelDefault",
                   .enable_impeller = true,
                   .max_feature_level = std::nullopt},
        TestParams{.name = "SkiaFeatureLevel10_0",
                   .enable_impeller = false,
                   .max_feature_level = egl::D3DFeatureLevel{10, 0}},
        TestParams{.name = "ImpellerFeatureLevel10_0",
                   .enable_impeller = true,
                   .max_feature_level = egl::D3DFeatureLevel{10, 0}}),
    [](const ::testing::TestParamInfo<TestParams>& info) {
      return std::string(info.param.name);
    });

TEST_P(CompositorOpenGLANGLEV2Test, CreateBackingStore) {
  UseHeadlessEngine();

  CompositorOpenGL compositor{engine()->egl_manager(), kEGLResolver,
                              GetParam().enable_impeller};
  FlutterBackingStoreConfig config = {};
  config.size = {320, 240};
  FlutterBackingStore backing_store = {};

  ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_store));
  ExpectNoGLError();
  ExpectFramebufferComplete(backing_store.open_gl.framebuffer.name);
  ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
}

TEST_P(CompositorOpenGLANGLEV2Test, Present) {
  UseEngineWithView();

  CompositorOpenGL compositor{engine()->egl_manager(), kEGLResolver,
                              GetParam().enable_impeller};
  FlutterBackingStoreConfig config = {};
  config.size = {320, 240};
  FlutterBackingStore backing_store = {};

  ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_store));
  ExpectNoGLError();

  FlutterLayer layer = {};
  layer.type = kFlutterLayerContentTypeBackingStore;
  layer.backing_store = &backing_store;
  layer.size = {320, 240};
  const FlutterLayer* layer_ptr = &layer;

  EXPECT_TRUE(compositor.Present(view(), &layer_ptr, 1));
  ExpectNoGLError();

  ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
