// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/public/flutter_windows.h"

#include <optional>

#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/services/window_proc_delegate_manager.h"
#include "flutter/shell/platform/windows/view/flutter_view_controller.h"

bool FlutterDesktopViewControllerHandleTopLevelWindowProc(
    FlutterDesktopViewControllerRef controller,
    HWND hwnd,
    UINT message,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT* result) {
  if (controller == nullptr) {
    return false;
  }
  return flutter::windows_embedder::ToViewController(controller)
      ->HandleTopLevelWindowProc(hwnd, message, wparam, lparam, result);
}

bool FlutterDesktopEngineProcessExternalWindowMessage(
    FlutterDesktopEngineRef engine,
    HWND hwnd,
    UINT message,
    WPARAM wparam,
    LPARAM lparam,
    LRESULT* result) {
  if (engine == nullptr) {
    return false;
  }
  std::optional<LRESULT> lresult =
      flutter::windows_embedder::ToEngine(engine)->ProcessExternalWindowMessage(
          hwnd, message, wparam, lparam);
  if (result != nullptr && lresult.has_value()) {
    *result = lresult.value();
  }
  return lresult.has_value();
}

void FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate(
    FlutterDesktopPluginRegistrarRef registrar,
    FlutterDesktopWindowProcCallback delegate,
    void* user_data) {
  if (registrar == nullptr || registrar->engine == nullptr) {
    return;
  }
  registrar->engine->window_proc_delegate_manager()
      ->RegisterTopLevelWindowProcDelegate(delegate, user_data);
}

void FlutterDesktopPluginRegistrarUnregisterTopLevelWindowProcDelegate(
    FlutterDesktopPluginRegistrarRef registrar,
    FlutterDesktopWindowProcCallback delegate) {
  if (registrar == nullptr || registrar->engine == nullptr) {
    return;
  }
  registrar->engine->window_proc_delegate_manager()
      ->UnregisterTopLevelWindowProcDelegate(delegate);
}
