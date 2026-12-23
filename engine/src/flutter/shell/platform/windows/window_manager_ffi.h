// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOW_MANAGER_FFI_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOW_MANAGER_FFI_H_

#include <windows.h>

#include <cstdint>

#include "flutter/shell/platform/common/public/flutter_export.h"
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {

// Specifies a preferred content size for the window.
struct WindowSizeRequest {
  bool has_preferred_view_size = false;
  double preferred_view_width;
  double preferred_view_height;
};

// Specifies a preferred constraint on the window.
struct WindowConstraints {
  bool has_view_constraints = false;
  double view_min_width;
  double view_min_height;
  double view_max_width;
  double view_max_height;
};

// Coordinates are in physical pixels.
struct WindowRect {
  int32_t left;
  int32_t top;
  int32_t width;
  int32_t height;
};

// Sizes are in physical pixels.
struct WindowSize {
  int32_t width;
  int32_t height;
};

// Sent by the framework to request a new window be created.
struct RegularWindowCreationRequest {
  WindowSizeRequest preferred_size;
  WindowConstraints preferred_constraints;
  LPCWSTR title;
  bool sized_to_content = false;
  bool resizable = true;
};

struct DialogWindowCreationRequest {
  WindowSizeRequest preferred_size;
  WindowConstraints preferred_constraints;
  LPCWSTR title;
  HWND parent_or_null;
  bool sized_to_content = false;
  bool resizable = true;
};

typedef void (*GetWindowPositionCallback)(const WindowSize& child_size,
                                          const WindowRect& parent_rect,
                                          const WindowRect& display_rect,
                                          WindowRect& output_rect);

struct TooltipWindowCreationRequest {
  WindowConstraints preferred_constraints;
  HWND parent;
  GetWindowPositionCallback get_position_callback;
};

struct PopupWindowCreationRequest {
  WindowConstraints preferred_constraints;
  HWND parent;
  GetWindowPositionCallback get_position_callback;
};

struct SatelliteWindowCreationRequest {
  WindowSizeRequest preferred_size;
  WindowConstraints preferred_constraints;
  HWND parent;
  GetWindowPositionCallback get_position_callback;
  LPCWSTR title;
  bool sized_to_content = false;
  bool resizable = true;
};

struct WindowsMessage {
  FlutterViewId view_id;
  HWND hwnd;
  UINT message;
  WPARAM wParam;
  LPARAM lParam;
  LRESULT result;
  bool handled;
};

struct WindowingInitRequest {
  void (*on_message)(WindowsMessage*);
};

// Returned from |InternalFlutterWindows_WindowManager_GetWindowContentSize|.
// This represents the current content size of the window.
struct ActualWindowSize {
  double width;
  double height;
};

struct FullscreenRequest {
  bool fullscreen;
  bool has_display_id;
  FlutterEngineDisplayId display_id;
};

}  // namespace flutter

extern "C" {

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_Initialize(
    int64_t engine_id,
    const flutter::WindowingInitRequest* request);

FLUTTER_EXPORT
FlutterViewId InternalFlutterWindows_WindowManager_CreateRegularWindow(
    int64_t engine_id,
    const flutter::RegularWindowCreationRequest* request);

FLUTTER_EXPORT
FlutterViewId InternalFlutterWindows_WindowManager_CreateDialogWindow(
    int64_t engine_id,
    const flutter::DialogWindowCreationRequest* request);

FLUTTER_EXPORT
FlutterViewId InternalFlutterWindows_WindowManager_CreateTooltipWindow(
    int64_t engine_id,
    const flutter::TooltipWindowCreationRequest* request);

FLUTTER_EXPORT
FlutterViewId InternalFlutterWindows_WindowManager_CreatePopupWindow(
    int64_t engine_id,
    const flutter::PopupWindowCreationRequest* request);

// Retrieves the HWND associated with this |engine_id| and |view_id|. Returns
// NULL if the HWND cannot be found
FLUTTER_EXPORT
HWND InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
    int64_t engine_id,
    FlutterViewId view_id);

FLUTTER_EXPORT
flutter::ActualWindowSize
InternalFlutterWindows_WindowManager_GetWindowContentSize(HWND hwnd);

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_SetWindowSize(
    HWND hwnd,
    const flutter::WindowSizeRequest* size);

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_SetWindowConstraints(
    HWND hwnd,
    const flutter::WindowConstraints* constraints);

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_SetFullscreen(
    HWND hwnd,
    const flutter::FullscreenRequest* request);

// Invoked by the framework when the host window receives WM_DESTROY.
FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_OnDestroyWindow(HWND hwnd);

FLUTTER_EXPORT
bool InternalFlutterWindows_WindowManager_GetFullscreen(HWND hwnd);

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_UpdateTooltipPosition(HWND hwnd);

FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_UpdatePopupPosition(HWND hwnd);

FLUTTER_EXPORT
FlutterViewId InternalFlutterWindows_WindowManager_CreateSatelliteWindow(
    int64_t engine_id,
    const flutter::SatelliteWindowCreationRequest* request);

// Re-anchors the satellite window |satellite_hwnd| to |new_parent|. The
// satellite keeps its current screen position.
FLUTTER_EXPORT
void InternalFlutterWindows_WindowManager_SetSatelliteParent(
    HWND satellite_hwnd,
    HWND new_parent);
}

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOW_MANAGER_FFI_H_
