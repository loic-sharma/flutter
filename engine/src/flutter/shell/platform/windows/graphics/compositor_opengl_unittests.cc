// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <string>
#include <vector>

#include "flutter/impeller/renderer/backend/gles/gles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/graphics/compositor_opengl.h"
#include "flutter/shell/platform/windows/testing/egl/mock_context.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_window_surface.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/view_modifier.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::AnyNumber;
using ::testing::Return;

void MockGetIntegerv(GLenum name, int* value) {
  if (name == GL_NUM_EXTENSIONS) {
    *value = 1;
  } else {
    *value = 0;
  }
}

const unsigned char* MockGetString(GLenum name) {
  switch (name) {
    case GL_VERSION:
    case GL_SHADING_LANGUAGE_VERSION:
      return reinterpret_cast<const unsigned char*>("3.0");
    default:
      return reinterpret_cast<const unsigned char*>("");
  }
}

const unsigned char* MockGetStringi(GLenum name, int index) {
  if (name == GL_EXTENSIONS) {
    return reinterpret_cast<const unsigned char*>("GL_ANGLE_framebuffer_blit");
  }
  return reinterpret_cast<const unsigned char*>("");
}

GLenum MockGetError() {
  return GL_NO_ERROR;
}

void MockGetIntegervWithMSAA(GLenum name, int* value) {
  if (name == GL_NUM_EXTENSIONS) {
    *value = 2;
  } else {
    *value = 0;
  }
}

const unsigned char* MockGetStringiWithMSAA(GLenum name, int index) {
  static constexpr const char* extensions[] = {
      "GL_ANGLE_framebuffer_blit", "GL_EXT_multisampled_render_to_texture"};
  if (name == GL_EXTENSIONS && index < 2) {
    return reinterpret_cast<const unsigned char*>(extensions[index]);
  }
  return reinterpret_cast<const unsigned char*>("");
}

void DoNothing() {}

const impeller::ProcTableGLES::Resolver kMockResolver = [](const char* name) {
  std::string function_name{name};
  if (function_name == "glGetString") {
    return reinterpret_cast<void*>(&MockGetString);
  } else if (function_name == "glGetStringi") {
    return reinterpret_cast<void*>(&MockGetStringi);
  } else if (function_name == "glGetIntegerv") {
    return reinterpret_cast<void*>(&MockGetIntegerv);
  } else if (function_name == "glGetError") {
    return reinterpret_cast<void*>(&MockGetError);
  }
  return reinterpret_cast<void*>(&DoNothing);
};

const impeller::ProcTableGLES::Resolver kMockResolverWithMSAA =
    [](const char* name) {
      std::string function_name{name};
      if (function_name == "glGetString") {
        return reinterpret_cast<void*>(&MockGetString);
      } else if (function_name == "glGetStringi") {
        return reinterpret_cast<void*>(&MockGetStringiWithMSAA);
      } else if (function_name == "glGetIntegerv") {
        return reinterpret_cast<void*>(&MockGetIntegervWithMSAA);
      } else if (function_name == "glGetError") {
        return reinterpret_cast<void*>(&MockGetError);
      }
      return reinterpret_cast<void*>(&DoNothing);
    };

class CompositorOpenGLV2Test : public flutter::testing::WindowsTest {
 public:
  CompositorOpenGLV2Test() = default;
  ~CompositorOpenGLV2Test() override = default;

 protected:
  Engine* engine() { return engine_.get(); }
  FlutterView* view() { return view_.get(); }
  egl::MockManager* egl_manager() { return egl_manager_; }
  egl::MockContext* render_context() { return render_context_.get(); }
  egl::MockWindowSurface* surface() { return surface_; }

  void UseHeadlessEngine() {
    auto egl_manager = std::make_unique<egl::MockManager>();
    egl_manager_ = egl_manager.get();
    render_context_ = std::make_unique<egl::MockContext>();

    ON_CALL(*egl_manager_, render_context())
        .WillByDefault(Return(render_context_.get()));
    ON_CALL(*egl_manager_, surface_origin_is_top_left())
        .WillByDefault(Return(false));
    ON_CALL(*render_context_, MakeCurrent()).WillByDefault(Return(true));
    ON_CALL(*render_context_, ClearCurrent()).WillByDefault(Return(true));
    EXPECT_CALL(*egl_manager_, render_context()).Times(AnyNumber());
    EXPECT_CALL(*egl_manager_, surface_origin_is_top_left()).Times(AnyNumber());
    EXPECT_CALL(*render_context_, MakeCurrent()).Times(AnyNumber());
    EXPECT_CALL(*render_context_, ClearCurrent()).Times(AnyNumber());

    FlutterWindowsEngineBuilder builder{GetContext()};
    engine_ = builder.Build();
    EngineModifier modifier{engine_.get()};
    modifier.SetEGLManager(std::move(egl_manager));
  }

  void UseEngineWithView() {
    UseHeadlessEngine();

    auto window = std::make_unique<MockWindow>(engine_->windows_proc_table());
    auto surface = std::make_unique<egl::MockWindowSurface>();
    surface_ = surface.get();

    EXPECT_CALL(*surface_, Destroy())
        .Times(AnyNumber())
        .WillRepeatedly(Return(true));
    EXPECT_CALL(*surface_, IsValid())
        .Times(AnyNumber())
        .WillRepeatedly(Return(true));

    view_ = std::make_unique<FlutterView>(kImplicitViewId, engine_.get(),
                                          std::move(window));
    ViewModifier view_modifier{view_.get()};
    view_modifier.SetSurface(std::move(surface));
  }

 private:
  std::unique_ptr<Engine> engine_;
  std::unique_ptr<FlutterView> view_;
  egl::MockManager* egl_manager_ = nullptr;
  std::unique_ptr<egl::MockContext> render_context_;
  egl::MockWindowSurface* surface_ = nullptr;

  FML_DISALLOW_COPY_AND_ASSIGN(CompositorOpenGLV2Test);
};

}  // namespace

TEST_F(CompositorOpenGLV2Test, CreateAndCollectBackingStore) {
  UseHeadlessEngine();

  CompositorOpenGL compositor{egl_manager(), kMockResolver,
                              /*enable_impeller=*/false};
  FlutterBackingStoreConfig config = {};
  config.size = {100, 100};
  FlutterBackingStore backing_store = {};

  EXPECT_TRUE(compositor.CreateBackingStore(config, &backing_store));
  EXPECT_EQ(backing_store.type, kFlutterBackingStoreTypeOpenGL);
  EXPECT_EQ(backing_store.open_gl.type, kFlutterOpenGLTargetTypeFramebuffer);
  EXPECT_TRUE(compositor.CollectBackingStore(&backing_store));
}

TEST_F(CompositorOpenGLV2Test, CreateAndCollectBackingStoreImpellerMSAA) {
  UseHeadlessEngine();

  CompositorOpenGL compositor{egl_manager(), kMockResolverWithMSAA,
                              /*enable_impeller=*/true};
  FlutterBackingStoreConfig config = {};
  config.size = {100, 100};
  FlutterBackingStore backing_store = {};

  EXPECT_TRUE(compositor.CreateBackingStore(config, &backing_store));
  EXPECT_EQ(backing_store.type, kFlutterBackingStoreTypeOpenGL);
  EXPECT_TRUE(compositor.CollectBackingStore(&backing_store));
}

TEST_F(CompositorOpenGLV2Test, Present) {
  UseEngineWithView();

  CompositorOpenGL compositor{egl_manager(), kMockResolver,
                              /*enable_impeller=*/false};
  FlutterBackingStoreConfig config = {};
  config.size = {100, 100};
  FlutterBackingStore backing_store = {};
  ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_store));

  FlutterLayer layer = {};
  layer.type = kFlutterLayerContentTypeBackingStore;
  layer.backing_store = &backing_store;
  layer.size = {100, 100};
  const FlutterLayer* layer_ptr = &layer;

  EXPECT_CALL(*surface(), MakeCurrent()).WillOnce(Return(true));
  EXPECT_CALL(*surface(), SwapBuffers()).WillOnce(Return(true));
  EXPECT_TRUE(compositor.Present(view(), &layer_ptr, 1));

  ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
}

TEST_F(CompositorOpenGLV2Test, PresentEmpty) {
  UseEngineWithView();

  CompositorOpenGL compositor{egl_manager(), kMockResolver,
                              /*enable_impeller=*/false};

  EXPECT_CALL(*surface(), MakeCurrent()).WillOnce(Return(true));
  EXPECT_CALL(*surface(), SwapBuffers()).WillOnce(Return(true));
  EXPECT_TRUE(compositor.Present(view(), nullptr, 0));
}

TEST_F(CompositorOpenGLV2Test, PresentFailsIfMakeCurrentFails) {
  UseEngineWithView();

  CompositorOpenGL compositor{egl_manager(), kMockResolver,
                              /*enable_impeller=*/false};

  EXPECT_CALL(*surface(), MakeCurrent()).WillOnce(Return(false));
  EXPECT_FALSE(compositor.Present(view(), nullptr, 0));
}

TEST_F(CompositorOpenGLV2Test, PresentFailsIfEmptyFrameRejected) {
  UseEngineWithView();

  CompositorOpenGL compositor{egl_manager(), kMockResolver,
                              /*enable_impeller=*/false};
  EXPECT_CALL(*surface(), IsValid()).WillRepeatedly(Return(false));
  EXPECT_FALSE(compositor.Present(view(), nullptr, 0));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
