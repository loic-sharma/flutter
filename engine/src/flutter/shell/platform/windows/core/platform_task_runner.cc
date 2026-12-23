// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/platform_task_runner.h"

#include <atomic>
#include <utility>
#include <vector>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

PlatformTaskRunner::PlatformTaskRunner(CurrentTimeProc get_current_time,
                                       TaskExpiredCallback on_task_expired)
    : get_current_time_(get_current_time),
      on_task_expired_(std::move(on_task_expired)) {
  main_thread_id_ = ::GetCurrentThreadId();
  task_runner_window_ = TaskRunnerWindow::GetSharedInstance();
  task_runner_window_->AddDelegate(this);
}

PlatformTaskRunner::~PlatformTaskRunner() {
  if (RunsTasksOnCurrentThread()) {
    Shutdown();
  }
  task_runner_window_->RemoveDelegate(this);
}

void PlatformTaskRunner::BeginShutdown() {
  std::lock_guard<std::mutex> lock(task_queue_mutex_);
  shutting_down_ = true;
}

void PlatformTaskRunner::Shutdown() {
  FML_DCHECK(RunsTasksOnCurrentThread());
  std::vector<Task> discarded_tasks;
  {
    std::lock_guard<std::mutex> lock(task_queue_mutex_);
    shutting_down_ = true;
    discarded_tasks.reserve(task_queue_.size());
    while (!task_queue_.empty()) {
      discarded_tasks.push_back(
          std::move(const_cast<Task&>(task_queue_.top())));
      task_queue_.pop();
    }
  }
  task_runner_window_->RemoveDelegate(this);
  // |discarded_tasks| goes out of scope here on the platform thread,
  // triggering RAII cancellation handlers without holding |task_queue_mutex_|.
}

std::chrono::nanoseconds PlatformTaskRunner::ProcessTasks() {
  const TaskTimePoint now = GetCurrentTimeForTask();

  std::vector<Task> expired_tasks;
  {
    std::lock_guard<std::mutex> lock(task_queue_mutex_);
    if (shutting_down_) {
      return std::chrono::nanoseconds::max();
    }
    while (!task_queue_.empty()) {
      const auto& top = task_queue_.top();
      if (top.fire_time > now) {
        break;
      }
      expired_tasks.push_back(task_queue_.top());
      task_queue_.pop();
    }
  }

  for (const auto& task : expired_tasks) {
    if (auto flutter_task = std::get_if<FlutterTask>(&task.variant)) {
      on_task_expired_(flutter_task);
    } else if (auto closure = std::get_if<TaskClosure>(&task.variant)) {
      (*closure)();
    }
  }

  std::lock_guard<std::mutex> lock(task_queue_mutex_);
  if (shutting_down_ || task_queue_.empty()) {
    return std::chrono::nanoseconds::max();
  }
  return task_queue_.top().fire_time - now;
}

PlatformTaskRunner::TaskTimePoint PlatformTaskRunner::TimePointFromFlutterTime(
    uint64_t flutter_target_time_nanos) const {
  const auto now = GetCurrentTimeForTask();
  const auto current_nanos = get_current_time_();
  if (flutter_target_time_nanos >= current_nanos) {
    return now +
           std::chrono::nanoseconds(flutter_target_time_nanos - current_nanos);
  }
  return now -
         std::chrono::nanoseconds(current_nanos - flutter_target_time_nanos);
}

void PlatformTaskRunner::PostFlutterTask(FlutterTask flutter_task,
                                         uint64_t flutter_target_time_nanos) {
  Task task;
  task.fire_time = TimePointFromFlutterTime(flutter_target_time_nanos);
  task.variant = flutter_task;
  EnqueueTask(std::move(task));
}

void PlatformTaskRunner::PostTask(TaskClosure closure) {
  Task task;
  task.fire_time = GetCurrentTimeForTask();
  task.variant = std::move(closure);
  EnqueueTask(std::move(task));
}

void PlatformTaskRunner::PollOnce(std::chrono::milliseconds timeout) {
  task_runner_window_->PollOnce(timeout);
}

void PlatformTaskRunner::EnqueueTask(Task task) {
  static std::atomic_uint64_t sGlobalTaskOrder(0);
  task.order = ++sGlobalTaskOrder;

  {
    std::lock_guard<std::mutex> lock(task_queue_mutex_);
    if (shutting_down_) {
      // Drop outside the lock.
      return;
    }
    task_queue_.push(std::move(task));
  }

  WakeUp();
}

bool PlatformTaskRunner::RunsTasksOnCurrentThread() const {
  return ::GetCurrentThreadId() == main_thread_id_;
}

void PlatformTaskRunner::WakeUp() {
  task_runner_window_->WakeUp();
}

}  // namespace windows_embedder
}  // namespace flutter
