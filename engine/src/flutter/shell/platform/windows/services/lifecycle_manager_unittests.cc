// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/lifecycle_manager.h"

#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;

class TestLifecycleDelegate : public LifecycleDelegate {
 public:
  explicit TestLifecycleDelegate(PlatformTaskRunner* task_runner)
      : task_runner_(task_runner) {}
  ~TestLifecycleDelegate() override = default;

  void SendLifecycleMessage(const char* state_name, size_t length) override {
    sent_states_.emplace_back(state_name, length);
  }

  void PostPlatformTask(std::function<void()> task) override {
    if (task_runner_) {
      task_runner_->PostTask(std::move(task));
    } else {
      pending_tasks_.push_back(std::move(task));
    }
  }

  void RequestApplicationQuit(std::optional<HWND> hwnd,
                              std::optional<WPARAM> wparam,
                              std::optional<LPARAM> lparam,
                              AppExitType exit_type) override {
    quit_requested_ = true;
    last_quit_hwnd_ = hwnd;
    last_quit_wparam_ = wparam;
    last_quit_lparam_ = lparam;
    last_exit_type_ = exit_type;
  }

  void OnDwmCompositionChanged() override { ++dwm_changed_count_; }

  void FlushPendingTasks() {
    auto tasks = std::move(pending_tasks_);
    pending_tasks_.clear();
    for (auto& task : tasks) {
      task();
    }
  }

  const std::vector<std::string>& sent_states() const { return sent_states_; }
  bool quit_requested() const { return quit_requested_; }
  std::optional<HWND> last_quit_hwnd() const { return last_quit_hwnd_; }
  AppExitType last_exit_type() const { return last_exit_type_; }
  int dwm_changed_count() const { return dwm_changed_count_; }

 private:
  PlatformTaskRunner* task_runner_ = nullptr;
  std::vector<std::function<void()>> pending_tasks_;
  std::vector<std::string> sent_states_;
  bool quit_requested_ = false;
  std::optional<HWND> last_quit_hwnd_;
  std::optional<WPARAM> last_quit_wparam_;
  std::optional<LPARAM> last_quit_lparam_;
  AppExitType last_exit_type_ = AppExitType::required;
  int dwm_changed_count_ = 0;

  FML_DISALLOW_COPY_AND_ASSIGN(TestLifecycleDelegate);
};

class TestLifecycleManager : public LifecycleManager {
 public:
  explicit TestLifecycleManager(LifecycleDelegate* delegate)
      : LifecycleManager(delegate) {}
  ~TestLifecycleManager() override = default;

  void set_is_last_window(bool is_last) { is_last_window_ = is_last; }

  int dispatched_count() const { return dispatched_count_; }
  UINT last_dispatched_msg() const { return last_dispatched_msg_; }

 protected:
  bool IsLastWindowOfProcess() override { return is_last_window_; }

  void DispatchMessage(HWND window,
                       UINT msg,
                       WPARAM wparam,
                       LPARAM lparam) override {
    ++dispatched_count_;
    last_dispatched_hwnd_ = window;
    last_dispatched_msg_ = msg;
    last_dispatched_wparam_ = wparam;
    last_dispatched_lparam_ = lparam;
  }

 private:
  bool is_last_window_ = true;
  int dispatched_count_ = 0;
  HWND last_dispatched_hwnd_ = nullptr;
  UINT last_dispatched_msg_ = 0;
  WPARAM last_dispatched_wparam_ = 0;
  LPARAM last_dispatched_lparam_ = 0;
};

void WaitUntilUpdated(const LifecycleManager& manager) {
  while (manager.IsUpdateStateScheduled()) {
    ::MSG msg;
    if (::GetMessage(&msg, nullptr, 0, 0)) {
      ::TranslateMessage(&msg);
      ::DispatchMessage(&msg);
    }
  }
}

}  // namespace

TEST(LifecycleManagerV2Test, StateTransitions) {
  PlatformTaskRunner task_runner([]() -> uint64_t { return 0; },
                                 [](const FlutterTask*) {});
  TestLifecycleDelegate delegate(&task_runner);
  LifecycleManager manager(&delegate);
  manager.BeginProcessingLifecycle();

  HWND win1 = reinterpret_cast<HWND>(1);
  HWND win2 = reinterpret_cast<HWND>(2);

  // Hidden to inactive upon window shown.
  manager.SetLifecycleState(AppLifecycleState::kHidden);
  manager.OnWindowStateEvent(win1, WindowStateEvent::kShow);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kInactive);

  // Showing a second window does not change state.
  manager.OnWindowStateEvent(win2, WindowStateEvent::kShow);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kInactive);

  // Inactive to resumed upon window focus.
  manager.OnWindowStateEvent(win2, WindowStateEvent::kFocus);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kResumed);

  // Focusing a second window does not change state.
  manager.OnWindowStateEvent(win1, WindowStateEvent::kFocus);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kResumed);

  // Unfocusing one window does not change state while another is focused.
  manager.OnWindowStateEvent(win1, WindowStateEvent::kUnfocus);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kResumed);

  // Unfocusing final remaining focused window transitions to inactive.
  manager.OnWindowStateEvent(win2, WindowStateEvent::kUnfocus);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kInactive);

  // Hiding one of two visible windows does not change state.
  manager.OnWindowStateEvent(win2, WindowStateEvent::kHide);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kInactive);

  // Hiding only visible window transitions to hidden.
  manager.OnWindowStateEvent(win1, WindowStateEvent::kHide);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kHidden);

  // Transition directly from resumed to hidden when the window is hidden.
  manager.OnWindowStateEvent(win1, WindowStateEvent::kShow);
  manager.OnWindowStateEvent(win1, WindowStateEvent::kFocus);
  manager.OnWindowStateEvent(win1, WindowStateEvent::kHide);
  WaitUntilUpdated(manager);
  EXPECT_EQ(manager.GetLifecycleState(), AppLifecycleState::kHidden);
}

TEST(LifecycleManagerV2Test, WmCloseLastWindowInterceptionAndRepost) {
  TestLifecycleDelegate delegate(nullptr);
  TestLifecycleManager manager(&delegate);
  HWND hwnd = reinterpret_cast<HWND>(0x100);

  // Before BeginProcessingExit, WM_CLOSE is not intercepted.
  LRESULT result = 0;
  EXPECT_FALSE(manager.WindowProc(hwnd, WM_CLOSE, 0, 0, &result));
  EXPECT_FALSE(delegate.quit_requested());

  // After BeginProcessingExit, WM_CLOSE on last window requests cancelable
  // exit.
  manager.BeginProcessingExit();
  EXPECT_TRUE(manager.WindowProc(hwnd, WM_CLOSE, 1, 2, &result));
  EXPECT_TRUE(delegate.quit_requested());
  EXPECT_EQ(delegate.last_quit_hwnd(), hwnd);
  EXPECT_EQ(delegate.last_exit_type(), AppExitType::cancelable);

  // Approving quit re-posts WM_CLOSE and allows the reposted message through.
  manager.Quit(hwnd, 1, 2, 0);
  EXPECT_EQ(manager.dispatched_count(), 1);
  EXPECT_EQ(manager.last_dispatched_msg(), static_cast<UINT>(WM_CLOSE));
  EXPECT_FALSE(manager.WindowProc(hwnd, WM_CLOSE, 1, 2, &result));

  // If not the last window, WM_CLOSE passes through.
  manager.set_is_last_window(false);
  EXPECT_FALSE(manager.WindowProc(hwnd, WM_CLOSE, 3, 4, &result));
}

TEST(LifecycleManagerV2Test, ExternalWindowMessageAndDestroySafety) {
  TestLifecycleDelegate delegate(nullptr);
  auto manager = std::make_unique<TestLifecycleManager>(&delegate);
  manager->BeginProcessingLifecycle();
  manager->BeginProcessingExit();

  HWND hwnd = reinterpret_cast<HWND>(0x200);
  LRESULT res = 0;
  EXPECT_FALSE(manager->WindowProc(hwnd, WM_DWMCOMPOSITIONCHANGED, 0, 0, &res));
  EXPECT_EQ(delegate.dwm_changed_count(), 1);

  EXPECT_EQ(manager->ExternalWindowMessage(hwnd, WM_CLOSE, 0, 0), 0);
  EXPECT_TRUE(delegate.quit_requested());

  manager->ExternalWindowMessage(hwnd, WM_SHOWWINDOW, TRUE, 0);
  manager->ExternalWindowMessage(hwnd, WM_SETFOCUS, 0, 0);
  delegate.FlushPendingTasks();
  EXPECT_EQ(manager->GetLifecycleState(), AppLifecycleState::kResumed);

  // Schedule another state update, then destroy manager before flushing.
  manager->ExternalWindowMessage(hwnd, WM_KILLFOCUS, 0, 0);
  manager.reset();
  delegate.FlushPendingTasks();  // Must not crash or UAF.
}

TEST(LifecycleManagerV2Test, WmCloseCancelAndMultipleQueuedReposts) {
  TestLifecycleDelegate delegate(nullptr);
  TestLifecycleManager manager(&delegate);
  manager.BeginProcessingExit();
  HWND hwnd = reinterpret_cast<HWND>(0x300);
  LRESULT result = 0;

  // Initial WM_CLOSE intercepted (simulates framework replying "cancel").
  EXPECT_TRUE(manager.WindowProc(hwnd, WM_CLOSE, 10, 20, &result));
  EXPECT_TRUE(delegate.quit_requested());
  EXPECT_EQ(manager.dispatched_count(), 0);

  // Subsequent WM_CLOSE must still be intercepted since Quit was not called.
  EXPECT_TRUE(manager.WindowProc(hwnd, WM_CLOSE, 10, 20, &result));

  // Queue two approved closes with identical (hwnd, wparam, lparam).
  manager.Quit(hwnd, 10, 20, 0);
  manager.Quit(hwnd, 10, 20, 0);
  EXPECT_EQ(manager.dispatched_count(), 2);

  // Both reposted closes pass through; third WM_CLOSE is intercepted again.
  EXPECT_FALSE(manager.WindowProc(hwnd, WM_CLOSE, 10, 20, &result));
  EXPECT_FALSE(manager.WindowProc(hwnd, WM_CLOSE, 10, 20, &result));
  EXPECT_TRUE(manager.WindowProc(hwnd, WM_CLOSE, 10, 20, &result));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
