// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"

#include <memory>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/view/flutter_view_controller.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace {

FlutterDesktopViewControllerRef CreateViewController(
    FlutterDesktopEngineRef engine_ref,
    int width,
    int height,
    bool owns_engine) {
  if (engine_ref == nullptr) {
    return nullptr;
  }

  auto* engine_ptr = flutter::windows_embedder::ToEngine(engine_ref);
  std::unique_ptr<flutter::windows_embedder::Engine> owned_engine;
  if (owns_engine) {
    owned_engine.reset(engine_ptr);
  }

  auto window = std::make_unique<flutter::windows_embedder::Win32Window>(
      engine_ptr->windows_proc_table());
  if (!window->InitializeChild(
          "FLUTTERVIEW", width > 0 ? static_cast<unsigned int>(width) : 0,
          height > 0 ? static_cast<unsigned int>(height) : 0)) {
    return nullptr;
  }

  auto view = engine_ptr->CreateView(
      std::move(window), /*is_sized_to_content=*/false,
      flutter::BoxConstraints(), /*allow_implicit_view=*/true);
  if (!view) {
    return nullptr;
  }

  auto controller =
      std::make_unique<flutter::windows_embedder::FlutterViewController>(
          std::move(owned_engine), std::move(view));

  if (!controller->engine()->running()) {
    if (!controller->engine()->Run()) {
      return nullptr;
    }
  }

  controller->view()->SendInitialBounds();
  controller->engine()->UpdateAccessibilityFeatures();
  return flutter::windows_embedder::FromViewController(controller.release());
}

}  // namespace

FlutterDesktopViewControllerRef FlutterDesktopViewControllerCreate(
    int width,
    int height,
    FlutterDesktopEngineRef engine) {
  return CreateViewController(engine, width, height, /*owns_engine=*/true);
}

FlutterDesktopViewControllerRef FlutterDesktopEngineCreateViewController(
    FlutterDesktopEngineRef engine,
    const FlutterDesktopViewControllerProperties* properties) {
  if (properties == nullptr) {
    return nullptr;
  }
  return CreateViewController(engine, properties->width, properties->height,
                              /*owns_engine=*/false);
}

void FlutterDesktopViewControllerDestroy(
    FlutterDesktopViewControllerRef controller) {
  if (controller == nullptr) {
    return;
  }
  auto* view_controller =
      flutter::windows_embedder::ToViewController(controller);
  view_controller->Destroy();
  delete view_controller;
}

FlutterDesktopViewId FlutterDesktopViewControllerGetViewId(
    FlutterDesktopViewControllerRef view_controller) {
  FML_DCHECK(view_controller != nullptr);
  return static_cast<FlutterDesktopViewId>(
      flutter::windows_embedder::ToViewController(view_controller)
          ->view()
          ->view_id());
}

FlutterDesktopEngineRef FlutterDesktopViewControllerGetEngine(
    FlutterDesktopViewControllerRef controller) {
  FML_DCHECK(controller != nullptr);
  return flutter::windows_embedder::FromEngine(
      flutter::windows_embedder::ToViewController(controller)->engine());
}

FlutterDesktopViewRef FlutterDesktopViewControllerGetView(
    FlutterDesktopViewControllerRef controller) {
  FML_DCHECK(controller != nullptr);
  return flutter::windows_embedder::FromView(
      flutter::windows_embedder::ToViewController(controller)->view());
}

void FlutterDesktopViewControllerForceRedraw(
    FlutterDesktopViewControllerRef controller) {
  FML_DCHECK(controller != nullptr);
  flutter::windows_embedder::ToViewController(controller)
      ->view()
      ->ForceRedraw();
}

HWND FlutterDesktopViewGetHWND(FlutterDesktopViewRef view) {
  FML_DCHECK(view != nullptr);
  return flutter::windows_embedder::ToView(view)->GetWindowHandle();
}

IDXGIAdapter* FlutterDesktopViewGetGraphicsAdapter(FlutterDesktopViewRef view) {
  FML_DCHECK(view != nullptr);
  return flutter::windows_embedder::ToView(view)->GetGraphicsAdapter();
}

bool FlutterDesktopEngineGetGraphicsAdapter(FlutterDesktopEngineRef engine,
                                            IDXGIAdapter** adapter_out) {
  if (engine == nullptr) {
    return false;
  }
  return flutter::windows_embedder::ToEngine(engine)->GetGraphicsAdapter(
      adapter_out);
}

bool FlutterDesktopPluginRegistrarGetGraphicsAdapter(
    FlutterDesktopPluginRegistrarRef registrar,
    IDXGIAdapter** adapter_out) {
  if (registrar == nullptr) {
    return false;
  }
  return FlutterDesktopEngineGetGraphicsAdapter(
      flutter::windows_embedder::FromEngine(registrar->engine), adapter_out);
}
