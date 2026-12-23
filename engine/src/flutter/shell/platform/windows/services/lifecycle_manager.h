// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_LIFECYCLE_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_LIFECYCLE_MANAGER_H_

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <tuple>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/app_lifecycle_state.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/services/platform_handler.h"

namespace flutter {
namespace windows_embedder {

// An event representing a change in window state that may update the
// application lifecycle state.
enum class WindowStateEvent {
  kShow,
  kHide,
  kFocus,
  kUnfocus,
};

// Narrow delegate decoupling LifecycleManager from Engine internals.
class LifecycleDelegate {
 public:
  virtual ~LifecycleDelegate() = default;

  virtual void SendLifecycleMessage(const char* state_name, size_t length) = 0;
  virtual void PostPlatformTask(std::function<void()> task) = 0;
  virtual void RequestApplicationQuit(std::optional<HWND> hwnd,
                                      std::optional<WPARAM> wparam,
                                      std::optional<LPARAM> lparam,
                                      AppExitType exit_type) = 0;
  virtual void OnDwmCompositionChanged() = 0;
};

// Manages application lifecycle state and WM_CLOSE exit interception across
// top-level Flutter and external windows.
class LifecycleManager : public InternalPlugin {
 public:
  explicit LifecycleManager(LifecycleDelegate* delegate);
  ~LifecycleManager() override;

  // Called when the engine is notified it should quit, e.g. by an application
  // call to exitApplication or a cancelable WM_CLOSE approval.
  virtual void Quit(std::optional<HWND> window,
                    std::optional<WPARAM> wparam,
                    std::optional<LPARAM> lparam,
                    UINT exit_code);

  // Intercepts top-level window WM_CLOSE and events that may update the
  // application lifecycle.
  bool WindowProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, LRESULT* result);

  // Signals to start sending lifecycle state update messages.
  virtual void BeginProcessingLifecycle();

  // Signals to start intercepting WM_CLOSE messages.
  virtual void BeginProcessingExit();

  // Updates the app lifecycle state in response to a change in window state.
  virtual void SetLifecycleState(AppLifecycleState state);

  // Responds to a change in window state, coalescing updates on the next
  // platform task runner turn.
  virtual void OnWindowStateEvent(HWND hwnd, WindowStateEvent event);

  AppLifecycleState GetLifecycleState() const { return state_; }

  bool IsUpdateStateScheduled() const { return update_state_scheduled_; }

  // Handles messages from external (non-Flutter-owned) top-level windows.
  std::optional<LRESULT> ExternalWindowMessage(HWND hwnd,
                                               UINT message,
                                               WPARAM wparam,
                                               LPARAM lparam);

 protected:
  // Returns true if there are 1 or fewer top-level windows in this process.
  virtual bool IsLastWindowOfProcess();

  virtual void DispatchMessage(HWND window,
                               UINT msg,
                               WPARAM wparam,
                               LPARAM lparam);

 private:
  bool HandleCloseMessage(HWND hwnd, WPARAM wparam, LPARAM lparam);
  void UpdateState();

  LifecycleDelegate* delegate_ = nullptr;
  std::shared_ptr<std::atomic<bool>> alive_;

  std::map<std::tuple<HWND, WPARAM, LPARAM>, int> sent_close_messages_;

  bool process_lifecycle_ = false;
  bool process_exit_ = false;

  std::set<HWND> visible_windows_;
  std::set<HWND> focused_windows_;

  bool update_state_scheduled_ = false;
  AppLifecycleState state_ = AppLifecycleState::kDetached;

  FML_DISALLOW_COPY_AND_ASSIGN(LifecycleManager);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_LIFECYCLE_MANAGER_H_
