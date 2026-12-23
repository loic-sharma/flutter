// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_FULLSCREEN_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_FULLSCREEN_CONTROLLER_H_

#include <shobjidl.h>
#include <windows.h>
#include <wrl/client.h>

#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/window_manager.h"

namespace flutter {

class DisplayManagerWin32;
class WindowsProcTable;

// Manages fullscreen state transitions, saved window geometry, and taskbar
// fullscreen notifications for a |HostWindow|.
class FullscreenController {
 public:
  // Information saved before going into fullscreen mode, used to restore the
  // window afterwards.
  struct SavedWindowInfo {
    LONG style = 0;
    LONG ex_style = 0;
    RECT rect = {};
    ActualWindowSize client_size = {};
    int dpi = 0;
    HMONITOR monitor = nullptr;
    MONITORINFO monitor_info = {};
  };

  FullscreenController() = default;
  ~FullscreenController() = default;

  // Transitions |window_handle| into or out of fullscreen mode on the
  // requested |display_id| (or the window's current display when nullopt).
  void SetFullscreen(HWND window_handle,
                     DisplayManagerWin32* display_manager,
                     WindowsProcTable* win32,
                     bool fullscreen,
                     std::optional<FlutterEngineDisplayId> display_id);

  // Returns true if the window is currently in fullscreen mode.
  bool GetFullscreen() const { return is_fullscreen_; }

  // Returns the saved window state captured before entering fullscreen.
  const SavedWindowInfo& saved_window_info() const {
    return saved_window_info_;
  }

  // Updates the saved client size and non-fullscreen window rect dimensions
  // while the window is fullscreen.
  void UpdateSavedWindowGeometry(const ActualWindowSize& client_size,
                                 LONG width,
                                 LONG height);

  // Adjusts a 1D segment (defined by |origin| and |size|) to fit entirely
  // within [dst_origin, dst_origin + dst_size].
  static void AdjustAlongAxis(LONG dst_origin,
                              LONG dst_size,
                              LONG* origin,
                              LONG* size);

  // Adjusts |child| to fit within |parent| by shrinking if larger and shifting
  // into bounds.
  static RECT AdjustToFit(const RECT& parent, const RECT& child);

 private:
  bool is_fullscreen_ = false;
  SavedWindowInfo saved_window_info_;
  Microsoft::WRL::ComPtr<ITaskbarList2> task_bar_list_;

  FML_DISALLOW_COPY_AND_ASSIGN(FullscreenController);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_FULLSCREEN_CONTROLLER_H_
