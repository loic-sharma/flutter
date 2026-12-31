// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "flutter/impeller/renderer/backend/gles/gles.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_result_functions.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"
#include "flutter/shell/platform/windows/compositor_opengl.h"
#include "flutter/shell/platform/windows/egl/composition_surface.h"
#include "flutter/shell/platform/windows/egl/manager.h"
#include "flutter/shell/platform/windows/flutter_window.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/test_binary_messenger.h"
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

// Reads the most recently presented pixels of a composition surface. Pixels are
// ARGB and row 0 is the top of the screen.
std::vector<uint32_t> ReadPresentedPixels(
    ID3D11Device* device,
    const egl::CompositionSurface& surface,
    UINT* width,
    UINT* height) {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> presented;
  if (surface.swap_chain()) {
    // Presenting rotates the buffers, so the presented buffer is now the last.
    EXPECT_HRESULT_SUCCEEDED(
        surface.swap_chain()->GetBuffer(1, IID_PPV_ARGS(&presented)));
  } else {
    // DirectComposition surfaces can't be read. This is what is copied to them.
    presented = surface.texture();
  }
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

  void UseHeadlessEngine(bool direct_composition = false,
                         const char* content = "swapchain",
                         FlutterDesktopUIThreadPolicy policy =
                             FlutterDesktopUIThreadPolicy::Default) {
    FlutterWindowsEngineBuilder builder{GetContext()};
    builder.SetUIThreadPolicy(policy);
    if (direct_composition) {
      builder.SetSwitches(
          {"--enable-direct-composition",
           std::string("--direct-composition-content=") + content});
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
    auto create_manager = [&]() {
      return egl::Manager::Create(
          egl::GpuPreference::NoPreference,
          /*allow_inverted_surface=*/direct_composition &&
              GetParam().enable_impeller,
          max_feature_level);
    };
    // Other tests can leave a manager alive, so that the display is never
    // terminated. ANGLE would then reuse it even if its present path differs.
    if (auto stale_manager = create_manager()) {
      EGLDisplay display = stale_manager->egl_display();
      stale_manager.reset();
      ::eglTerminate(display);
    }
    auto egl_manager = create_manager();
    EXPECT_NE(egl_manager, nullptr);
    modifier.SetEGLManager(std::move(egl_manager));
  }

  // Adds a view with a real window and surface to the engine.
  void UseEngineWithView(bool direct_composition = false,
                         const char* content = "swapchain",
                         FlutterDesktopUIThreadPolicy policy =
                             FlutterDesktopUIThreadPolicy::Default) {
    UseHeadlessEngine(direct_composition, content, policy);

    auto window = std::make_unique<FlutterWindow>(
        320, 240, engine_->display_manager(), engine_->windows_proc_table());
    view_ = std::make_unique<FlutterWindowsView>(kImplicitViewId, engine_.get(),
                                                 std::move(window), false,
                                                 BoxConstraints());
    view_->CreateRenderSurface();
  }

  // Creates a platform view as the framework does, and checks the response. The
  // expected error is empty if this should succeed.
  void ExpectCreatePlatformView(const std::string& expected_code,
                                const std::string& expected_message) {
    EngineModifier{engine()}.SetImplicitView(view());

    TestBinaryMessenger messenger;
    PlatformViewPlugin plugin(&messenger, engine()->task_runner(), engine());
    int created = 0;
    FlutterPlatformViewTypeEntry type = {};
    type.user_data = &created;
    type.factory = [](const FlutterPlatformViewCreationParameters* parameters,
                      FlutterPlatformViewInstance* instance) {
      ++*static_cast<int*>(parameters->user_data);
      instance->destroy = [](void*) {};
      return true;
    };
    plugin.RegisterPlatformViewType("test", type);

    std::string error_code;
    std::string error_message;
    bool success = false;
    MethodResultFunctions<> result(
        [&](const EncodableValue*) { success = true; },
        [&](const std::string& code, const std::string& message,
            const EncodableValue*) {
          error_code = code;
          error_message = message;
        },
        nullptr);
    const auto& codec = StandardMethodCodec::GetInstance();
    auto message = codec.EncodeMethodCall(MethodCall<>(
        "create", std::make_unique<EncodableValue>(EncodableMap{
                      {EncodableValue("id"), EncodableValue(1)},
                      {EncodableValue("viewType"), EncodableValue("test")}})));
    messenger.SimulateEngineMessage(
        "flutter/platform_views", message->data(), message->size(),
        [&](const uint8_t* reply, size_t size) {
          codec.DecodeAndProcessResponseEnvelope(reply, size, &result);
        });
    EXPECT_EQ(success, expected_code.empty());
    EXPECT_EQ(created, success ? 1 : 0);
    EXPECT_EQ(error_code, expected_code);
    EXPECT_EQ(error_message, expected_message);
  }

  // Presents a frame of |flutter_layers| layers with a platform view between
  // each. The top quarter of each Flutter layer is red and the rest is green.
  void PresentRedAboveGreen(CompositorOpenGL& compositor,
                            size_t width,
                            size_t height,
                            size_t flutter_layers = 1) {
    const FlutterSize size = {static_cast<double>(width),
                              static_cast<double>(height)};
    std::vector<FlutterBackingStore> backing_stores(flutter_layers);
    std::vector<FlutterPlatformView> platform_views(flutter_layers);
    std::vector<FlutterLayer> layers;
    for (size_t i = 0; i < flutter_layers; ++i) {
      if (i > 0) {
        platform_views[i].struct_size = sizeof(FlutterPlatformView);
        platform_views[i].identifier = i;
        FlutterLayer layer = {};
        layer.type = kFlutterLayerContentTypePlatformView;
        layer.platform_view = &platform_views[i];
        layer.offset = {10.0 * i, 20.0};
        layer.size = {30, 40};
        layers.push_back(layer);
      }

      FlutterBackingStoreConfig config = {};
      config.size = size;
      ASSERT_TRUE(compositor.CreateBackingStore(config, &backing_stores[i]));

      // The engine renders so that framebuffer row 0 is the top of the frame if
      // the surface's origin is top-left, or the bottom of the frame otherwise.
      const GLuint framebuffer = backing_stores[i].open_gl.framebuffer.name;
      const GLsizei red_rows = static_cast<GLsizei>(height / 4);
      if (engine_->egl_manager()->surface_origin_is_top_left()) {
        FillRows(framebuffer, width, height, red_rows, kOpaqueRed,
                 kOpaqueGreen);
      } else {
        FillRows(framebuffer, width, height, height - red_rows, kOpaqueGreen,
                 kOpaqueRed);
      }
      ExpectNoGLError();

      FlutterLayer layer = {};
      layer.type = kFlutterLayerContentTypeBackingStore;
      layer.backing_store = &backing_stores[i];
      layer.size = size;
      layers.push_back(layer);
    }

    std::vector<const FlutterLayer*> layer_ptrs;
    for (const FlutterLayer& layer : layers) {
      layer_ptrs.push_back(&layer);
    }
    EXPECT_TRUE(
        compositor.Present(view_.get(), layer_ptrs.data(), layer_ptrs.size()));
    ExpectNoGLError();

    for (const FlutterBackingStore& backing_store : backing_stores) {
      ASSERT_TRUE(compositor.CollectBackingStore(&backing_store));
    }
  }

  // Verifies that the last frame from |PresentRedAboveGreen| is upright.
  void ExpectRedAboveGreen(size_t width, size_t height) {
    ASSERT_NE(view_->composition_tree(), nullptr);
    ExpectRedAboveGreen(static_cast<egl::CompositionSurface*>(view_->surface()),
                        width, height);
  }

  void ExpectRedAboveGreen(egl::CompositionSurface* surface,
                           size_t width,
                           size_t height) {
    ASSERT_NE(surface, nullptr);

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    ASSERT_TRUE(engine_->egl_manager()->GetDevice(&device));
    UINT actual_width = 0;
    UINT actual_height = 0;
    std::vector<uint32_t> pixels = ReadPresentedPixels(
        device.Get(), *surface, &actual_width, &actual_height);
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

  // Platform views, and the Flutter layers above them, come and go as an app
  // scrolls. The view can also be resized while they are visible.
  void TestPlatformViews(const char* content) {
    UseEngineWithView(/*direct_composition=*/true, content);

    auto compositor =
        CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
    size_t width = view()->surface()->width();
    size_t height = view()->surface()->height();
    auto present = [&](size_t flutter_layers) {
      PresentRedAboveGreen(compositor, width, height, flutter_layers);
      ExpectRedAboveGreen(width, height);
      for (size_t i = 0; i + 1 < flutter_layers; ++i) {
        ExpectRedAboveGreen(view()->GetOverlaySurface(i, width, height), width,
                            height);
      }
    };

    for (size_t flutter_layers : {1, 2, 3, 1, 2}) {
      present(flutter_layers);
    }

    width = 201;
    height = 101;
    view()->OnWindowSizeChanged(width, height);
    present(2);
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
  EXPECT_EQ(view()->composition_tree(), nullptr);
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

TEST_P(CompositorOpenGLANGLETest, DirectCompositionSurfacePresentsUpright) {
  UseEngineWithView(/*direct_composition=*/true, "surface");
  const size_t width = view()->surface()->width();
  const size_t height = view()->surface()->height();

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  for (int i = 0; i < 4; ++i) {
    PresentRedAboveGreen(compositor, width, height);
    ExpectRedAboveGreen(width, height);
  }
  auto surface = static_cast<egl::CompositionSurface*>(view()->surface());
  EXPECT_EQ(surface->swap_chain(), nullptr);
  EXPECT_NE(surface->content(), nullptr);
}

TEST_P(CompositorOpenGLANGLETest, DirectCompositionPresentsPlatformViews) {
  TestPlatformViews("swapchain");
}

TEST_P(CompositorOpenGLANGLETest,
       DirectCompositionSurfacePresentsPlatformViews) {
  TestPlatformViews("surface");
}

// Records the calls that a platform view receives.
struct TestPlatformView {
  int created = 0;
  int destroyed = 0;
  int width = 0;
  int height = 0;
  int focus_direction = -1;
  bool fail = false;
};

TEST_P(CompositorOpenGLANGLETest, DirectCompositionPlatformViewLifecycle) {
  UseEngineWithView(/*direct_composition=*/true, "surface");
  EngineModifier{engine()}.SetImplicitView(view());
  auto owned_plugin = std::make_unique<PlatformViewPlugin>(
      engine()->messenger_wrapper(), engine()->task_runner(), engine());
  PlatformViewPlugin* plugin = owned_plugin.get();
  EngineModifier{engine()}.SetPlatformViewPlugin(std::move(owned_plugin));

  TestPlatformView state;
  FlutterPlatformViewTypeEntry type = {};
  type.struct_size = sizeof(type);
  type.user_data = &state;
  type.factory = [](const FlutterPlatformViewCreationParameters* parameters,
                    FlutterPlatformViewInstance* instance) {
    auto state = static_cast<TestPlatformView*>(parameters->user_data);
    EXPECT_NE(parameters->visual, nullptr);
    EXPECT_NE(parameters->parent_window, nullptr);
    if (state->fail) {
      return false;
    }
    state->created++;
    instance->user_data = state;
    instance->resize = [](void* user_data, int width, int height) {
      auto state = static_cast<TestPlatformView*>(user_data);
      state->width = width;
      state->height = height;
    };
    instance->focus = [](void* user_data,
                         FlutterDesktopPlatformViewFocusDirection direction) {
      static_cast<TestPlatformView*>(user_data)->focus_direction = direction;
    };
    instance->destroy = [](void* user_data) {
      static_cast<TestPlatformView*>(user_data)->destroyed++;
    };
    return true;
  };

  EXPECT_FALSE(plugin->AddPlatformView(1, "test"));
  plugin->RegisterPlatformViewType("test", type);
  EXPECT_TRUE(plugin->AddPlatformView(1, "test"));
  EXPECT_FALSE(plugin->AddPlatformView(1, "test"));
  EXPECT_EQ(state.created, 1);

  // Presenting tells the platform view its size, but not from within the call.
  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  const size_t width = view()->surface()->width();
  const size_t height = view()->surface()->height();
  PresentRedAboveGreen(compositor, width, height, 2);
  EXPECT_EQ(state.width, 0);
  engine()->task_runner()->ProcessTasks();
  EXPECT_EQ(state.width, 30);
  EXPECT_EQ(state.height, 40);

  // Flutter can focus the platform view.
  EXPECT_FALSE(plugin->FocusPlatformView(9, FocusChangeDirection::kForward,
                                         /*focus=*/true));
  EXPECT_TRUE(plugin->FocusPlatformView(1, FocusChangeDirection::kForward,
                                        /*focus=*/true));
  EXPECT_EQ(state.focus_direction, kPlatformViewFocusForward);
  // Late notifications are ignored.
  plugin->OnPlatformViewFocusChanged(1, true);
  EXPECT_FALSE(plugin->HasFocusedPlatformView());

  // A frame can still include a platform view that was disposed.
  EXPECT_TRUE(plugin->DisposePlatformView(1));
  EXPECT_FALSE(plugin->DisposePlatformView(1));
  EXPECT_EQ(state.destroyed, 1);
  PresentRedAboveGreen(compositor, width, height, 2);
  PresentRedAboveGreen(compositor, width, height, 1);

  // Identifiers can be reused, and failures don't prevent that.
  state.fail = true;
  EXPECT_FALSE(plugin->AddPlatformView(1, "test"));
  state.fail = false;
  EXPECT_TRUE(plugin->AddPlatformView(1, "test"));
  PresentRedAboveGreen(compositor, width, height, 2);
  EXPECT_TRUE(plugin->AddPlatformView(2, "test"));
  plugin->DisposeAllPlatformViews();
  EXPECT_EQ(state.created, 3);
  EXPECT_EQ(state.destroyed, 3);

  // Resizes that are pending when a platform view is destroyed are dropped.
  state.width = 0;
  engine()->task_runner()->ProcessTasks();
  EXPECT_EQ(state.width, 0);
}

// Keyboard focus moves between Flutter, platform views and other windows.
TEST_P(CompositorOpenGLANGLETest, PlatformViewFocus) {
  UseEngineWithView(/*direct_composition=*/true, "surface");
  EngineModifier{engine()}.SetImplicitView(view());

  int view_focused_messages = 0;
  TestBinaryMessenger messenger(
      [&](const std::string& channel, const uint8_t* message, size_t size,
          BinaryReply reply) { ++view_focused_messages; });
  PlatformViewPlugin plugin(&messenger, engine()->task_runner(), engine());
  FlutterPlatformViewTypeEntry type = {};
  type.factory = [](const FlutterPlatformViewCreationParameters* parameters,
                    FlutterPlatformViewInstance* instance) {
    instance->user_data =
        ::CreateWindowEx(0, L"STATIC", L"", WS_CHILD, 0, 0, 1, 1,
                         parameters->parent_window, nullptr, nullptr, nullptr);
    instance->focus = [](void* user_data,
                         FlutterDesktopPlatformViewFocusDirection) {
      ::SetFocus(static_cast<HWND>(user_data));
    };
    instance->destroy = [](void* user_data) {
      ::DestroyWindow(static_cast<HWND>(user_data));
    };
    return true;
  };
  plugin.RegisterPlatformViewType("test", type);
  ASSERT_TRUE(plugin.AddPlatformView(1, "test"));
  ASSERT_TRUE(plugin.AddPlatformView(2, "test"));

  // The view's window is message-only until it has a parent, and message-only
  // windows can't be focused.
  const HWND hwnd = view()->GetWindowHandle();
  HWND parent = ::CreateWindowEx(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1,
                                 nullptr, nullptr, nullptr, nullptr);
  ::SetParent(hwnd, parent);
  auto focus = [&](PlatformViewId id, bool focused) {
    EXPECT_TRUE(plugin.FocusPlatformView(
        id, FocusChangeDirection::kProgrammatic, focused));
  };
  ::SetFocus(hwnd);
  ASSERT_EQ(::GetFocus(), hwnd);

  // Flutter takes focus back, even if the platform view hasn't reported that
  // it was focused.
  focus(1, true);
  EXPECT_TRUE(::IsChild(hwnd, ::GetFocus()));
  EXPECT_TRUE(plugin.HasFocusedPlatformView());
  focus(1, false);
  EXPECT_EQ(::GetFocus(), hwnd);

  // The late reports do nothing.
  plugin.OnPlatformViewFocusChanged(1, true);
  plugin.OnPlatformViewFocusChanged(1, false);
  EXPECT_EQ(view_focused_messages, 0);
  EXPECT_FALSE(plugin.HasFocusedPlatformView());

  // The framework unfocuses the old platform view after it focuses the new one.
  focus(1, true);
  focus(2, true);
  const HWND second = ::GetFocus();
  focus(1, false);
  plugin.OnPlatformViewFocusChanged(2, true);
  plugin.OnPlatformViewFocusChanged(1, false);
  EXPECT_EQ(::GetFocus(), second);
  EXPECT_TRUE(plugin.HasFocusedPlatformView());
  EXPECT_EQ(view_focused_messages, 1);

  // The user leaves the app. Flutter must not take focus back.
  HWND other = ::CreateWindowEx(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1,
                                nullptr, nullptr, nullptr, nullptr);
  ::SetFocus(other);
  focus(2, false);
  EXPECT_EQ(::GetFocus(), other);

  // Disposing a focused platform view returns focus to Flutter.
  focus(2, true);
  EXPECT_TRUE(plugin.DisposePlatformView(2));
  EXPECT_EQ(::GetFocus(), hwnd);
  ::DestroyWindow(other);
  ::SetParent(hwnd, HWND_MESSAGE);
  ::DestroyWindow(parent);
}

TEST_P(CompositorOpenGLANGLETest, CreatesPlatformView) {
  UseEngineWithView(/*direct_composition=*/true, "surface");
  ExpectCreatePlatformView(/*error_code=*/"", /*error_message=*/"");
}

TEST_P(CompositorOpenGLANGLETest, PlatformViewsRequireMergedThreads) {
  UseEngineWithView(/*direct_composition=*/true, "surface",
                    FlutterDesktopUIThreadPolicy::RunOnSeparateThread);
  ExpectCreatePlatformView(
      "unsupported", "Platform views require merged platform and UI threads.");

  // The rest of the app still renders.
  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  const size_t width = view()->surface()->width();
  const size_t height = view()->surface()->height();
  PresentRedAboveGreen(compositor, width, height);
  ExpectRedAboveGreen(width, height);
}

TEST_P(CompositorOpenGLANGLETest, PlatformViewsRequireDirectComposition) {
  UseEngineWithView();
  ExpectCreatePlatformView(
      "unsupported",
      "Platform views require a view that uses DirectComposition.");
}

TEST_P(CompositorOpenGLANGLETest, DirectCompositionAppliesMutations) {
  UseEngineWithView(/*direct_composition=*/true, "surface");
  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};

  FlutterPlatformViewMutation transform = {};
  transform.type = kFlutterPlatformViewMutationTypeTransformation;
  transform.transformation = {1, 0, 5, 0, 1, 6, 0, 0, 1};
  FlutterPlatformViewMutation opacity = {};
  opacity.type = kFlutterPlatformViewMutationTypeOpacity;
  opacity.opacity = 0.5;
  FlutterPlatformViewMutation clip = {};
  clip.type = kFlutterPlatformViewMutationTypeClipRect;
  clip.clip_rect = {0, 0, 20, 20};
  FlutterPlatformViewMutation rounded_clip = {};
  rounded_clip.type = kFlutterPlatformViewMutationTypeClipRoundedRect;
  rounded_clip.clip_rounded_rect.rect = {0, 0, 20, 20};
  rounded_clip.clip_rounded_rect.upper_left_corner_radius = {4, 4};

  // Mutations are added, removed and reordered between frames.
  const std::vector<std::vector<const FlutterPlatformViewMutation*>> frames = {
      {},
      {&transform},
      {&transform, &clip, &opacity, &rounded_clip, &transform},
      {&transform, &clip, &opacity, &rounded_clip, &transform},
      {&rounded_clip, &transform},
      {},
  };
  for (const auto& mutations : frames) {
    FlutterPlatformView platform_view = {};
    platform_view.struct_size = sizeof(FlutterPlatformView);
    platform_view.identifier = 1;
    platform_view.mutations_count = mutations.size();
    platform_view.mutations =
        const_cast<const FlutterPlatformViewMutation**>(mutations.data());
    FlutterLayer layer = {};
    layer.type = kFlutterLayerContentTypePlatformView;
    layer.platform_view = &platform_view;
    layer.size = {30, 40};
    const FlutterLayer* layer_ptr = &layer;
    EXPECT_TRUE(compositor.Present(view(), &layer_ptr, 1));
    ExpectNoGLError();
  }
}

// A frame has no Flutter layers if platform views cover all Flutter content.
TEST_P(CompositorOpenGLANGLETest, DirectCompositionPresentsOnlyPlatformView) {
  UseEngineWithView(/*direct_composition=*/true);

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  FlutterPlatformView platform_view = {};
  platform_view.struct_size = sizeof(FlutterPlatformView);
  platform_view.identifier = 1;
  FlutterLayer layer = {};
  layer.type = kFlutterLayerContentTypePlatformView;
  layer.platform_view = &platform_view;
  layer.size = {30, 40};
  const FlutterLayer* layer_ptr = &layer;
  EXPECT_TRUE(compositor.Present(view(), &layer_ptr, 1));
  ExpectNoGLError();
}

TEST_P(CompositorOpenGLANGLETest, DirectCompositionResizes) {
  UseEngineWithView(/*direct_composition=*/true);

  auto compositor =
      CompositorOpenGL{engine(), kEGLResolver, GetParam().enable_impeller};
  PresentRedAboveGreen(compositor, view()->surface()->width(),
                       view()->surface()->height());
  DirectCompositionTree* tree = view()->composition_tree();
  ASSERT_NE(tree, nullptr);

  const std::pair<size_t, size_t> sizes[] = {{400, 300}, {201, 101}, {64, 512}};
  for (const auto& [width, height] : sizes) {
    // There is no raster thread to present the resized frame, so this times out
    // and leaves the resize pending. The next present completes it.
    view()->OnWindowSizeChanged(width, height);
    PresentRedAboveGreen(compositor, width, height);
    ExpectRedAboveGreen(width, height);
    EXPECT_EQ(view()->composition_tree(), tree);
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
  ASSERT_NE(view()->composition_tree(), nullptr);

  auto surface = static_cast<egl::CompositionSurface*>(view()->surface());
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  ASSERT_TRUE(engine()->egl_manager()->GetDevice(&device));
  UINT width = 0;
  UINT height = 0;
  std::vector<uint32_t> pixels =
      ReadPresentedPixels(device.Get(), *surface, &width, &height);
  ASSERT_FALSE(pixels.empty());
  EXPECT_EQ(pixels.front(), 0u);
  EXPECT_EQ(pixels.back(), 0u);
}

}  // namespace testing
}  // namespace flutter
