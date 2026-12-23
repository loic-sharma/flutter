// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/testing/windows_test_config_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test_context.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {
namespace {

void PumpMessage() {
  ::MSG msg;
  if (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
    return;
  }
  ::MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
  while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }
}

std::string DartStringToUtf8(Dart_Handle handle) {
  const char* str = nullptr;
  Dart_Handle result = Dart_StringToCString(handle, &str);
  if (Dart_IsError(result) || str == nullptr) {
    return "";
  }
  return std::string(str);
}

int g_phase2_destruction_count = 0;
void OnPhase2RegistrarDestroyed(FlutterDesktopPluginRegistrarRef registrar) {
  ++g_phase2_destruction_count;
}

class ConformancePhase2Test : public WindowsTest {};

}  // namespace

TEST_F(ConformancePhase2Test, ViewControllerOwnsEngineLifecycle) {
  g_phase2_destruction_count = 0;
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.InitializeEngine()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopEngineRef raw_engine = engine.get();
  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(raw_engine);
  ASSERT_NE(messenger, nullptr);
  FlutterDesktopMessengerAddRef(messenger);

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(raw_engine, "owned_plugin");
  FlutterDesktopPluginRegistrarSetDestructionHandler(
      registrar, OnPhase2RegistrarDestroyed);

  // ViewControllerCreate takes ownership of engine and starts it if needed.
  ViewControllerPtr controller{
      FlutterDesktopViewControllerCreate(600, 400, engine.release())};
  ASSERT_NE(controller, nullptr);

  EXPECT_EQ(FlutterDesktopViewControllerGetEngine(controller.get()),
            raw_engine);
  EXPECT_EQ(FlutterDesktopViewControllerGetViewId(controller.get()), 0);

  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  ASSERT_NE(view, nullptr);
  EXPECT_EQ(FlutterDesktopPluginRegistrarGetView(registrar), view);
  EXPECT_EQ(FlutterDesktopPluginRegistrarGetViewById(registrar, 0), view);
  EXPECT_EQ(FlutterDesktopPluginRegistrarGetViewById(registrar, 999), nullptr);

  HWND hwnd = FlutterDesktopViewGetHWND(view);
  ASSERT_NE(hwnd, nullptr);
  EXPECT_TRUE(::IsWindow(hwnd));

  FlutterDesktopViewControllerForceRedraw(controller.get());

  EXPECT_EQ(g_phase2_destruction_count, 0);
  controller.reset();

  // Destroying the owning controller destroys the engine.
  EXPECT_EQ(g_phase2_destruction_count, 1);
  FlutterDesktopMessengerLock(messenger);
  EXPECT_FALSE(FlutterDesktopMessengerIsAvailable(messenger));
  FlutterDesktopMessengerUnlock(messenger);
  FlutterDesktopMessengerRelease(messenger);
}

TEST_F(ConformancePhase2Test, ViewControllerCreateFailureDestroysEngine) {
  FlutterDesktopEngineProperties props = {};
  props.assets_path = L"C:\\nonexistent_flutter_assets_dir_xyz";
  props.icu_data_path = L"C:\\nonexistent_icudtl_xyz.dat";
  props.impeller_switch = DefaultImpeller;

  FlutterDesktopEngineRef engine = FlutterDesktopEngineCreate(&props);
  ASSERT_NE(engine, nullptr);

  FlutterDesktopMessengerRef messenger =
      FlutterDesktopEngineGetMessenger(engine);
  ASSERT_NE(messenger, nullptr);
  FlutterDesktopMessengerAddRef(messenger);

  // Creating a view controller when engine startup fails must return nullptr
  // and immediately destroy the owned engine.
  FlutterDesktopViewControllerRef controller =
      FlutterDesktopViewControllerCreate(400, 300, engine);
  EXPECT_EQ(controller, nullptr);

  FlutterDesktopMessengerLock(messenger);
  EXPECT_FALSE(FlutterDesktopMessengerIsAvailable(messenger));
  FlutterDesktopMessengerUnlock(messenger);
  FlutterDesktopMessengerRelease(messenger);
}

TEST_F(ConformancePhase2Test, EngineCreateViewControllerBorrowsAndAddsViews) {
  g_phase2_destruction_count = 0;
  std::mutex mutex;
  std::string view_ids;

  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("onMetricsChangedSignalViewIds");

  bool ready = false;
  context.AddFfiNativeFunction("Signal",
                               CREATE_FFI_LAMBDA([&]() { ready = true; }));
  context.AddFfiNativeFunction("SignalStringValue",
                               CREATE_FFI_LAMBDA([&](Dart_Handle handle) {
                                 ASSERT_FALSE(Dart_IsError(handle));
                                 std::scoped_lock lock{mutex};
                                 view_ids = DartStringToUtf8(handle);
                               }));

  // 1. Verify borrowed controller does not destroy headless engine.
  {
    EnginePtr headless_engine{builder.RunHeadless()};
    ASSERT_NE(headless_engine, nullptr);

    FlutterDesktopMessengerRef messenger =
        FlutterDesktopEngineGetMessenger(headless_engine.get());
    FlutterDesktopPluginRegistrarRef registrar =
        FlutterDesktopEngineGetPluginRegistrar(headless_engine.get(),
                                               "borrow_plugin");
    FlutterDesktopPluginRegistrarSetDestructionHandler(
        registrar, OnPhase2RegistrarDestroyed);

    {
      FlutterDesktopViewControllerProperties props = {320, 240};
      ViewControllerPtr borrowed{FlutterDesktopEngineCreateViewController(
          headless_engine.get(), &props)};
      ASSERT_NE(borrowed, nullptr);
      EXPECT_EQ(FlutterDesktopViewControllerGetEngine(borrowed.get()),
                headless_engine.get());
      EXPECT_NE(FlutterDesktopViewControllerGetView(borrowed.get()), nullptr);
    }

    EXPECT_EQ(g_phase2_destruction_count, 0);
    EXPECT_TRUE(FlutterDesktopMessengerIsAvailable(messenger));
    headless_engine.reset();
    EXPECT_EQ(g_phase2_destruction_count, 1);
  }

  // 2. Verify multi-view addition and removal via borrowed controller.
  ready = false;
  {
    std::scoped_lock lock{mutex};
    view_ids.clear();
  }
  ViewControllerPtr first_controller{builder.Run()};
  ASSERT_NE(first_controller, nullptr);
  while (!ready) {
    PumpMessage();
  }

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(first_controller.get());
  FlutterDesktopViewControllerProperties props = {100, 100};
  ViewControllerPtr second_controller{
      FlutterDesktopEngineCreateViewController(engine, &props)};
  ASSERT_NE(second_controller, nullptr);
  EXPECT_NE(FlutterDesktopViewControllerGetViewId(second_controller.get()), 0);

  while (true) {
    {
      std::scoped_lock lock{mutex};
      if (view_ids == "View IDs: [0, 1]") {
        break;
      }
    }
    PumpMessage();
  }

  second_controller.reset();
  while (true) {
    {
      std::scoped_lock lock{mutex};
      if (view_ids == "View IDs: [0]") {
        break;
      }
    }
    PumpMessage();
  }
}

TEST_F(ConformancePhase2Test, GetGraphicsAdapterOnViewEngineAndRegistrar) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopViewRef view =
      FlutterDesktopViewControllerGetView(controller.get());
  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine, "gfx_plugin");

  Microsoft::WRL::ComPtr<IDXGIAdapter> view_adapter;
  view_adapter.Attach(FlutterDesktopViewGetGraphicsAdapter(view));
  ASSERT_NE(view_adapter, nullptr);
  DXGI_ADAPTER_DESC view_desc = {};
  EXPECT_TRUE(SUCCEEDED(view_adapter->GetDesc(&view_desc)));

  Microsoft::WRL::ComPtr<IDXGIAdapter> engine_adapter;
  ASSERT_TRUE(FlutterDesktopEngineGetGraphicsAdapter(
      engine, engine_adapter.GetAddressOf()));
  ASSERT_NE(engine_adapter, nullptr);
  DXGI_ADAPTER_DESC engine_desc = {};
  EXPECT_TRUE(SUCCEEDED(engine_adapter->GetDesc(&engine_desc)));

  Microsoft::WRL::ComPtr<IDXGIAdapter> registrar_adapter;
  ASSERT_TRUE(FlutterDesktopPluginRegistrarGetGraphicsAdapter(
      registrar, registrar_adapter.GetAddressOf()));
  ASSERT_NE(registrar_adapter, nullptr);
  DXGI_ADAPTER_DESC registrar_desc = {};
  EXPECT_TRUE(SUCCEEDED(registrar_adapter->GetDesc(&registrar_desc)));

  EXPECT_EQ(view_desc.AdapterLuid.HighPart, engine_desc.AdapterLuid.HighPart);
  EXPECT_EQ(view_desc.AdapterLuid.LowPart, engine_desc.AdapterLuid.LowPart);
  EXPECT_EQ(registrar_desc.AdapterLuid.HighPart,
            engine_desc.AdapterLuid.HighPart);
  EXPECT_EQ(registrar_desc.AdapterLuid.LowPart,
            engine_desc.AdapterLuid.LowPart);
}

TEST_F(ConformancePhase2Test, TextureRegistrarPixelBufferAndD3dLifecycle) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  EnginePtr engine{builder.RunHeadless()};
  ASSERT_NE(engine, nullptr);

  FlutterDesktopPluginRegistrarRef registrar =
      FlutterDesktopEngineGetPluginRegistrar(engine.get(), "tex_plugin");
  FlutterDesktopTextureRegistrarRef tex_registrar =
      FlutterDesktopEngineGetTextureRegistrar(engine.get());
  ASSERT_NE(tex_registrar, nullptr);
  EXPECT_EQ(tex_registrar,
            FlutterDesktopRegistrarGetTextureRegistrar(registrar));

  // Unknown texture type fails with -1.
  FlutterDesktopTextureInfo bad_info = {};
  bad_info.type = static_cast<FlutterDesktopTextureType>(1234);
  EXPECT_EQ(FlutterDesktopTextureRegistrarRegisterExternalTexture(tex_registrar,
                                                                  &bad_info),
            -1);

  // PixelBuffer texture registration, mark frame available, unregister
  // callback.
  FlutterDesktopTextureInfo pixel_info = {};
  pixel_info.type = kFlutterDesktopPixelBufferTexture;
  pixel_info.pixel_buffer_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopPixelBuffer* {
    return nullptr;
  };
  int64_t pixel_tex_id = FlutterDesktopTextureRegistrarRegisterExternalTexture(
      tex_registrar, &pixel_info);
  EXPECT_NE(pixel_tex_id, -1);

  EXPECT_TRUE(FlutterDesktopTextureRegistrarMarkExternalTextureFrameAvailable(
      tex_registrar, pixel_tex_id));

  fml::AutoResetWaitableEvent pixel_unreg_latch;
  FlutterDesktopTextureRegistrarUnregisterExternalTexture(
      tex_registrar, pixel_tex_id,
      [](void* user_data) {
        static_cast<fml::AutoResetWaitableEvent*>(user_data)->Signal();
      },
      &pixel_unreg_latch);
  pixel_unreg_latch.Wait();

  // D3D GPU surface texture registration, mark frame available, unregister.
  FlutterDesktopTextureInfo d3d_info = {};
  d3d_info.type = kFlutterDesktopGpuSurfaceTexture;
  d3d_info.gpu_surface_config.struct_size =
      sizeof(FlutterDesktopGpuSurfaceTextureConfig);
  d3d_info.gpu_surface_config.type =
      kFlutterDesktopGpuSurfaceTypeD3d11Texture2D;
  d3d_info.gpu_surface_config.callback =
      [](size_t width, size_t height,
         void* user_data) -> const FlutterDesktopGpuSurfaceDescriptor* {
    return nullptr;
  };
  int64_t d3d_tex_id = FlutterDesktopTextureRegistrarRegisterExternalTexture(
      tex_registrar, &d3d_info);
  EXPECT_NE(d3d_tex_id, -1);

  EXPECT_TRUE(FlutterDesktopTextureRegistrarMarkExternalTextureFrameAvailable(
      tex_registrar, d3d_tex_id));

  fml::AutoResetWaitableEvent d3d_unreg_latch;
  FlutterDesktopTextureRegistrarUnregisterExternalTexture(
      tex_registrar, d3d_tex_id,
      [](void* user_data) {
        static_cast<fml::AutoResetWaitableEvent*>(user_data)->Signal();
      },
      &d3d_unreg_latch);
  d3d_unreg_latch.Wait();

  // Unregistering an unknown texture ID still invokes completion callback.
  fml::AutoResetWaitableEvent missing_unreg_latch;
  FlutterDesktopTextureRegistrarUnregisterExternalTexture(
      tex_registrar, 12345678,
      [](void* user_data) {
        static_cast<fml::AutoResetWaitableEvent*>(user_data)->Signal();
      },
      &missing_unreg_latch);
  missing_unreg_latch.Wait();
}

TEST_F(ConformancePhase2Test, SetNextFrameCallbackFiresOnPlatformThread) {
  auto& context = GetContext();
  WindowsConfigBuilder builder(context);
  builder.SetDartEntrypoint("drawHelloWorld");

  struct Captures {
    fml::AutoResetWaitableEvent frame_scheduled_latch;
    std::thread::id platform_thread_id;
    bool callback_fired = false;
  } captures;
  captures.platform_thread_id = std::this_thread::get_id();

  context.AddFfiNativeFunction(
      "NotifyFirstFrameScheduled",
      CREATE_FFI_LAMBDA([&]() { captures.frame_scheduled_latch.Signal(); }));

  ViewControllerPtr controller{builder.Run()};
  ASSERT_NE(controller, nullptr);

  FlutterDesktopEngineRef engine =
      FlutterDesktopViewControllerGetEngine(controller.get());
  ASSERT_NE(engine, nullptr);

  FlutterDesktopEngineSetNextFrameCallback(
      engine,
      [](void* user_data) {
        auto* c = static_cast<Captures*>(user_data);
        EXPECT_TRUE(c->frame_scheduled_latch.IsSignaledForTest());
        EXPECT_EQ(std::this_thread::get_id(), c->platform_thread_id);
        c->callback_fired = true;
      },
      &captures);

  while (!captures.callback_fired) {
    PumpMessage();
  }
}

}  // namespace testing
}  // namespace flutter
