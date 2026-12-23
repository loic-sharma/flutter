// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLATFORM_TASK_RUNNER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLATFORM_TASK_RUNNER_H_

#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <variant>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/core/task_runner_window.h"

namespace flutter {
namespace windows_embedder {

using CurrentTimeProc = uint64_t (*)();

// Custom platform-thread task runner integrating with Win32 GetMessage loops
// via TaskRunnerWindow, with deterministic shutdown drain/cancellation.
class PlatformTaskRunner : public TaskRunnerWindow::Delegate {
 public:
  using TaskTimePoint = std::chrono::steady_clock::time_point;
  using TaskExpiredCallback = std::function<void(const FlutterTask*)>;
  using TaskClosure = std::function<void()>;

  PlatformTaskRunner(CurrentTimeProc get_current_time,
                     TaskExpiredCallback on_task_expired);
  ~PlatformTaskRunner() override;

  virtual bool RunsTasksOnCurrentThread() const;

  void PostFlutterTask(FlutterTask flutter_task,
                       uint64_t flutter_target_time_nanos);

  void PostTask(TaskClosure task);

  void PollOnce(std::chrono::milliseconds timeout);

  void RunNowOrPostTask(TaskClosure task) {
    if (RunsTasksOnCurrentThread()) {
      task();
    } else {
      PostTask(std::move(task));
    }
  }

  // Rejects new tasks starting at Engine::Stop() Step 1 while leaving already-
  // queued tasks to drain deterministically in Shutdown() on the platform
  // thread.
  void BeginShutdown();

  // Stops accepting new tasks and drops all pending tasks on the platform
  // thread without executing them so RAII cancellation callbacks run
  // deterministically before engine destruction completes.
  void Shutdown();

  // |TaskRunnerWindow::Delegate|
  std::chrono::nanoseconds ProcessTasks() override;

 protected:
  virtual void WakeUp();

  virtual TaskTimePoint GetCurrentTimeForTask() const {
    return TaskTimePoint::clock::now();
  }

 private:
  using TaskVariant = std::variant<FlutterTask, TaskClosure>;

  struct Task {
    uint64_t order;
    TaskTimePoint fire_time;
    TaskVariant variant;

    struct Comparer {
      bool operator()(const Task& a, const Task& b) const {
        if (a.fire_time == b.fire_time) {
          return a.order > b.order;
        }
        return a.fire_time > b.fire_time;
      }
    };
  };

  void EnqueueTask(Task task);
  TaskTimePoint TimePointFromFlutterTime(
      uint64_t flutter_target_time_nanos) const;

  CurrentTimeProc get_current_time_;
  TaskExpiredCallback on_task_expired_;
  std::mutex task_queue_mutex_;
  std::priority_queue<Task, std::deque<Task>, Task::Comparer> task_queue_;
  bool shutting_down_ = false;
  DWORD main_thread_id_;
  std::shared_ptr<TaskRunnerWindow> task_runner_window_;

  FML_DISALLOW_COPY_AND_ASSIGN(PlatformTaskRunner);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLATFORM_TASK_RUNNER_H_
