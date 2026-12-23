// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_WINDOW_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_WINDOW_MANAGER_H_

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/isolate_scope.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
#include "flutter/shell/platform/windows/windowing/host_window.h"

namespace flutter {
namespace windows_embedder {

class Engine;

// Manages top-level HostWindow instances created via Flutter's multi-window
// FFI APIs and bridges window messages, lifecycle events, and shutdown/restart
// hooks with Engine, LifecycleManager, and WindowProcDelegateManager.
class WindowManager : public HostWindowDelegate, public InternalPlugin {
 public:
  explicit WindowManager(Engine* engine);
  ~WindowManager() override;

  // Returns the WindowManager registered for |engine|, or nullptr if none.
  static WindowManager* FromEngine(Engine* engine);

  // Initializes the Dart isolate and message relay callback from FFI.
  void Initialize(const flutter::WindowingInitRequest* request);

  FlutterViewId CreateRegularWindow(
      const flutter::RegularWindowCreationRequest* request);
  FlutterViewId CreateDialogWindow(
      const flutter::DialogWindowCreationRequest* request);
  FlutterViewId CreateTooltipWindow(
      const flutter::TooltipWindowCreationRequest* request);
  FlutterViewId CreatePopupWindow(
      const flutter::PopupWindowCreationRequest* request);
  FlutterViewId CreateSatelliteWindow(
      const flutter::SatelliteWindowCreationRequest* request);

  // Returns the top-level HWND hosting |view_id|, or nullptr if not found.
  HWND GetTopLevelWindowHandle(FlutterViewId view_id) const;

  // Destroys the window identified by |hwnd| if valid.
  void OnDestroyWindow(HWND hwnd);

  // Returns the HostWindow hosted by |hwnd| if it is a satellite window,
  // or nullptr otherwise.
  static HostWindow* GetSatelliteWindowFromHandle(HWND hwnd);

  // Clears the isolate callback before hot restart so window teardown does not
  // emit stale destruction events into the departing isolate, then shuts down
  // active windows.
  void OnPreEngineRestart();

  // Destroys all active HostWindows while |on_message_| and engine services
  // remain valid, then clears |on_message_|.
  void OnEngineShutdown();

  size_t active_window_count() const { return active_windows_.size(); }
  HostWindow* FindWindowByHandle(HWND hwnd) const;

  // HostWindowDelegate:
  std::optional<LRESULT> OnMessage(HostWindow* window,
                                   HWND hwnd,
                                   UINT message,
                                   WPARAM wparam,
                                   LPARAM lparam) override;
  std::optional<LRESULT> OnTopLevelWindowProc(HWND hwnd,
                                              UINT message,
                                              WPARAM wparam,
                                              LPARAM lparam) override;
  void OnWindowDestroyed(HostWindow* window, HWND hwnd) override;
  void OnShow(HostWindow* window, HWND hwnd) override;
  void OnFocus(HostWindow* window, HWND hwnd) override;

 private:
  FlutterViewId RegisterCreatedWindow(std::unique_ptr<HostWindow> window);

  Engine* const engine_;
  std::function<void(flutter::WindowsMessage*)> on_message_;
  std::optional<flutter::Isolate> isolate_;
  std::unordered_map<HWND, std::unique_ptr<HostWindow>> active_windows_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowManager);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_WINDOW_MANAGER_H_
