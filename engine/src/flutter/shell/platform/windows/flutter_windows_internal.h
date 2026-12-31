// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_FLUTTER_WINDOWS_INTERNAL_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_FLUTTER_WINDOWS_INTERNAL_H_

#include "flutter/shell/platform/windows/public/flutter_windows.h"

#if defined(__cplusplus)
extern "C" {
#endif

// Declare functions that are currently in-progress and shall be exposed to the
// public facing API upon completion.

// Properties for configuring a Flutter view controller.
typedef struct {
  // The view's initial width.
  int width;

  // The view's initial height.
  int height;
} FlutterDesktopViewControllerProperties;

// Creates a view for the given engine.
//
// The |engine| will be started if it is not already running.
//
// The caller owns the returned reference, and is responsible for calling
// |FlutterDesktopViewControllerDestroy|. Returns a null pointer in the event of
// an error.
//
// Unlike |FlutterDesktopViewControllerCreate|, this does *not* take ownership
// of |engine| and |FlutterDesktopEngineDestroy| must be called to destroy
// the engine.
FLUTTER_EXPORT FlutterDesktopViewControllerRef
FlutterDesktopEngineCreateViewController(
    FlutterDesktopEngineRef engine,
    const FlutterDesktopViewControllerProperties* properties);

typedef int64_t PlatformViewId;

typedef struct {
  size_t struct_size;
  // The Flutter view that displays the platform view.
  HWND parent_window;
  const char* platform_view_type;
  // user_data may hold any necessary additional information for creating a new
  // platform view. For example, an instance of FlutterWindow.
  void* user_data;
  PlatformViewId platform_view_id;
  // An |IDCompositionVisual| that displays the platform view. The factory fills
  // it with content. Its origin is the platform view's top left corner and its
  // units are physical pixels. Flutter positions, clips and orders it.
  //
  // Changes to the visual have no effect until Flutter's next frame. Call
  // |FlutterDesktopViewControllerForceRedraw| after changing it outside of the
  // factory. Never commit the visual's device.
  IUnknown* visual;
} FlutterPlatformViewCreationParameters;

typedef enum {
  // Focus did not move because of keyboard traversal.
  kPlatformViewFocusProgrammatic = 0,
  // Focus moved forwards, for example with Tab.
  kPlatformViewFocusForward = 1,
  // Focus moved backwards, for example with Shift+Tab.
  kPlatformViewFocusBackward = 2,
} FlutterDesktopPlatformViewFocusDirection;

// A platform view created by a |FlutterPlatformViewFactory|. All callbacks are
// called on the platform thread.
typedef struct {
  size_t struct_size;
  // Passed to the callbacks.
  void* user_data;
  // Called when the platform view's size changes, in physical pixels. This is
  // first called after the platform view's first frame. Optional.
  void (*resize)(void* user_data, int width, int height);
  // Called when Flutter gives the platform view keyboard focus. The platform
  // view should focus its window, which must be a descendant of
  // |parent_window|. Optional.
  void (*focus)(void* user_data,
                FlutterDesktopPlatformViewFocusDirection direction);
  // Destroys the platform view. Required.
  void (*destroy)(void* user_data);
} FlutterPlatformViewInstance;

// Creates a platform view. Returns false on failure. Otherwise, |instance| must
// be set.
typedef bool (*FlutterPlatformViewFactory)(
    const FlutterPlatformViewCreationParameters* parameters,
    FlutterPlatformViewInstance* instance);

typedef struct {
  size_t struct_size;
  FlutterPlatformViewFactory factory;
  void* user_data;  // Arbitrary user data supplied to the creation struct.
} FlutterPlatformViewTypeEntry;

// Registers a factory for platform views. Creating platform views requires
// DirectComposition, and merged platform and UI threads.
FLUTTER_EXPORT void FlutterDesktopEngineRegisterPlatformViewType(
    FlutterDesktopEngineRef engine,
    const char* view_type_name,
    FlutterPlatformViewTypeEntry view_type);

// Tells Flutter that a platform view's window gained or lost keyboard focus.
//
// Platform views that can be focused must call this for every change, including
// those caused by |FlutterPlatformViewInstance.focus|. Otherwise, Flutter can't
// tell when the user leaves the app.
//
// This method must be called from the platform thread.
FLUTTER_EXPORT void FlutterDesktopEngineOnPlatformViewFocusChanged(
    FlutterDesktopEngineRef engine,
    PlatformViewId platform_view_id,
    bool focused);

// Returns the engine associated with the given identifier. Engine identifier
// must be valid and for a running engine, otherwise the behavior is undefined.
//
// Identifier can be obtained from PlatformDispatcher.instance.engineId.
//
// This method must be called from the platform thread.
FLUTTER_EXPORT FlutterDesktopEngineRef
FlutterDesktopEngineForId(int64_t engine_id);

#if defined(__cplusplus)
}
#endif

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_FLUTTER_WINDOWS_INTERNAL_H_
