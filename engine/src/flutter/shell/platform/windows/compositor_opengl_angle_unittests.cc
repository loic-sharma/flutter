// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <optional>
#include <vector>

#include "flutter/impeller/renderer/backend/gles/gles.h"
#include "flutter/shell/platform/windows/compositor_opengl.h"
#include "flutter/shell/platform/windows/egl/composition_surface.h"
#include "flutter/shell/platform/windows/egl/manager.h"
#include "flutter/shell/platform/windows/flutter_window.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/view_modifier.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

// Resolves OpenGL procedures through EGL, as the engine does.
const impeller::ProcTableGLES::Resolver kEGLResolver =
    [](const char* name) -> void* {
  return reinterpret_cast<void*>(::eglGetProcAddress(name));
};

// Verifies that |framebuffer| is complete on the current context.
void ExpectFramebufferComplete(GLuint framebuffer) {
  impeller::ProcTableGLES gl{kEGLResolver};
  ASSERT_TRUE(gl.IsValid());

  gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  EXPECT_EQ(gl.CheckFramebufferStatus(GL_FRAMEBUFFER),
            static_cast<GLenum>(GL_FRAMEBUFFER_COMPLETE));
}

// Verifies that no GL error is pending on the current context. GL reports
// failed calls this way rather than through return values.
void ExpectNoGLError() {
  auto get_error =
      reinterpret_cast<PFNGLGETERRORPROC>(kEGLResolver("glGetError"));
  ASSERT_NE(get_error, nullptr);
  EXPECT_EQ(get_error(), static_cast<GLenum>(GL_NO_ERROR));
}

constexpr uint32_t kOpaqueRed = 0xFFFF0000;
constexpr uint32_t kOpaqueGreen = 0xFF00FF00;

// Fills |framebuffer|'s first rows with |first| and the rest with |second|.
// Colors are ARGB.
void FillRows(GLuint framebuffer,
              GLsizei width,
              GLsizei height,
              GLsizei first_rows,
              uint32_t first,
              uint32_t second) {
  impeller::ProcTableGLES gl{kEGLResolver};
  ASSERT_TRUE(gl.IsValid());

  auto fill = [&](GLint y, GLsizei rows, uint32_t argb) {
    gl.Scissor(0, y, width, rows);
    gl.ClearColor(((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f,
                  (argb & 0xFF) / 255.0f, ((argb >> 24) & 0xFF) / 255.0f);
    gl.Clear(GL_COLOR_BUFFER_BIT);
  };

  gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  gl.Enable(GL_SCISSOR_TEST);
  fill(0, first_rows, first);
  fill(first_rows, height - first_rows, second);
  gl.Disable(GL_SCISSOR_TEST);
}

// Reads the most recently presented buffer of a composition swapchain. Pixels
// are ARGB and row 0 is the top of the screen.
std::vector<uint32_t> ReadPresentedPixels(ID3D11Device* device,
                                          IDXGISwapChain1* swap_chain,
                                          UINT* width,
                                          UINT* height) {
  // Presenting rotates the buffers, so the presented buffer is now the last.
  Microsoft::WRL::ComPtr<ID3D11Texture2D> presented;
  EXPECT_HRESULT_SUCCEEDED(swap_chain->GetBuffer(1, IID_PPV_ARGS(&presented)));
  if (!presented) {
    return {};
  }

  D3D11_TEXTURE2D_DESC desc = {};
  presented->GetDesc(&desc);
  *width = desc.Width;
  *height = desc.Height;

  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
  EXPECT_HRESULT_SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging));
  if (!staging) {
    return {};
  }

  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  device->GetImmediateContext(&context);
  context->CopyResource(staging.Get(), presented.Get());

  D3D11_MAPPED_SUBRESOURCE mapped = {};
  HRESULT result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  EXPECT_HRESULT_SUCCEEDED(result);
  if (FAILED(result)) {
    return {};
  }

  std::vector<uint32_t> pixels(desc.Width * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    memcpy(&pixels[y * desc.Width],
           static_cast<const uint8_t*>(mapped.pData) + y * mapped.RowPitch,
           desc.Width * sizeof(uint32_t));
  }
  context->Unmap(staging.Get(), 0);
  return pixels;
}

struct TestParams {
  // The test's name suffix.
  const char* name;
  // Whether the compositor is configured for Impeller rather than Skia.
  bool enable_impeller;
  // Caps the D3D11 feature level ANGLE may use. At 10_0 it only creates OpenGL
  // ES 2.0 contexts, like the GPUs where
  // https://github.com/flutter/flutter/issues/191978 left the window black.
  std::optional<egl::D3DFeatureLevel> max_feature_level;
};

// Tests the compositor against ANGLE, unlike CompositorOpenGLTest in
// compositor_opengl_unittests.cc, which uses mocked EGL and OpenGL.
class CompositorOpenGLANGLETest
    : public WindowsTest,
      public ::testing::WithParamInterface<TestParams> {
 public:
  CompositorOpenGLANGLETest() = default;
  virtual ~CompositorOpenGLANGLETest() = default;

 protected:
  void TearDown() override {
    // The compositor leaves the render context current on this thread.
    // Release it before the engine destroys it, or ANGLE crashes the next test
    // that reuses the display.
    if (engine_ && engine_->egl_manager() &&
        engine_->egl_manager()->render_context()) {
      engine_->egl_manager()->render_context()->ClearCurrent();
    }
    WindowsTest::TearDown();
  }

  FlutterWindowsEngine* engine() { return engine_.get(); }
  FlutterWindowsView* view() { return view_.get(); }

  void UseHeadlessEngine(bool direct_composition = false) {
    FlutterWindowsEngineBuilder builder{GetContext()};
    if (direct_composition) {
      builder.SetSwitches({"--enable-direct-composition"});
    }

    // Destroy the manager that the engine created before creating the test's.
    // Otherwise, the engine's display is never terminated and ANGLE reuses it
    // for later tests, even if they request different attributes.
    engine_ = builder.Build();
    EngineModifier modifier{engine_.get()};
    modifier.SetEGLManager(nullptr);

    // DirectComposition tests check orientation, so they use the same surface
    // origin as the engine does. They also always set a feature level, as this
    // gives them a different ANGLE display than the one that other test suites
    // use and may not have terminated.
    std::optional<egl::D3DFeatureLevel> max_feature_level =
        GetParam().max_feature_level;
    if (direct_composition && !max_feature_level.has_value()) {
      max_feature_level = egl::D3DFeatureLevel{11, 0};
    }
    auto egl_manager =
        egl::Manager::Create(egl::GpuPreference::NoPreference,
                             /*allow_inverted_surface=*/direct_composition &&
                                 GetParam().enable_impeller,
                             max_feature_level);
    EXPECT_NE(egl_manager, nullptr);
    modifier.SetEGLManager(std::move(egl_manager));
  }

  // Adds a view with a real window and surface to the engine.
  void UseEngineWithView(bool direct_composition = false) {
    UseHeadlessEngine(direct_composition);

    auto window = std::make_unique<FlutterWindow>(
        320, 240, engine_->display_manager(), engine_->windows_proc_table());
    view_ = std::make_unique<FlutterWindowsView>(kImplicitViewId, engine_.get(),
                                                 std::move(window), false,
                                                 BoxConstraints());
    view_->CreateRenderSurface();
  }

  // Presents a frame whose top quarter is red and the rest is green.
  void PresentRedAboveGreen(CompositorOpenGL& compositor,
                            size_t width,
                            size_t height) {
    FlutterBackingStoreConfig config = {};
    config.size = {static_cast<double>(width), static_cast<double>(height)};
    FlutterBackingStore backing_store = {};
    ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_store));

    // The engine renders so that framebuffer row 0 is the top of the frame if
    // the surface's origin is top-left, or the bottom of the frame otherwise.
    const GLuint framebuffer = backing_store.open_gl.framebuffer.name;
    const GLsizei red_rows = static_cast<GLsizei>(height / 4);
    if (engine_->egl_manager()->surface_origin_is_top_left()) {
      FillRows(framebuffer, width, height, red_rows, kOpaqueRed, kOpaqueGreen);
    } else {
      FillRows(framebuffer, width, height, height - red_rows, kOpaqueGreen,
               kOpaqueRed);
    }
    ExpectNoGLError();

    FlutterLayer layer = {};
    layer.type = kFlutterLayerContentTypeBackingStore;
    layer.backing_store = &backing_store;
    layer.size = {static_cast<double>(width), static_cast<double>(height)};
    const FlutterLayer* layer_ptr = &layer;
    EXPECT_TRUE(compositor.Present(view_.get(), &layer_ptr, 1));
    ExpectNoGLError();

    ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
  }

  // Verifies that the last frame from |PresentRedAboveGreen| is upright.
  void ExpectRedAboveGreen(size_t width, size_t height) {
    ASSERT_NE(ViewModifier{view_.get()}.composition_tree(), nullptr);
    auto surface = static_cast<egl::CompositionSurface*>(view_->surface());

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    ASSERT_TRUE(engine_->egl_manager()->GetDevice(&device));
    UINT actual_width = 0;
    UINT actual_height = 0;
    std::vector<uint32_t> pixels = ReadPresentedPixels(
        device.Get(), surface->swap_chain(), &actual_width, &actual_height);
    ASSERT_EQ(actual_width, width);
    ASSERT_EQ(actual_height, height);
    ASSERT_EQ(pixels.size(), width * height);

    size_t mismatches = 0;
    for (size_t y = 0; y < height; ++y) {
      const uint32_t expected = y < height / 4 ? kOpaqueRed : kOpaqueGreen;
      for (size_t x = 0; x < width; ++x) {
        mismatches += pixels[y * width + x] != expected;
      }
    }
    EXPECT_EQ(mismatches, 0u) << std::hex << "top-left: " << pixels.front()
                              << ", bottom-right: " << pixels.back();
  }

 private:
  std::unique_ptr<FlutterWindowsEngine> engine_;
  std::unique_ptr<FlutterWindowsView> view_;

  FML_DISALLOW_COPY_AND_ASSIGN(CompositorOpenGLANGLETest);
};

}  // namespace

INSTANTIATE_TEST_SUITE_P(
    RendererAndFeatureLevel,
    CompositorOpenGLANGLETest,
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

TEST_P(CompositorOpenGLANGLETest, CreateBackingStore) {
  UseHeadlessEngine();

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  FlutterBackingStoreConfig config = {};
  config.size = {320, 240};
  FlutterBackingStore backing_store = {};

  ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_store));
  ExpectNoGLError();
  ExpectFramebufferComplete(backing_store.open_gl.framebuffer.name);
  ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
}

TEST_P(CompositorOpenGLANGLETest, Present) {
  UseEngineWithView();

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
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

TEST_P(CompositorOpenGLANGLETest, DirectCompositionIsOffByDefault) {
  UseEngineWithView();

  EXPECT_FALSE(engine()->enable_direct_composition());
  EXPECT_EQ(ViewModifier{view()}.composition_tree(), nullptr);
}

// Presents several frames as each swapchain buffer must be drawn to through the
// one buffer that is wrapped by EGL.
TEST_P(CompositorOpenGLANGLETest, DirectCompositionPresentsUpright) {
  UseEngineWithView(/*direct_composition=*/true);
  const size_t width = view()->surface()->width();
  const size_t height = view()->surface()->height();

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  for (int i = 0; i < 4; ++i) {
    PresentRedAboveGreen(compositor, width, height);
    ExpectRedAboveGreen(width, height);
  }
}

TEST_P(CompositorOpenGLANGLETest, DirectCompositionResizes) {
  UseEngineWithView(/*direct_composition=*/true);

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  PresentRedAboveGreen(compositor, view()->surface()->width(),
                       view()->surface()->height());
  DirectCompositionTree* tree = ViewModifier{view()}.composition_tree();
  ASSERT_NE(tree, nullptr);

  const std::pair<size_t, size_t> sizes[] = {{400, 300}, {201, 101}, {64, 512}};
  for (const auto& [width, height] : sizes) {
    // There is no raster thread to present the resized frame, so this times out
    // and leaves the resize pending. The next present completes it.
    view()->OnWindowSizeChanged(width, height);
    PresentRedAboveGreen(compositor, width, height);
    ExpectRedAboveGreen(width, height);
    EXPECT_EQ(ViewModifier{view()}.composition_tree(), tree);
  }
}

// ANGLE shares one display between managers that only differ in whether they
// allow inverted surfaces. A manager that expects ANGLE to flip while drawing
// must not create upside down surfaces if the display doesn't do so.
TEST_P(CompositorOpenGLANGLETest, DirectCompositionRejectsMismatchedDisplay) {
  if (!GetParam().enable_impeller) {
    GTEST_SKIP() << "Requires a display that supports inverted surfaces.";
  }
  UseEngineWithView(/*direct_composition=*/true);

  auto manager = egl::Manager::Create(
      egl::GpuPreference::NoPreference,
      /*allow_inverted_surface=*/false,
      GetParam().max_feature_level.value_or(egl::D3DFeatureLevel{11, 0}));
  ASSERT_NE(manager, nullptr);
  ASSERT_EQ(manager->egl_display(), engine()->egl_manager()->egl_display());

  Microsoft::WRL::ComPtr<ID3D11Device> device;
  ASSERT_TRUE(manager->GetDevice(&device));
  FlutterWindow window(320, 240, engine()->display_manager(),
                       engine()->windows_proc_table());
  std::shared_ptr<DirectCompositionTree> tree =
      DirectCompositionTree::Create(device.Get(), window.GetWindowHandle());
  ASSERT_NE(tree, nullptr);
  EXPECT_EQ(manager->CreateCompositionSurface(tree, 320, 240), nullptr);
}

TEST_P(CompositorOpenGLANGLETest, DirectCompositionPresentsEmptyFrame) {
  UseEngineWithView(/*direct_composition=*/true);

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  EXPECT_TRUE(compositor.Present(view(), nullptr, 0));
  ExpectNoGLError();
  ASSERT_NE(ViewModifier{view()}.composition_tree(), nullptr);

  auto surface = static_cast<egl::CompositionSurface*>(view()->surface());
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  ASSERT_TRUE(engine()->egl_manager()->GetDevice(&device));
  UINT width = 0;
  UINT height = 0;
  std::vector<uint32_t> pixels =
      ReadPresentedPixels(device.Get(), surface->swap_chain(), &width, &height);
  ASSERT_FALSE(pixels.empty());
  EXPECT_EQ(pixels.front(), 0u);
  EXPECT_EQ(pixels.back(), 0u);
}

}  // namespace testing
}  // namespace flutter
