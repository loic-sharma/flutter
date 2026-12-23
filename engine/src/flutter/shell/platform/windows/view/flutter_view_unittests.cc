// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/flutter_view.h"

#include <chrono>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/embedder/test_utils/proc_table_replacement.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/testing/egl/mock_context.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/egl/mock_window_surface.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "flutter/shell/platform/windows/testing/view_modifier.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::AnyNumber;
using ::testing::NiceMock;
using ::testing::Return;

class MockSizingDelegate : public FlutterViewSizingDelegate {
 public:
  MOCK_METHOD(void, DidUpdateViewSize, (size_t, size_t), (override));
  MOCK_METHOD(PhysicalWindowBounds, GetWorkArea, (), (const, override));
};

class FlutterViewV2Test : public flutter::testing::WindowsTest {
 protected:
  std::unique_ptr<Engine> CreateMockEngine(
      std::shared_ptr<MockWindowsProcTable> proc_table = nullptr,
      bool headless_software = true) {
    FlutterWindowsEngineBuilder builder{GetContext()};
    if (proc_table) {
      builder.SetWindowsProcTable(proc_table);
    }
    if (headless_software) {
      builder.SetImpellerSwitch(DisabledImpeller);
    }
    auto engine = builder.Build();
    EngineModifier modifier(engine.get());
    if (headless_software) {
      modifier.SetEGLManager(nullptr);
    }
    modifier.embedder_api().RunsAOTCompiledDartCode = []() { return false; };
    modifier.embedder_api().Run =
        [](size_t, const FlutterRendererConfig*, const FlutterProjectArgs*,
           void*, FLUTTER_API_SYMBOL(FlutterEngine)* engine_out) {
          *engine_out =
              reinterpret_cast<FLUTTER_API_SYMBOL(FlutterEngine)>(0x1);
          return kSuccess;
        };
    modifier.embedder_api().Shutdown = [](FLUTTER_API_SYMBOL(FlutterEngine)) {
      return kSuccess;
    };
    modifier.embedder_api().NotifyDisplayUpdate =
        [](FLUTTER_API_SYMBOL(FlutterEngine), FlutterEngineDisplaysUpdateType,
           const FlutterEngineDisplay*, size_t) { return kSuccess; };
    modifier.embedder_api().UpdateLocales =
        [](FLUTTER_API_SYMBOL(FlutterEngine), const FlutterLocale**, size_t) {
          return kSuccess;
        };
    modifier.embedder_api().SendPlatformMessage =
        [](FLUTTER_API_SYMBOL(FlutterEngine),
           const FlutterPlatformMessage*) -> FlutterEngineResult {
      return kSuccess;
    };
    modifier.embedder_api().SendWindowMetricsEvent = MOCK_ENGINE_PROC(
        SendWindowMetricsEvent, ([](auto, auto) { return kSuccess; }));
    modifier.embedder_api().PostRenderThreadTask = MOCK_ENGINE_PROC(
        PostRenderThreadTask, ([](auto, auto callback, void* user_data) {
          callback(user_data);
          return kSuccess;
        }));
    return engine;
  }
};

}  // namespace

TEST_F(FlutterViewV2Test, SendInitialBoundsOnlyForImplicitView) {
  auto engine = CreateMockEngine();
  EngineModifier modifier(engine.get());
  std::vector<FlutterWindowMetricsEvent> sent_events;
  modifier.embedder_api().SendWindowMetricsEvent = MOCK_ENGINE_PROC(
      SendWindowMetricsEvent,
      ([&sent_events](auto, const FlutterWindowMetricsEvent* event) {
        sent_events.push_back(*event);
        return kSuccess;
      }));
  ASSERT_TRUE(engine->Run());

  auto implicit_win = std::make_unique<NiceMock<MockWindow>>();
  implicit_win->InjectWindowMessage(WM_SIZE, 0, MAKELPARAM(400, 300));
  FlutterView implicit_view(kImplicitViewId, engine.get(),
                            std::move(implicit_win));
  implicit_view.SendInitialBounds();
  ASSERT_EQ(sent_events.size(), 1u);
  EXPECT_EQ(sent_events[0].view_id, kImplicitViewId);
  EXPECT_EQ(sent_events[0].width, 400u);
  EXPECT_EQ(sent_events[0].height, 300u);

  auto secondary_win = std::make_unique<NiceMock<MockWindow>>();
  secondary_win->InjectWindowMessage(WM_SIZE, 0, MAKELPARAM(200, 100));
  FlutterView secondary_view(1, engine.get(), std::move(secondary_win));
  secondary_view.SendInitialBounds();
  EXPECT_EQ(sent_events.size(), 1u);
}

TEST_F(FlutterViewV2Test, WindowSizeChangedSynchronizesWithRasterFrame) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  ON_CALL(*proc_table, DwmFlush()).WillByDefault(Return(S_OK));
  EXPECT_CALL(*proc_table, DwmFlush()).Times(1);

  auto engine = CreateMockEngine(proc_table, /*headless_software=*/false);
  auto mock_egl = std::make_unique<egl::MockManager>();
  auto* mock_egl_ptr = mock_egl.get();
  auto render_ctx = std::make_unique<egl::MockContext>();
  ON_CALL(*mock_egl_ptr, render_context())
      .WillByDefault(Return(render_ctx.get()));
  ON_CALL(*mock_egl_ptr, surface_origin_is_top_left())
      .WillByDefault(Return(false));
  EXPECT_CALL(*mock_egl_ptr, CreateWindowSurface(_, 320, 240))
      .WillOnce([](HWND, size_t, size_t) {
        auto resized = std::make_unique<egl::MockWindowSurface>();
        ON_CALL(*resized, IsValid()).WillByDefault(Return(true));
        ON_CALL(*resized, Destroy()).WillByDefault(Return(true));
        ON_CALL(*resized, MakeCurrent()).WillByDefault(Return(true));
        ON_CALL(*resized, SetVSyncEnabled(_)).WillByDefault(Return(true));
        return resized;
      });

  EngineModifier modifier(engine.get());
  modifier.SetEGLManager(std::move(mock_egl));
  // Disable Impeller so software or mock GL works without real EGL surface.
  // Actually mock_egl_ptr is non-null, so Engine::Run uses OpenGL with
  // mock_egl.
  EXPECT_CALL(*render_ctx, ClearCurrent())
      .Times(AnyNumber())
      .WillRepeatedly(Return(true));

  std::unique_ptr<FlutterView> view;
  fml::AutoResetWaitableEvent metrics_sent;
  modifier.embedder_api().SendWindowMetricsEvent =
      MOCK_ENGINE_PROC(SendWindowMetricsEvent,
                       ([&](auto, const FlutterWindowMetricsEvent* event) {
                         if (event->width == 320 && event->height == 240) {
                           metrics_sent.Signal();
                         }
                         return kSuccess;
                       }));

  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>(proc_table);
  view = std::make_unique<FlutterView>(
      kImplicitViewId, engine.get(), std::move(window), false,
      flutter::BoxConstraints(), nullptr, proc_table);
  auto initial_surface = std::make_unique<egl::MockWindowSurface>();
  ON_CALL(*initial_surface, IsValid()).WillByDefault(Return(true));
  ON_CALL(*initial_surface, Destroy()).WillByDefault(Return(true));
  ViewModifier view_modifier(view.get());
  view_modifier.SetSurface(std::move(initial_surface));

  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    EXPECT_TRUE(view->OnFrameGenerated(320, 240));
    view->OnFramePresented();
  });

  EXPECT_TRUE(view->OnWindowSizeChanged(320, 240));
  raster_thread.join();

  view.reset();
}

TEST_F(FlutterViewV2Test, SizedToContentConstraintsAndDelegate) {
  auto engine = CreateMockEngine();
  ASSERT_TRUE(engine->Run());

  NiceMock<MockSizingDelegate> sizing_delegate;
  EXPECT_CALL(sizing_delegate, GetWorkArea())
      .WillRepeatedly(Return(PhysicalWindowBounds{800, 600}));
  EXPECT_CALL(sizing_delegate, DidUpdateViewSize(250, 120)).Times(1);

  auto window = std::make_unique<NiceMock<MockWindow>>();
  flutter::BoxConstraints constraints(flutter::Size(100, 50),
                                      flutter::Size(1000, 500));
  FlutterView view(kImplicitViewId, engine.get(), std::move(window),
                   /*is_sized_to_content=*/true, constraints, &sizing_delegate);

  flutter::BoxConstraints effective = view.GetConstraints();
  EXPECT_EQ(effective.smallest().width(), 100.0);
  EXPECT_EQ(effective.smallest().height(), 50.0);
  // Width clamped by work area (800 < 1000), height clamped by constraints
  // (500 < 600).
  EXPECT_EQ(effective.biggest().width(), 800.0);
  EXPECT_EQ(effective.biggest().height(), 500.0);

  // Need an EGL surface or RenderSurface resize for OnFrameGenerated in
  // sized-to-content mode.
  auto mock_egl = std::make_unique<egl::MockManager>();
  EXPECT_CALL(*mock_egl, CreateWindowSurface(_, 250, 120))
      .WillOnce([](HWND, size_t, size_t) {
        auto s = std::make_unique<egl::MockWindowSurface>();
        ON_CALL(*s, IsValid()).WillByDefault(Return(true));
        ON_CALL(*s, Destroy()).WillByDefault(Return(true));
        ON_CALL(*s, MakeCurrent()).WillByDefault(Return(true));
        ON_CALL(*s, SetVSyncEnabled(_)).WillByDefault(Return(true));
        return s;
      });
  EngineModifier modifier(engine.get());
  modifier.SetEGLManager(std::move(mock_egl));

  // Recreate view with the mock EGL manager.
  auto window2 = std::make_unique<NiceMock<MockWindow>>();
  FlutterView view2(kImplicitViewId, engine.get(), std::move(window2),
                    /*is_sized_to_content=*/true, constraints,
                    &sizing_delegate);
  auto initial_surface = std::make_unique<egl::MockWindowSurface>();
  ON_CALL(*initial_surface, IsValid()).WillByDefault(Return(true));
  ON_CALL(*initial_surface, Destroy()).WillByDefault(Return(true));
  ViewModifier(&view2).SetSurface(std::move(initial_surface));

  EXPECT_TRUE(view2.OnWindowSizeChanged(250, 120));
  EXPECT_TRUE(view2.OnFrameGenerated(250, 120));
}

TEST_F(FlutterViewV2Test, FirstFrameCallbackFiresOnce) {
  auto engine = CreateMockEngine();
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>();
  EXPECT_CALL(*window, PresentSoftwareBitmap(_, _, _))
      .WillRepeatedly(Return(true));

  FlutterView view(kImplicitViewId, engine.get(), std::move(window));
  int call_count = 0;
  view.SetFirstFrameCallback([&call_count]() { ++call_count; });

  uint32_t pixel = 0xFFFFFFFF;
  EXPECT_TRUE(view.PresentSoftwareBitmap(&pixel, 4, 1));
  EXPECT_TRUE(view.PresentSoftwareBitmap(&pixel, 4, 1));

  engine->task_runner()->PollOnce(std::chrono::milliseconds(10));
  EXPECT_EQ(call_count, 1);
}

TEST_F(FlutterViewV2Test, DwmCompositionToggleUpdatesNeedsVsync) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmIsCompositionEnabled())
      .WillOnce(Return(TRUE))
      .WillOnce(Return(FALSE));

  auto engine = CreateMockEngine(proc_table);
  auto window = std::make_unique<NiceMock<MockWindow>>(proc_table);
  FlutterView view(kImplicitViewId, engine.get(), std::move(window), false,
                   flutter::BoxConstraints(), nullptr, proc_table);

  EXPECT_FALSE(view.NeedsVsync());
  EXPECT_TRUE(view.NeedsVsync());
}

TEST_F(FlutterViewV2Test, DpiChangeMessageSendsUpdatedMetrics) {
  auto engine = CreateMockEngine();
  EngineModifier modifier(engine.get());
  std::vector<FlutterWindowMetricsEvent> sent_events;
  modifier.embedder_api().SendWindowMetricsEvent = MOCK_ENGINE_PROC(
      SendWindowMetricsEvent,
      ([&sent_events](auto, const FlutterWindowMetricsEvent* event) {
        sent_events.push_back(*event);
        return kSuccess;
      }));
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>();
  auto* raw_window = window.get();
  FlutterView view(kImplicitViewId, engine.get(), std::move(window));

  raw_window->InjectWindowMessage(WM_DPICHANGED, MAKEWPARAM(192, 192), 0);
  ASSERT_EQ(sent_events.size(), 1u);
  EXPECT_DOUBLE_EQ(sent_events[0].pixel_ratio, 2.0);
}

TEST_F(FlutterViewV2Test, WindowResizeRace) {
  auto engine = CreateMockEngine(/*proc_table=*/nullptr,
                                 /*headless_software=*/false);
  auto mock_egl = std::make_unique<egl::MockManager>();
  auto surface = std::make_unique<egl::MockWindowSurface>();
  EXPECT_CALL(*surface, IsValid()).WillRepeatedly(Return(true));
  EXPECT_CALL(*surface, Destroy()).WillOnce(Return(true));

  EngineModifier modifier(engine.get());
  modifier.SetEGLManager(std::move(mock_egl));
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>();
  FlutterView view(kImplicitViewId, engine.get(), std::move(window));
  ViewModifier(&view).SetSurface(std::move(surface));

  // Begin a frame before a resize occurs.
  ASSERT_TRUE(view.OnFrameGenerated(100, 100));

  // Inject a resize between OnFrameGenerated and OnFramePresented; times out
  // without crashing.
  EXPECT_FALSE(view.OnWindowSizeChanged(500, 500));

  // Completing the invalidated frame while a resize is pending must not crash.
  view.OnFramePresented();
}

TEST_F(FlutterViewV2Test, WindowResizeInvalidAndMissingSurface) {
  auto engine = CreateMockEngine(/*proc_table=*/nullptr,
                                 /*headless_software=*/false);
  auto mock_egl = std::make_unique<egl::MockManager>();
  EXPECT_CALL(*mock_egl, CreateWindowSurface(_, _, _)).Times(0);

  EngineModifier modifier(engine.get());
  modifier.SetEGLManager(std::move(mock_egl));
  int metrics_count = 0;
  modifier.embedder_api().SendWindowMetricsEvent = MOCK_ENGINE_PROC(
      SendWindowMetricsEvent,
      ([&metrics_count](auto, const FlutterWindowMetricsEvent*) {
        ++metrics_count;
        return kSuccess;
      }));
  ASSERT_TRUE(engine->Run());

  // Without surface: OnWindowSizeChanged sends metrics immediately without
  // blocking.
  FlutterView view_without_surface(kImplicitViewId, engine.get(),
                                   std::make_unique<NiceMock<MockWindow>>());
  EXPECT_TRUE(view_without_surface.OnWindowSizeChanged(500, 500));
  EXPECT_EQ(metrics_count, 1);

  // With invalid surface: OnWindowSizeChanged also succeeds immediately.
  auto invalid_surface = std::make_unique<egl::MockWindowSurface>();
  EXPECT_CALL(*invalid_surface, IsValid()).WillRepeatedly(Return(false));
  EXPECT_CALL(*invalid_surface, Destroy()).WillOnce(Return(false));
  FlutterView view_invalid_surface(1, engine.get(),
                                   std::make_unique<NiceMock<MockWindow>>());
  ViewModifier(&view_invalid_surface).SetSurface(std::move(invalid_surface));
  EXPECT_TRUE(view_invalid_surface.OnWindowSizeChanged(500, 500));
  EXPECT_EQ(metrics_count, 2);
}

TEST_F(FlutterViewV2Test, WindowRepaintSchedulesFrameWhenIdle) {
  auto engine = CreateMockEngine();
  EngineModifier modifier(engine.get());
  int schedule_count = 0;
  modifier.embedder_api().ScheduleFrame =
      MOCK_ENGINE_PROC(ScheduleFrame, ([&schedule_count](auto) {
                         ++schedule_count;
                         return kSuccess;
                       }));
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>();
  auto* raw_window = window.get();
  FlutterView view(kImplicitViewId, engine.get(), std::move(window));

  raw_window->InjectWindowMessage(WM_PAINT, 0, 0);
  EXPECT_EQ(schedule_count, 1);
}

TEST_F(FlutterViewV2Test, VSyncStartupAndDwmCompositionUpdates) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmIsCompositionEnabled())
      .WillOnce(Return(TRUE))
      .WillOnce(Return(FALSE))
      .WillOnce(Return(TRUE));

  auto engine = CreateMockEngine(proc_table, /*headless_software=*/false);
  auto mock_egl = std::make_unique<egl::MockManager>();
  auto surface = std::make_unique<egl::MockWindowSurface>();
  auto* surface_ptr = surface.get();
  egl::MockContext render_context;

  ON_CALL(*mock_egl, render_context()).WillByDefault(Return(&render_context));
  ON_CALL(render_context, ClearCurrent()).WillByDefault(Return(true));
  EXPECT_CALL(*mock_egl, CreateWindowSurface(_, _, _))
      .WillOnce(Return(std::move(surface)));
  EXPECT_CALL(*surface_ptr, IsValid()).WillRepeatedly(Return(true));
  EXPECT_CALL(*surface_ptr, MakeCurrent()).WillRepeatedly(Return(true));
  EXPECT_CALL(*surface_ptr, SetVSyncEnabled(false))
      .Times(2)
      .WillRepeatedly(Return(true));
  EXPECT_CALL(*surface_ptr, SetVSyncEnabled(true))
      .Times(1)
      .WillOnce(Return(true));
  EXPECT_CALL(*surface_ptr, Destroy()).Times(1);

  EngineModifier modifier(engine.get());
  modifier.SetEGLManager(std::move(mock_egl));
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>(proc_table);
  FlutterView view(kImplicitViewId, engine.get(), std::move(window), false,
                   flutter::BoxConstraints(), nullptr, proc_table);
  // Register view so Engine::OnDwmCompositionChanged reaches it.
  engine->view_registry()->RegisterView(kImplicitViewId, &view);

  EXPECT_TRUE(view.CreateRenderSurface());
  engine->OnDwmCompositionChanged();
  engine->OnDwmCompositionChanged();
  view.DestroyRenderSurface();
  engine->view_registry()->UnregisterView(kImplicitViewId);
}

TEST_F(FlutterViewV2Test, WmSetFocusAndKillFocusSendViewFocusEvents) {
  auto engine = CreateMockEngine();
  EngineModifier modifier(engine.get());
  std::vector<FlutterViewFocusEvent> focus_events;
  modifier.embedder_api().SendViewFocusEvent = MOCK_ENGINE_PROC(
      SendViewFocusEvent,
      ([&focus_events](auto, const FlutterViewFocusEvent* event) {
        focus_events.push_back(*event);
        return kSuccess;
      }));
  ASSERT_TRUE(engine->Run());

  auto window = std::make_unique<NiceMock<MockWindow>>();
  auto* raw_window = window.get();
  FlutterView view(kImplicitViewId, engine.get(), std::move(window));

  raw_window->InjectWindowMessage(WM_SETFOCUS, 0, 0);
  raw_window->InjectWindowMessage(WM_KILLFOCUS, 0, 0);

  ASSERT_EQ(focus_events.size(), 2u);
  EXPECT_EQ(focus_events[0].view_id, kImplicitViewId);
  EXPECT_EQ(focus_events[0].state, FlutterViewFocusState::kFocused);
  EXPECT_EQ(focus_events[0].direction, FlutterViewFocusDirection::kUndefined);
  EXPECT_EQ(focus_events[1].view_id, kImplicitViewId);
  EXPECT_EQ(focus_events[1].state, FlutterViewFocusState::kUnfocused);
  EXPECT_EQ(focus_events[1].direction, FlutterViewFocusDirection::kUndefined);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
