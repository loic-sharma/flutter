// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_HOST_WINDOW_POSITIONING_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_HOST_WINDOW_POSITIONING_H_

#include <windows.h>

#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/isolate_scope.h"
#include "flutter/shell/platform/windows/window_manager.h"

namespace flutter {

// Shared positioning helpers for parent-anchored host windows (tooltip,
// popup, and satellite).
class HostWindowPositioning {
 public:
  // Returns |parent|'s client area rectangle in screen coordinates.
  static WindowRect GetParentClientScreenRect(HWND parent);

  // Computes the target window rectangle for a child window of |child_size|
  // anchored to |parent| within |work_area|, invoking |callback| inside
  // |isolate|. Returns std::nullopt if |callback| is null.
  static std::optional<WindowRect> ComputeWindowPosition(
      HWND parent,
      const WindowSize& child_size,
      const WindowRect& work_area,
      const Isolate& isolate,
      GetWindowPositionCallback callback);

 private:
  HostWindowPositioning() = delete;
  FML_DISALLOW_COPY_AND_ASSIGN(HostWindowPositioning);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_HOST_WINDOW_POSITIONING_H_
