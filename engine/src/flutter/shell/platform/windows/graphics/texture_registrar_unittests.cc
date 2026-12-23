// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/graphics/texture_registrar.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <memory>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/embedder/test_utils/proc_table_replacement.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_proc_table.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using Microsoft::WRL::ComPtr;
using ::testing::_;
using ::testing::AtLeast;

class TextureRegistrarV2Test : public flutter::testing::WindowsTest {
 protected:
  std::unique_ptr<Engine> CreateMockedEngine(bool start_running = true) {
    FlutterWindowsEngineBuilder builder{GetContext()};
    auto engine = builder.Build();
    EngineModifier modifier(engine.get());
    modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
    modifier.embedder_api().Run =
        [](size_t version, const FlutterRendererConfig* config,
           const FlutterProjectArgs* args, void* user_data,
           FLUTTER_API_SYMBOL(
               FlutterEngine)* engine_out) -> FlutterEngineResult {
      *engine_out = reinterpret_cast<FLUTTER_API_SYMBOL(FlutterEngine)>(0x1);
      return kSuccess;
    };
    modifier.embedder_api().Shutdown = [](FLUTTER_API_SYMBOL(FlutterEngine)
                                              engine) -> FlutterEngineResult {
      return kSuccess;
    };
    modifier.embedder_api().NotifyDisplayUpdate =
        [](FLUTTER_API_SYMBOL(FlutterEngine), FlutterEngineDisplaysUpdateType,
           const FlutterEngineDisplay*,
           size_t) -> FlutterEngineResult { return kSuccess; };
    modifier.embedder_api().UpdateLocales =
        [](FLUTTER_API_SYMBOL(FlutterEngine), const FlutterLocale**,
           size_t) -> FlutterEngineResult { return kSuccess; };
    modifier.embedder_api().SendPlatformMessage =
        [](FLUTTER_API_SYMBOL(FlutterEngine),
           const FlutterPlatformMessage*) -> FlutterEngineResult {
      return kSuccess;
    };
    modifier.embedder_api().RegisterExternalTexture = MOCK_ENGINE_PROC(
        RegisterExternalTexture,
        ([](auto engine, auto texture_id) { return kSuccess; }));

    if (start_running) {
      EXPECT_TRUE(engine->Run());
    }
    return engine;
  }

  ComPtr<ID3D11Texture2D> CreateD3dTexture(
      windows_embedder::egl::Manager* egl_manager,
      UINT width,
      UINT height) {
    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11Texture2D> d3d_texture;
    if (egl_manager && egl_manager->GetDevice(d3d_device.GetAddressOf())) {
      D3D11_TEXTURE2D_DESC texture_description = {};
      texture_description.MipLevels = 1;
      texture_description.SampleDesc.Count = 1;
      texture_description.BindFlags = D3D11_BIND_RENDER_TARGET;
      texture_description.Usage = D3D11_USAGE_DEFAULT;
      texture_description.CPUAccessFlags = 0;
      texture_description.ArraySize = 1;
      texture_description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
      texture_description.Height = height;
      texture_description.Width = width;
      texture_description.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

      d3d_device->CreateTexture2D(&texture_description, nullptr,
                                  d3d_texture.GetAddressOf());
    }
    return d3d_texture;
  }
};

}  // namespace

TEST_F(TextureRegistrarV2Test, CreateDestroy) {
  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();
  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);
}

TEST_F(TextureRegistrarV2Test, RegisterUnregisterTexture) {
  auto engine = CreateMockedEngine();
  EngineModifier modifier(engine.get());
  auto gl = std::make_shared<egl::MockProcTable>();

  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);

  FlutterDesktopTextureInfo texture_info = {};
  texture_info.type = kFlutterDesktopPixelBufferTexture;
  texture_info.pixel_buffer_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopPixelBuffer* {
    return nullptr;
  };

  int64_t registered_texture_id = 0;
  bool register_called = false;
  modifier.embedder_api().RegisterExternalTexture = MOCK_ENGINE_PROC(
      RegisterExternalTexture, ([&register_called, &registered_texture_id](
                                    auto engine, auto texture_id) {
        register_called = true;
        registered_texture_id = texture_id;
        return kSuccess;
      }));

  bool unregister_called = false;
  modifier.embedder_api().UnregisterExternalTexture = MOCK_ENGINE_PROC(
      UnregisterExternalTexture, ([&unregister_called, &registered_texture_id](
                                      auto engine, auto texture_id) {
        unregister_called = true;
        EXPECT_EQ(registered_texture_id, texture_id);
        return kSuccess;
      }));

  bool mark_frame_available_called = false;
  modifier.embedder_api().MarkExternalTextureFrameAvailable =
      MOCK_ENGINE_PROC(MarkExternalTextureFrameAvailable,
                       ([&mark_frame_available_called, &registered_texture_id](
                            auto engine, auto texture_id) {
                         mark_frame_available_called = true;
                         EXPECT_EQ(registered_texture_id, texture_id);
                         return kSuccess;
                       }));

  modifier.embedder_api().PostRenderThreadTask =
      MOCK_ENGINE_PROC(PostRenderThreadTask,
                       [](auto engine, auto callback, void* callback_data) {
                         callback(callback_data);
                         return kSuccess;
                       });

  auto texture_id = registrar.RegisterTexture(&texture_info);
  EXPECT_TRUE(register_called);
  EXPECT_NE(texture_id, -1);
  EXPECT_EQ(texture_id, registered_texture_id);

  EXPECT_TRUE(registrar.MarkTextureFrameAvailable(texture_id));
  EXPECT_TRUE(mark_frame_available_called);

  fml::AutoResetWaitableEvent latch;
  registrar.UnregisterTexture(texture_id, [&]() { latch.Signal(); });
  latch.Wait();
  ASSERT_TRUE(unregister_called);
}

TEST_F(TextureRegistrarV2Test, RegisterUnknownTextureType) {
  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();

  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);

  FlutterDesktopTextureInfo texture_info = {};
  texture_info.type = static_cast<FlutterDesktopTextureType>(1234);

  auto texture_id = registrar.RegisterTexture(&texture_info);
  EXPECT_EQ(texture_id, -1);
}

TEST_F(TextureRegistrarV2Test, PopulatePixelBufferTexture) {
  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();

  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);

  bool release_callback_called = false;
  size_t width = 100;
  size_t height = 100;
  std::unique_ptr<uint8_t[]> pixels =
      std::make_unique<uint8_t[]>(width * height * 4);
  FlutterDesktopPixelBuffer pixel_buffer = {};
  pixel_buffer.width = width;
  pixel_buffer.height = height;
  pixel_buffer.buffer = pixels.get();
  pixel_buffer.release_context = &release_callback_called;
  pixel_buffer.release_callback = [](void* release_context) {
    bool* called = reinterpret_cast<bool*>(release_context);
    *called = true;
  };

  FlutterDesktopTextureInfo texture_info = {};
  texture_info.type = kFlutterDesktopPixelBufferTexture;
  texture_info.pixel_buffer_config.user_data = &pixel_buffer;
  texture_info.pixel_buffer_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopPixelBuffer* {
    return reinterpret_cast<const FlutterDesktopPixelBuffer*>(user_data);
  };

  FlutterOpenGLTexture flutter_texture = {};
  auto texture_id = registrar.RegisterTexture(&texture_info);
  EXPECT_NE(texture_id, -1);

  EXPECT_CALL(*gl.get(), GenTextures(1, _))
      .Times(1)
      .WillOnce([](GLsizei n, GLuint* textures) { textures[0] = 1; });
  EXPECT_CALL(*gl.get(), BindTexture).Times(1);
  EXPECT_CALL(*gl.get(), TexParameteri).Times(AtLeast(1));
  EXPECT_CALL(*gl.get(), TexImage2D).Times(1);
  EXPECT_CALL(*gl.get(), DeleteTextures(1, _)).Times(1);

  auto result =
      registrar.PopulateTexture(texture_id, 640, 480, &flutter_texture);
  EXPECT_TRUE(result);
  EXPECT_EQ(flutter_texture.width, width);
  EXPECT_EQ(flutter_texture.height, height);
  EXPECT_EQ(flutter_texture.target, static_cast<uint32_t>(GL_TEXTURE_2D));
  EXPECT_TRUE(release_callback_called);
}

TEST_F(TextureRegistrarV2Test, PopulateD3dTextureWithHandle) {
  auto egl_manager = windows_embedder::egl::Manager::Create(
      windows_embedder::egl::GpuPreference::NoPreference,
      /*allow_inverted_surface=*/false);
  ASSERT_NE(egl_manager, nullptr);

  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();
  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             egl_manager.get(), gl);

  UINT width = 100;
  UINT height = 100;
  auto d3d_texture = CreateD3dTexture(egl_manager.get(), width, height);
  ASSERT_TRUE(d3d_texture);

  ComPtr<IDXGIResource> shared_resource;
  ASSERT_TRUE(SUCCEEDED(d3d_texture.As(&shared_resource)));

  HANDLE shared_handle = nullptr;
  ASSERT_TRUE(SUCCEEDED(shared_resource->GetSharedHandle(&shared_handle)));

  bool release_callback_called = false;
  FlutterDesktopGpuSurfaceDescriptor surface_descriptor = {};
  surface_descriptor.struct_size = sizeof(FlutterDesktopGpuSurfaceDescriptor);
  surface_descriptor.handle = shared_handle;
  surface_descriptor.width = surface_descriptor.visible_width = width;
  surface_descriptor.height = surface_descriptor.visible_height = height;
  surface_descriptor.release_context = &release_callback_called;
  surface_descriptor.release_callback = [](void* release_context) {
    bool* called = reinterpret_cast<bool*>(release_context);
    *called = true;
  };

  FlutterDesktopTextureInfo texture_info = {};
  texture_info.type = kFlutterDesktopGpuSurfaceTexture;
  texture_info.gpu_surface_config.struct_size =
      sizeof(FlutterDesktopGpuSurfaceTextureConfig);
  texture_info.gpu_surface_config.type =
      kFlutterDesktopGpuSurfaceTypeDxgiSharedHandle;
  texture_info.gpu_surface_config.user_data = &surface_descriptor;
  texture_info.gpu_surface_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopGpuSurfaceDescriptor* {
    return reinterpret_cast<const FlutterDesktopGpuSurfaceDescriptor*>(
        user_data);
  };

  FlutterOpenGLTexture flutter_texture = {};
  auto texture_id = registrar.RegisterTexture(&texture_info);
  EXPECT_NE(texture_id, -1);

  EXPECT_CALL(*gl.get(), GenTextures(1, _))
      .Times(1)
      .WillOnce([](GLsizei n, GLuint* textures) { textures[0] = 1; });
  EXPECT_CALL(*gl.get(), BindTexture).Times(1);
  EXPECT_CALL(*gl.get(), TexParameteri).Times(AtLeast(1));
  EXPECT_CALL(*gl.get(), DeleteTextures(1, _)).Times(1);

  auto result =
      registrar.PopulateTexture(texture_id, 640, 480, &flutter_texture);
  EXPECT_TRUE(result);
  EXPECT_EQ(flutter_texture.width, width);
  EXPECT_EQ(flutter_texture.height, height);
  EXPECT_EQ(flutter_texture.target, static_cast<uint32_t>(GL_TEXTURE_2D));
  EXPECT_TRUE(release_callback_called);
}

TEST_F(TextureRegistrarV2Test, PopulateD3dTexture) {
  auto egl_manager = windows_embedder::egl::Manager::Create(
      windows_embedder::egl::GpuPreference::NoPreference,
      /*allow_inverted_surface=*/false);
  ASSERT_NE(egl_manager, nullptr);

  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();
  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             egl_manager.get(), gl);

  UINT width = 100;
  UINT height = 100;
  auto d3d_texture = CreateD3dTexture(egl_manager.get(), width, height);
  ASSERT_TRUE(d3d_texture);

  bool release_callback_called = false;
  FlutterDesktopGpuSurfaceDescriptor surface_descriptor = {};
  surface_descriptor.struct_size = sizeof(FlutterDesktopGpuSurfaceDescriptor);
  surface_descriptor.handle = d3d_texture.Get();
  surface_descriptor.width = surface_descriptor.visible_width = width;
  surface_descriptor.height = surface_descriptor.visible_height = height;
  surface_descriptor.release_context = &release_callback_called;
  surface_descriptor.release_callback = [](void* release_context) {
    bool* called = reinterpret_cast<bool*>(release_context);
    *called = true;
  };

  FlutterDesktopTextureInfo texture_info = {};
  texture_info.type = kFlutterDesktopGpuSurfaceTexture;
  texture_info.gpu_surface_config.struct_size =
      sizeof(FlutterDesktopGpuSurfaceTextureConfig);
  texture_info.gpu_surface_config.type =
      kFlutterDesktopGpuSurfaceTypeD3d11Texture2D;
  texture_info.gpu_surface_config.user_data = &surface_descriptor;
  texture_info.gpu_surface_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopGpuSurfaceDescriptor* {
    return reinterpret_cast<const FlutterDesktopGpuSurfaceDescriptor*>(
        user_data);
  };

  FlutterOpenGLTexture flutter_texture = {};
  auto texture_id = registrar.RegisterTexture(&texture_info);
  EXPECT_NE(texture_id, -1);

  EXPECT_CALL(*gl.get(), GenTextures(1, _))
      .Times(1)
      .WillOnce([](GLsizei n, GLuint* textures) { textures[0] = 1; });
  EXPECT_CALL(*gl.get(), BindTexture).Times(1);
  EXPECT_CALL(*gl.get(), TexParameteri).Times(AtLeast(1));
  EXPECT_CALL(*gl.get(), DeleteTextures(1, _)).Times(1);

  auto result =
      registrar.PopulateTexture(texture_id, 640, 480, &flutter_texture);
  EXPECT_TRUE(result);
  EXPECT_EQ(flutter_texture.width, width);
  EXPECT_EQ(flutter_texture.height, height);
  EXPECT_EQ(flutter_texture.target, static_cast<uint32_t>(GL_TEXTURE_2D));
  EXPECT_TRUE(release_callback_called);
}

TEST_F(TextureRegistrarV2Test, PopulateInvalidTexture) {
  auto engine = CreateMockedEngine();
  auto gl = std::make_shared<egl::MockProcTable>();

  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);

  auto result = registrar.PopulateTexture(1, 640, 480, nullptr);
  EXPECT_FALSE(result);
}

TEST_F(TextureRegistrarV2Test, UnregisterTextureWithEngineDownInvokesCallback) {
  auto engine = CreateMockedEngine(/*start_running=*/false);
  auto gl = std::make_shared<egl::MockProcTable>();

  TextureRegistrar registrar(engine->embedder_bridge(), engine->task_runner(),
                             /*egl_manager=*/nullptr, gl);

  fml::AutoResetWaitableEvent latch;
  registrar.UnregisterTexture(1234, [&]() { latch.Signal(); });
  latch.Wait();
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
