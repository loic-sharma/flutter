// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_FULLSCREEN_POLICY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_FULLSCREEN_POLICY_H_

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/platform/display_manager.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

// Policy governing borderless fullscreen transitions and multi-DPI/monitor
// restoration for Regular HostWindows.
class FullscreenPolicy {
 public:
  struct SavedWindowInfo {
    RECT rect = {};
    DWORD style = 0;
    DWORD ex_style = 0;
    UINT dpi = 96;
    MONITORINFO monitor_info = {};
  };

  using TaskbarFullscreenHook = std::function<void(HWND hwnd, bool fullscreen)>;

  explicit FullscreenPolicy(std::shared_ptr<WindowsProcTable> win32,
                            TaskbarFullscreenHook taskbar_hook = nullptr);
  ~FullscreenPolicy();

  // Transitions |hwnd| into or out of fullscreen mode, optionally targeting
  // |display_id| via |display_manager|. Handles multi-DPI monitor transitions
  // and notifies ITaskbarList2::MarkFullscreenWindow.
  void SetFullscreen(HWND hwnd,
                     bool fullscreen,
                     std::optional<FlutterEngineDisplayId> display_id,
                     const DisplayManager* display_manager);

  bool GetFullscreen() const { return saved_window_info_.has_value(); }

  std::optional<SavedWindowInfo>& mutable_saved_window_info() {
    return saved_window_info_;
  }
  const std::optional<SavedWindowInfo>& saved_window_info() const {
    return saved_window_info_;
  }

 private:
  void MarkTaskbarFullscreen(HWND hwnd, bool fullscreen) const;

  std::shared_ptr<WindowsProcTable> win32_;
  TaskbarFullscreenHook taskbar_hook_;
  std::optional<SavedWindowInfo> saved_window_info_;

  FML_DISALLOW_COPY_AND_ASSIGN(FullscreenPolicy);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_FULLSCREEN_POLICY_H_
