// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/resize_coordinator.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

using ::testing::NiceMock;
using ::testing::Return;

namespace {

uint64_t NowNanos() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

}  // namespace

TEST(ResizeCoordinatorTest, ShouldSyncResizeGuards) {
  EXPECT_FALSE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/true, /*has_valid_surface=*/true, 100, 100, 200,
      200));
  EXPECT_FALSE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/false, /*has_valid_surface=*/false, 100, 100, 200,
      200));
  EXPECT_FALSE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/false, /*has_valid_surface=*/true, 100, 100, 0,
      200));
  EXPECT_FALSE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/false, /*has_valid_surface=*/true, 100, 100, 200,
      0));
  EXPECT_FALSE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/false, /*has_valid_surface=*/true, 100, 100, 100,
      100));
  EXPECT_TRUE(ResizeCoordinator::ShouldSyncResize(
      /*is_sized_to_content=*/false, /*has_valid_surface=*/true, 100, 100, 200,
      100));
}

TEST(ResizeCoordinatorTest, MergedThreadPollOnceWakeupCompletesResize) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).WillOnce(Return(S_OK));

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});

  size_t resized_width = 0;
  size_t resized_height = 0;
  ResizeCoordinator coordinator(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&task_runner](std::chrono::milliseconds timeout) {
        task_runner.PollOnce(timeout);
      },
      [&](size_t width, size_t height) {
        resized_width = width;
        resized_height = height;
        return true;
      });

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    EXPECT_TRUE(coordinator.OnFrameGenerated(500, 400));
    EXPECT_EQ(coordinator.state(), ResizeState::kFrameGenerated);
    coordinator.OnFramePresented();
  });

  bool result = coordinator.BeginResizeAndWait(
      500, 400, [&]() { metrics_sent.Signal(); });
  raster_thread.join();

  EXPECT_TRUE(result);
  EXPECT_EQ(resized_width, 500u);
  EXPECT_EQ(resized_height, 400u);
  EXPECT_EQ(coordinator.state(), ResizeState::kDone);
  EXPECT_FALSE(coordinator.IsResizePending());
}

TEST(ResizeCoordinatorTest, EmptyFrameWakeupCompletesResize) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).WillOnce(Return(S_OK));

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});

  size_t resized_width = 0;
  size_t resized_height = 0;
  ResizeCoordinator coordinator(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&task_runner](std::chrono::milliseconds timeout) {
        task_runner.PollOnce(timeout);
      },
      [&](size_t width, size_t height) {
        resized_width = width;
        resized_height = height;
        return true;
      });

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    EXPECT_TRUE(coordinator.OnEmptyFrameGenerated());
    coordinator.OnFramePresented();
  });

  bool result = coordinator.BeginResizeAndWait(
      640, 360, [&]() { metrics_sent.Signal(); });
  raster_thread.join();

  EXPECT_TRUE(result);
  EXPECT_EQ(resized_width, 640u);
  EXPECT_EQ(resized_height, 360u);
  EXPECT_EQ(coordinator.state(), ResizeState::kDone);
}

TEST(ResizeCoordinatorTest, MismatchedSizeFrameIgnoredUntilTargetMatches) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).WillOnce(Return(S_OK));

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});
  int resize_calls = 0;
  ResizeCoordinator coordinator(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&task_runner](std::chrono::milliseconds timeout) {
        task_runner.PollOnce(timeout);
      },
      [&](size_t, size_t) {
        ++resize_calls;
        return true;
      });

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    // Stale frame size must not complete resize.
    EXPECT_FALSE(coordinator.OnFrameGenerated(300, 300));
    EXPECT_EQ(coordinator.state(), ResizeState::kResizeStarted);
    coordinator.OnFramePresented();
    EXPECT_EQ(coordinator.state(), ResizeState::kResizeStarted);

    // Matching frame size completes resize.
    EXPECT_TRUE(coordinator.OnFrameGenerated(500, 500));
    coordinator.OnFramePresented();
  });

  bool result = coordinator.BeginResizeAndWait(
      500, 500, [&]() { metrics_sent.Signal(); });
  raster_thread.join();

  EXPECT_TRUE(result);
  EXPECT_EQ(resize_calls, 1);
}

TEST(ResizeCoordinatorTest,
     TimeoutReturnsFalseAndSurvivesSpuriousWakeupsAndLateDestroy) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).Times(0);

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});
  int poll_count = 0;
  auto coordinator = std::make_unique<ResizeCoordinator>(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&](std::chrono::milliseconds remaining) {
        ++poll_count;
        EXPECT_LE(remaining.count(), 25);
        // Simulate spurious wakeup after short sleep.
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        task_runner.PollOnce(std::chrono::milliseconds(1));
      },
      [](size_t, size_t) { return true; }, std::chrono::milliseconds(25));

  const auto start = std::chrono::steady_clock::now();
  bool result = coordinator->BeginResizeAndWait(800, 600, []() {});
  const auto elapsed = std::chrono::steady_clock::now() - start;

  EXPECT_FALSE(result);
  EXPECT_GE(poll_count, 1);
  EXPECT_LT(elapsed, std::chrono::milliseconds(500));

  // Late OnFramePresented + queued wakeup after coordinator destruction must
  // not UAF.
  EXPECT_TRUE(coordinator->OnFrameGenerated(800, 600));
  coordinator.reset();
  task_runner.Shutdown();
}

TEST(ResizeCoordinatorTest, RealTaskRunnerSpuriousWmNullWakeupsAndTimeout) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).Times(0);

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});
  std::atomic<int> poll_calls{0};
  ResizeCoordinator coordinator(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&](std::chrono::milliseconds remaining) {
        ++poll_calls;
        task_runner.PollOnce(remaining);
      },
      [](size_t, size_t) { return true; }, std::chrono::milliseconds(45));

  // Hammer the real TaskRunnerWindow with spurious WM_NULL wakeups from a
  // background thread so PollOnce wakes repeatedly before the deadline.
  std::atomic<bool> stop_spurious{false};
  std::atomic<int> spurious_tasks_run{0};
  std::thread spurious_thread([&]() {
    while (!stop_spurious.load()) {
      task_runner.PostTask([&]() { ++spurious_tasks_run; });
      TaskRunnerWindow::GetSharedInstance()->WakeUp();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  });

  const auto start = std::chrono::steady_clock::now();
  bool result = coordinator.BeginResizeAndWait(700, 500, []() {});
  const auto elapsed = std::chrono::steady_clock::now() - start;

  stop_spurious.store(true);
  spurious_thread.join();

  EXPECT_FALSE(result);
  EXPECT_GE(poll_calls.load(), 2);
  EXPECT_GE(spurious_tasks_run.load(), 1);
  EXPECT_GE(elapsed, std::chrono::milliseconds(30));
  EXPECT_LT(elapsed, std::chrono::milliseconds(500));

  task_runner.Shutdown();
}

TEST(ResizeCoordinatorTest, SpuriousWakeupFollowedByMatchingFrameCompletes) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).WillOnce(Return(S_OK));

  PlatformTaskRunner task_runner(NowNanos, [](const FlutterTask*) {});
  std::atomic<int> poll_calls{0};
  ResizeCoordinator coordinator(
      proc_table,
      [&task_runner](fml::closure fn) { task_runner.PostTask(std::move(fn)); },
      [&](std::chrono::milliseconds remaining) {
        ++poll_calls;
        task_runner.PollOnce(remaining);
      },
      [](size_t, size_t) { return true; }, std::chrono::milliseconds(500));

  fml::AutoResetWaitableEvent metrics_sent;
  std::thread raster_thread([&]() {
    metrics_sent.Wait();
    // First trigger spurious WM_NULL wakeups via no-op platform tasks.
    task_runner.PostTask([]() {});
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    task_runner.PostTask([]() {});
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    // Then generate and present the matching frame.
    EXPECT_TRUE(coordinator.OnFrameGenerated(420, 310));
    coordinator.OnFramePresented();
  });

  bool result = coordinator.BeginResizeAndWait(
      420, 310, [&]() { metrics_sent.Signal(); });
  raster_thread.join();

  EXPECT_TRUE(result);
  EXPECT_EQ(coordinator.state(), ResizeState::kDone);
  EXPECT_GE(poll_calls.load(), 2);
  task_runner.Shutdown();
}

TEST(ResizeCoordinatorTest, ImmediatePresentationBeforePollSkipsWait) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, DwmFlush()).WillOnce(Return(S_OK));

  int poll_calls = 0;
  ResizeCoordinator coordinator(
      proc_table, [](fml::closure fn) { fn(); },
      [&](std::chrono::milliseconds) { ++poll_calls; },
      [](size_t, size_t) { return true; }, std::chrono::milliseconds(50));

  bool result = coordinator.BeginResizeAndWait(300, 200, [&]() {
    EXPECT_TRUE(coordinator.OnFrameGenerated(300, 200));
    coordinator.OnFramePresented();
  });

  EXPECT_TRUE(result);
  EXPECT_EQ(poll_calls, 0);
  EXPECT_EQ(coordinator.state(), ResizeState::kDone);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
