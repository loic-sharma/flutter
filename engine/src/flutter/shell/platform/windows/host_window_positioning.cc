// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/host_window_positioning.h"

namespace flutter {

WindowRect HostWindowPositioning::GetParentClientScreenRect(HWND parent) {
  RECT parent_client_rect = {};
  GetClientRect(parent, &parent_client_rect);

  // Convert top-left and bottom-right points to screen coordinates.
  POINT parent_top_left = {parent_client_rect.left, parent_client_rect.top};
  POINT parent_bottom_right = {parent_client_rect.right,
                               parent_client_rect.bottom};

  ClientToScreen(parent, &parent_top_left);
  ClientToScreen(parent, &parent_bottom_right);

  return WindowRect{parent_top_left.x, parent_top_left.y,
                    parent_bottom_right.x - parent_top_left.x,
                    parent_bottom_right.y - parent_top_left.y};
}

std::optional<WindowRect> HostWindowPositioning::ComputeWindowPosition(
    HWND parent,
    const WindowSize& child_size,
    const WindowRect& work_area,
    const Isolate& isolate,
    GetWindowPositionCallback callback) {
  if (!callback) {
    return std::nullopt;
  }

  WindowRect const parent_rect = GetParentClientScreenRect(parent);

  IsolateScope scope(isolate);
  WindowRect rect = {};
  callback(child_size, parent_rect, work_area, rect);
  return rect;
}

}  // namespace flutter
