// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/window_manager_ffi.h"

#include <optional>

#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/windowing/host_window.h"
#include "flutter/shell/platform/windows/windowing/window_manager.h"

namespace {

flutter::windows_embedder::WindowManager* ResolveWindowManager(
    int64_t engine_id) {
  flutter::windows_embedder::Engine* engine =
      flutter::windows_embedder::Engine::FromId(engine_id);
  if (!engine) {
    return nullptr;
  }
  return flutter::windows_embedder::WindowManager::FromEngine(engine);
}

}  // namespace

void InternalFlutterWindows_WindowManager_Initialize(
    int64_t engine_id,
    const flutter::WindowingInitRequest* request) {
  if (auto* wm = ResolveWindowManager(engine_id)) {
    wm->Initialize(request);
  }
}

FlutterViewId InternalFlutterWindows_WindowManager_CreateRegularWindow(
    int64_t engine_id,
    const flutter::RegularWindowCreationRequest* request) {
  auto* wm = ResolveWindowManager(engine_id);
  if (!wm || !request) {
    return -1;
  }
  return wm->CreateRegularWindow(request);
}

FlutterViewId InternalFlutterWindows_WindowManager_CreateDialogWindow(
    int64_t engine_id,
    const flutter::DialogWindowCreationRequest* request) {
  auto* wm = ResolveWindowManager(engine_id);
  if (!wm || !request) {
    return -1;
  }
  return wm->CreateDialogWindow(request);
}

FlutterViewId InternalFlutterWindows_WindowManager_CreateTooltipWindow(
    int64_t engine_id,
    const flutter::TooltipWindowCreationRequest* request) {
  auto* wm = ResolveWindowManager(engine_id);
  if (!wm || !request) {
    return -1;
  }
  return wm->CreateTooltipWindow(request);
}

FlutterViewId InternalFlutterWindows_WindowManager_CreatePopupWindow(
    int64_t engine_id,
    const flutter::PopupWindowCreationRequest* request) {
  auto* wm = ResolveWindowManager(engine_id);
  if (!wm || !request) {
    return -1;
  }
  return wm->CreatePopupWindow(request);
}

HWND InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle(
    int64_t engine_id,
    FlutterViewId view_id) {
  flutter::windows_embedder::Engine* engine =
      flutter::windows_embedder::Engine::FromId(engine_id);
  if (!engine) {
    return nullptr;
  }
  if (auto* wm = flutter::windows_embedder::WindowManager::FromEngine(engine)) {
    return wm->GetTopLevelWindowHandle(view_id);
  }
  if (flutter::windows_embedder::FlutterView* view = engine->view(view_id)) {
    if (HWND view_hwnd = view->GetWindowHandle()) {
      return ::GetAncestor(view_hwnd, GA_ROOT);
    }
  }
  return nullptr;
}

flutter::ActualWindowSize
InternalFlutterWindows_WindowManager_GetWindowContentSize(HWND hwnd) {
  return flutter::windows_embedder::HostWindow::GetWindowContentSize(hwnd);
}

void InternalFlutterWindows_WindowManager_SetWindowSize(
    HWND hwnd,
    const flutter::WindowSizeRequest* size) {
  if (!size) {
    return;
  }
  if (auto* window =
          flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd)) {
    window->SetContentSize(*size);
  }
}

void InternalFlutterWindows_WindowManager_SetWindowConstraints(
    HWND hwnd,
    const flutter::WindowConstraints* constraints) {
  if (!constraints) {
    return;
  }
  if (auto* window =
          flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd)) {
    window->SetConstraints(*constraints);
  }
}

void InternalFlutterWindows_WindowManager_SetFullscreen(
    HWND hwnd,
    const flutter::FullscreenRequest* request) {
  if (!request) {
    return;
  }
  if (auto* window =
          flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd)) {
    std::optional<FlutterEngineDisplayId> const display_id =
        request->has_display_id
            ? std::optional<FlutterEngineDisplayId>(request->display_id)
            : std::nullopt;
    window->SetFullscreen(request->fullscreen, display_id);
  }
}

void InternalFlutterWindows_WindowManager_OnDestroyWindow(HWND hwnd) {
  if (auto* window =
          flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd)) {
    window->Destroy();
  } else if (hwnd && ::IsWindow(hwnd)) {
    ::DestroyWindow(hwnd);
  }
}

bool InternalFlutterWindows_WindowManager_GetFullscreen(HWND hwnd) {
  if (auto* window =
          flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd)) {
    return window->GetFullscreen();
  }
  return false;
}

void InternalFlutterWindows_WindowManager_UpdateTooltipPosition(HWND hwnd) {
  auto* window = flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd);
  if (window &&
      window->archetype() ==
          flutter::windows_embedder::WindowArchetype::kTooltip &&
      window->positioning_policy()) {
    window->UpdatePosition();
  }
}

void InternalFlutterWindows_WindowManager_UpdatePopupPosition(HWND hwnd) {
  auto* window = flutter::windows_embedder::HostWindow::GetThisFromHandle(hwnd);
  if (window &&
      window->archetype() ==
          flutter::windows_embedder::WindowArchetype::kPopup &&
      window->positioning_policy()) {
    window->UpdatePosition();
  }
}

FlutterViewId InternalFlutterWindows_WindowManager_CreateSatelliteWindow(
    int64_t engine_id,
    const flutter::SatelliteWindowCreationRequest* request) {
  auto* wm = ResolveWindowManager(engine_id);
  if (!wm || !request) {
    return -1;
  }
  return wm->CreateSatelliteWindow(request);
}

void InternalFlutterWindows_WindowManager_SetSatelliteParent(
    HWND satellite_hwnd,
    HWND new_parent) {
  if (auto* satellite = flutter::windows_embedder::WindowManager::
          GetSatelliteWindowFromHandle(satellite_hwnd)) {
    satellite->SetSatelliteParent(new_parent);
  }
}
