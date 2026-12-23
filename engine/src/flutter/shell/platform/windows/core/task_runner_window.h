// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_TASK_RUNNER_WINDOW_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_TASK_RUNNER_WINDOW_H_

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "flutter/fml/macros.h"

namespace flutter {
namespace windows_embedder {

namespace testing {
class TestTaskRunnerWindow;
}

// High-resolution background timer thread used to schedule TaskRunnerWindow
// wakeups accurately.
class TimerThread {
 public:
  explicit TimerThread(std::function<void()> callback);
  ~TimerThread();

  void Start();
  void Stop();

  void ScheduleAt(
      std::chrono::time_point<std::chrono::high_resolution_clock> time_point);

 private:
  void TimerThreadMain();

  std::mutex mutex_;
  std::condition_variable cv_;
  std::function<void()> callback_;
  uint64_t schedule_counter_ = 0;
  std::chrono::time_point<std::chrono::high_resolution_clock> next_fire_time_;
  std::optional<std::thread> thread_;

  FML_DISALLOW_COPY_AND_ASSIGN(TimerThread);
};

// Hidden message-only HWND responsible for processing Flutter tasks on the
// platform thread.
class TaskRunnerWindow {
 public:
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Executes expired tasks and returns duration until the next deadline, or
    // std::chrono::nanoseconds::max() if none.
    virtual std::chrono::nanoseconds ProcessTasks() = 0;
  };

  static std::shared_ptr<TaskRunnerWindow> GetSharedInstance();

  ~TaskRunnerWindow();

  void WakeUp();
  void AddDelegate(Delegate* delegate);
  void RemoveDelegate(Delegate* delegate);
  void PollOnce(std::chrono::milliseconds timeout);

 private:
  friend class testing::TestTaskRunnerWindow;
  TaskRunnerWindow();

  void ProcessTasks();
  void SetTimer(std::chrono::nanoseconds when);
  WNDCLASS RegisterWindowClass();

  LRESULT HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) noexcept;

  static LRESULT CALLBACK WndProc(HWND window,
                                  UINT message,
                                  WPARAM wparam,
                                  LPARAM lparam) noexcept;

  void OnTimer();

  HWND window_handle_ = nullptr;
  std::wstring window_class_name_;
  std::vector<Delegate*> delegates_;
  DWORD thread_id_ = 0;
  TimerThread timer_thread_;
  std::atomic_bool wake_up_posted_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(TaskRunnerWindow);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_TASK_RUNNER_WINDOW_H_
