// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DISPLAY_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DISPLAY_MANAGER_H_

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

class DisplayManager {
 public:
  using DisplayUpdateCallback =
      std::function<void(const std::vector<FlutterEngineDisplay>&)>;

  DisplayManager(DisplayUpdateCallback on_display_update,
                 std::shared_ptr<WindowsProcTable> win32);
  ~DisplayManager();

  // Queries current monitors and invokes the update callback.
  void UpdateDisplays();

  // Handles display-related Win32 messages (WM_DISPLAYCHANGE, WM_DPICHANGED).
  bool HandleWindowMessage(HWND hwnd,
                           UINT message,
                           WPARAM wparam,
                           LPARAM lparam,
                           LRESULT* result);

  std::optional<FlutterEngineDisplay> FindById(FlutterEngineDisplayId id) const;

  std::vector<FlutterEngineDisplay> GetDisplays() const;

 private:
  static BOOL CALLBACK EnumMonitorCallback(HMONITOR monitor,
                                           HDC hdc,
                                           LPRECT rect,
                                           LPARAM data);

  std::optional<FlutterEngineDisplay> FromMonitor(HMONITOR monitor) const;

  DisplayUpdateCallback on_display_update_;
  std::shared_ptr<WindowsProcTable> win32_;

  FML_DISALLOW_COPY_AND_ASSIGN(DisplayManager);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DISPLAY_MANAGER_H_
