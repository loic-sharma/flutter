// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/render_surface_manager.h"

#include <chrono>
#include <memory>
#include <thread>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/embedder/test_utils/proc_table_replacement.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"
#include "flutter/shell/platform/windows/testing/egl/mock_context.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_window_surface.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

namespace {

FlutterProjectBundle GetTestProject() {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"C:\\foo\\flutter_assets";
  properties.icu_data_path = L"C:\\foo\\icudtl.dat";
  properties.aot_library_path = L"C:\\foo\\aot.so";
  properties.impeller_switch = DefaultImpeller;

  return FlutterProjectBundle{properties};
}

class MockFlutterWindowsEngine : public FlutterWindowsEngine {
 public:
  explicit MockFlutterWindowsEngine(
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr)
      : FlutterWindowsEngine(GetTestProject(), std::move(windows_proc_table)) {}

  MOCK_METHOD(bool, running, (), (const, override));
  MOCK_METHOD(bool, Stop, (), (override));
  MOCK_METHOD(void, RemoveView, (FlutterViewId view_id), (override));
  MOCK_METHOD(bool, PostRasterThreadTask, (fml::closure), (const, override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockFlutterWindowsEngine);
};

class MockSizingDelegate : public FlutterWindowsViewSizingDelegate {
 public:
  MOCK_METHOD(void,
              DidUpdateViewSize,
              (int32_t width, int32_t height),
              (override));
  MOCK_METHOD(WindowRect, GetWorkArea, (), (const, override));
};

std::unique_ptr<egl::MockWindowSurface> CreateMockSurface() {
  auto surface = std::make_unique<NiceMock<egl::MockWindowSurface>>();
  ON_CALL(*surface, IsValid).WillByDefault(Return(true));
  ON_CALL(*surface, MakeCurrent).WillByDefault(Return(true));
  ON_CALL(*surface, SetVSyncEnabled).WillByDefault(Return(true));
  ON_CALL(*surface, Destroy).WillByDefault(Return(true));
  return surface;
}

}  // namespace

TEST(RenderSurfaceManagerTest, SurfaceWillUpdate) {
  EXPECT_FALSE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 100, 100));
  EXPECT_FALSE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 0, 100));
  EXPECT_FALSE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 100, 0));
  EXPECT_FALSE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 0, 0));
  EXPECT_TRUE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 200, 100));
  EXPECT_TRUE(RenderSurfaceManager::SurfaceWillUpdate(100, 100, 100, 200));
  EXPECT_TRUE(RenderSurfaceManager::SurfaceWillUpdate(0, 0, 200, 200));
}

TEST(RenderSurfaceManagerTest, NeedsVsyncMatchesDwmComposition) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });

  EXPECT_CALL(*proc_table, DwmIsCompositionEnabled).WillOnce(Return(true));
  EXPECT_FALSE(manager.NeedsVsync());

  EXPECT_CALL(*proc_table, DwmIsCompositionEnabled).WillOnce(Return(false));
  EXPECT_TRUE(manager.NeedsVsync());
}

TEST(RenderSurfaceManagerTest, DestroyRenderSurfaceRespectsEngineRunningState) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);

  // When not running, surface is destroyed synchronously without posting.
  {
    auto surface = CreateMockSurface();
    auto* surface_ptr = surface.get();
    EXPECT_CALL(engine, running).WillOnce(Return(false));
    EXPECT_CALL(engine, PostRasterThreadTask).Times(0);
    EXPECT_CALL(*surface_ptr, Destroy).WillOnce(Return(true));

    RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });
    manager.SetSurfaceForTesting(std::move(surface));
    manager.DestroyRenderSurface();
    EXPECT_EQ(manager.surface(), nullptr);
  }

  // When running, destruction is posted to the raster thread.
  {
    auto surface = CreateMockSurface();
    auto* surface_ptr = surface.get();
    EXPECT_CALL(engine, running).WillOnce(Return(true));
    EXPECT_CALL(engine, PostRasterThreadTask)
        .WillOnce([](fml::closure callback) {
          callback();
          return true;
        });
    EXPECT_CALL(*surface_ptr, Destroy).WillOnce(Return(true));

    RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });
    manager.SetSurfaceForTesting(std::move(surface));
    manager.DestroyRenderSurface();
    EXPECT_EQ(manager.surface(), nullptr);
  }
}

TEST(RenderSurfaceManagerTest, ResizeStartFrameGeneratedFramePresentedFlow) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  EngineModifier modifier(&engine);

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  egl::MockContext render_context;
  ON_CALL(render_context, ClearCurrent).WillByDefault(Return(true));
  ON_CALL(*egl_manager, render_context).WillByDefault(Return(&render_context));
  ON_CALL(*egl_manager, CreateWindowSurface)
      .WillByDefault([](HWND, size_t, size_t) { return CreateMockSurface(); });
  modifier.SetEGLManager(std::move(egl_manager));

  ON_CALL(engine, running).WillByDefault(Return(true));
  ON_CALL(engine, PostRasterThreadTask).WillByDefault([](fml::closure task) {
    task();
    return true;
  });
  ON_CALL(*proc_table, DwmIsCompositionEnabled).WillByDefault(Return(true));
  EXPECT_CALL(*proc_table, DwmFlush).WillOnce(Return(S_OK));

  int schedule_frame_calls = 0;
  modifier.embedder_api().ScheduleFrame =
      MOCK_ENGINE_PROC(ScheduleFrame, ([&schedule_frame_calls](auto) {
                         ++schedule_frame_calls;
                         return kSuccess;
                       }));

  RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });
  manager.CreateRenderSurface(100, 100);
  ASSERT_NE(manager.surface(), nullptr);

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    // ForceRedraw must be suppressed while a resize is pending.
    manager.ForceRedraw();
    // Mismatched dimensions should be rejected while resize is pending.
    EXPECT_FALSE(manager.OnFrameGenerated(300, 300, false));
    // Matching dimensions advance resize to kFrameGenerated.
    EXPECT_TRUE(manager.OnFrameGenerated(500, 400, false));
    manager.OnFramePresented();
  });

  EXPECT_TRUE(
      manager.OnWindowSizeChanged(500, 400, [&]() { metrics_sent.Signal(); }));
  raster_thread.join();

  EXPECT_EQ(schedule_frame_calls, 0);
  manager.ForceRedraw();
  EXPECT_EQ(schedule_frame_calls, 1);
}

TEST(RenderSurfaceManagerTest, TimeoutResetsResizeStateAndRecoversForceRedraw) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  EngineModifier modifier(&engine);

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  ON_CALL(*egl_manager, CreateWindowSurface)
      .WillByDefault([](HWND, size_t, size_t) { return CreateMockSurface(); });
  modifier.SetEGLManager(std::move(egl_manager));

  // Ensure DwmFlush is NOT called if OnFramePresented runs after a timeout.
  EXPECT_CALL(*proc_table, DwmFlush).Times(0);

  int schedule_frame_calls = 0;
  modifier.embedder_api().ScheduleFrame =
      MOCK_ENGINE_PROC(ScheduleFrame, ([&schedule_frame_calls](auto) {
                         ++schedule_frame_calls;
                         return kSuccess;
                       }));

  RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });
  manager.SetSurfaceForTesting(CreateMockSurface());

  bool metrics_sent = false;
  EXPECT_FALSE(
      manager.OnWindowSizeChanged(640, 480, [&]() { metrics_sent = true; }));
  EXPECT_TRUE(metrics_sent);

  // ForceRedraw must not remain permanently blocked after timeout.
  manager.ForceRedraw();
  EXPECT_EQ(schedule_frame_calls, 1);

  // Late OnFramePresented should see ResizeState::kDone and return safely.
  manager.OnFramePresented();
}

TEST(RenderSurfaceManagerTest, EarlyWakeupRespectsRemainingTimeout) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  EngineModifier modifier(&engine);

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  modifier.SetEGLManager(std::move(egl_manager));

  RenderSurfaceManager manager(&engine, proc_table, []() { return nullptr; });
  manager.SetSurfaceForTesting(CreateMockSurface());

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread waker([&]() {
    metrics_sent.Wait();
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    // Wake PollOnce without completing the resize.
    engine.task_runner()->PostTask([] {});
  });

  const auto start = std::chrono::steady_clock::now();
  EXPECT_FALSE(
      manager.OnWindowSizeChanged(640, 480, [&]() { metrics_sent.Signal(); }));
  const auto elapsed = std::chrono::steady_clock::now() - start;
  waker.join();

  // Should complete around the 100ms timeout rather than waiting 2x timeout.
  EXPECT_GE(elapsed, std::chrono::milliseconds(90));
  EXPECT_LT(elapsed, std::chrono::milliseconds(190));
}

TEST(RenderSurfaceManagerTest, OnFramePresentedFlushSafetyOnDestruction) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  EngineModifier modifier(&engine);

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  ON_CALL(*egl_manager, CreateWindowSurface)
      .WillByDefault([](HWND, size_t, size_t) { return CreateMockSurface(); });
  modifier.SetEGLManager(std::move(egl_manager));

  auto manager = std::make_unique<RenderSurfaceManager>(
      &engine, proc_table, []() { return nullptr; });
  manager->SetSurfaceForTesting(CreateMockSurface());

  fml::AutoResetWaitableEvent metrics_sent;
  fml::AutoResetWaitableEvent resize_finished;
  EXPECT_CALL(*proc_table, DwmFlush).WillOnce([&]() {
    // Wait until OnWindowSizeChanged has exited on the main thread, then
    // destroy |manager| while OnFramePresented is still inside DwmFlush.
    resize_finished.Wait();
    manager.reset();
    return S_OK;
  });

  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    EXPECT_TRUE(manager->OnFrameGenerated(500, 500, false));
    manager->OnFramePresented();
  });

  EXPECT_TRUE(
      manager->OnWindowSizeChanged(500, 500, [&]() { metrics_sent.Signal(); }));
  resize_finished.Signal();
  raster_thread.join();

  EXPECT_EQ(manager, nullptr);
}

TEST(RenderSurfaceManagerTest, SizedToContentWithNullAndNonNullSizingDelegate) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);
  EngineModifier modifier(&engine);

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  ON_CALL(*egl_manager, CreateWindowSurface)
      .WillByDefault([](HWND, size_t, size_t) { return CreateMockSurface(); });
  modifier.SetEGLManager(std::move(egl_manager));

  // Null sizing_delegate must not crash when is_sized_to_content is true.
  {
    RenderSurfaceManager manager(
        &engine, proc_table, []() { return nullptr; },
        /*sizing_delegate=*/nullptr);
    manager.SetSurfaceForTesting(CreateMockSurface());
    EXPECT_TRUE(
        manager.OnFrameGenerated(320, 240, /*is_sized_to_content=*/true));
  }

  // Non-null sizing_delegate receives DidUpdateViewSize.
  {
    MockSizingDelegate sizing_delegate;
    EXPECT_CALL(sizing_delegate, DidUpdateViewSize(320, 240)).Times(1);
    RenderSurfaceManager manager(
        &engine, proc_table, []() { return nullptr; }, &sizing_delegate);
    manager.SetSurfaceForTesting(CreateMockSurface());
    EXPECT_TRUE(
        manager.OnFrameGenerated(320, 240, /*is_sized_to_content=*/true));
  }
}

TEST(RenderSurfaceManagerTest,
     SizedToContentOnFrameGeneratedReturnsFalseWithoutValidSurface) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  NiceMock<MockFlutterWindowsEngine> engine(proc_table);

  // Null surface returns false without crashing or calling ResizeRenderSurface.
  {
    MockSizingDelegate sizing_delegate;
    EXPECT_CALL(sizing_delegate, DidUpdateViewSize).Times(0);
    RenderSurfaceManager manager(
        &engine, proc_table, []() { return nullptr; }, &sizing_delegate);
    EXPECT_FALSE(
        manager.OnFrameGenerated(300, 200, /*is_sized_to_content=*/true));
  }

  // Invalid surface returns false without crashing or calling
  // ResizeRenderSurface.
  {
    MockSizingDelegate sizing_delegate;
    EXPECT_CALL(sizing_delegate, DidUpdateViewSize).Times(0);
    auto invalid_surface = std::make_unique<NiceMock<egl::MockWindowSurface>>();
    ON_CALL(*invalid_surface, IsValid).WillByDefault(Return(false));
    ON_CALL(*invalid_surface, Destroy).WillByDefault(Return(true));

    RenderSurfaceManager manager(
        &engine, proc_table, []() { return nullptr; }, &sizing_delegate);
    manager.SetSurfaceForTesting(std::move(invalid_surface));
    EXPECT_FALSE(
        manager.OnFrameGenerated(300, 200, /*is_sized_to_content=*/true));
  }
}

}  // namespace testing
}  // namespace flutter
