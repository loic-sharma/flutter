// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/platform_task_runner.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/task_runner_window.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

class MockTaskRunner : public PlatformTaskRunner {
 public:
  MockTaskRunner(CurrentTimeProc get_current_time,
                 const TaskExpiredCallback& on_task_expired)
      : PlatformTaskRunner(get_current_time, on_task_expired) {}

  bool RunsTasksOnCurrentThread() const override { return true; }

  void SimulateTimerAwake() { ProcessTasks(); }

 protected:
  void WakeUp() override {}

  TaskTimePoint GetCurrentTimeForTask() const override {
    return TaskTimePoint(
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::nanoseconds(10000)));
  }

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockTaskRunner);
};

uint64_t MockGetCurrentTime() {
  return 10000;
}

}  // namespace

class TestTaskRunnerWindow : public TaskRunnerWindow {
 public:
  TestTaskRunnerWindow() : TaskRunnerWindow() {}
};

TEST(PlatformTaskRunnerTest, ExecutesTasksInOrder) {
  std::vector<uint64_t> executed_task_order;
  MockTaskRunner runner(MockGetCurrentTime,
                        [&executed_task_order](const FlutterTask* task) {
                          executed_task_order.push_back(task->task);
                        });

  uint64_t time_now = MockGetCurrentTime();
  runner.PostFlutterTask(FlutterTask{nullptr, 1}, time_now);
  runner.PostFlutterTask(FlutterTask{nullptr, 2}, time_now);
  runner.PostTask(
      [&executed_task_order]() { executed_task_order.push_back(3); });
  runner.PostTask(
      [&executed_task_order]() { executed_task_order.push_back(4); });

  runner.SimulateTimerAwake();

  std::vector<uint64_t> expected{1, 2, 3, 4};
  EXPECT_EQ(executed_task_order, expected);
}

TEST(PlatformTaskRunnerTest, ExecutesOnlyExpiredTasks) {
  std::set<uint64_t> executed_tasks;
  MockTaskRunner runner(MockGetCurrentTime,
                        [&executed_tasks](const FlutterTask* task) {
                          executed_tasks.insert(task->task);
                        });

  runner.PostFlutterTask(FlutterTask{nullptr, 1}, 0);
  runner.PostFlutterTask(FlutterTask{nullptr, 2}, MockGetCurrentTime() * 2);

  runner.SimulateTimerAwake();

  std::set<uint64_t> expected{1};
  EXPECT_EQ(executed_tasks, expected);
}

TEST(PlatformTaskRunnerTest, ShutdownDiscardsPendingTasksWithoutRunning) {
  bool executed = false;
  bool canceled = false;

  struct CancelGuard {
    explicit CancelGuard(bool* c) : canceled(c) {}
    bool* canceled;
    bool invoked = false;
    ~CancelGuard() {
      if (!invoked && canceled) {
        *canceled = true;
      }
    }
    FML_DISALLOW_COPY_AND_ASSIGN(CancelGuard);
  };

  MockTaskRunner runner(MockGetCurrentTime, [](const FlutterTask*) {});
  auto guard = std::make_shared<CancelGuard>(&canceled);
  runner.PostTask([guard, &executed]() {
    guard->invoked = true;
    executed = true;
  });
  guard.reset();

  runner.Shutdown();

  EXPECT_FALSE(executed);
  EXPECT_TRUE(canceled);

  // Subsequent posts after Shutdown() are rejected cleanly.
  bool post_shutdown_executed = false;
  runner.PostTask(
      [&post_shutdown_executed]() { post_shutdown_executed = true; });
  runner.SimulateTimerAwake();
  EXPECT_FALSE(post_shutdown_executed);
}

TEST(PlatformTaskRunnerTest, TimerThreadDoesNotCancelEarlierScheduledTasks) {
  std::atomic_bool signaled = false;
  std::optional<std::chrono::high_resolution_clock::time_point> callback_time;
  TimerThread timer_thread([&]() {
    callback_time = std::chrono::high_resolution_clock::now();
    signaled = true;
  });
  timer_thread.Start();
  auto now = std::chrono::high_resolution_clock::now();
  timer_thread.ScheduleAt(now + std::chrono::milliseconds(20));
  timer_thread.ScheduleAt(now + std::chrono::seconds(10));

  while (!signaled.load()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  EXPECT_TRUE(callback_time.has_value());
  EXPECT_GE(*callback_time, now + std::chrono::milliseconds(20));

  timer_thread.Stop();
}

TEST(PlatformTaskRunnerTest, EmptyTaskRunnerReturnsNanoSecondsMax) {
  PlatformTaskRunner runner(MockGetCurrentTime, [](const FlutterTask*) {});
  EXPECT_EQ(runner.ProcessTasks(), std::chrono::nanoseconds::max());
}

TEST(PlatformTaskRunnerTest, TaskRunnerWindowCoalescesWakeUpMessages) {
  class Delegate : public TaskRunnerWindow::Delegate {
   public:
    std::chrono::nanoseconds ProcessTasks() override {
      ++process_tasks_call_count;
      return std::chrono::nanoseconds::max();
    }
    int process_tasks_call_count = 0;
  };

  Delegate delegate;
  TestTaskRunnerWindow window;
  window.AddDelegate(&delegate);

  window.WakeUp();
  window.WakeUp();

  ::MSG msg;
  while (::PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
    ::TranslateMessage(&msg);
    ::DispatchMessage(&msg);
  }

  EXPECT_EQ(delegate.process_tasks_call_count, 1);
  window.RemoveDelegate(&delegate);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
