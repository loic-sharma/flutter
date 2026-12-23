// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/core/view_registry.h"

FlutterDesktopMessengerRef FlutterDesktopPluginRegistrarGetMessenger(
    FlutterDesktopPluginRegistrarRef registrar) {
  FML_DCHECK(registrar != nullptr);
  return registrar->engine->messenger();
}

FlutterDesktopTextureRegistrarRef FlutterDesktopRegistrarGetTextureRegistrar(
    FlutterDesktopPluginRegistrarRef registrar) {
  FML_DCHECK(registrar != nullptr);
  return registrar->engine->texture_registrar_handle();
}

void FlutterDesktopPluginRegistrarSetDestructionHandler(
    FlutterDesktopPluginRegistrarRef registrar,
    FlutterDesktopOnPluginRegistrarDestroyed callback) {
  FML_DCHECK(registrar != nullptr);
  registrar->engine->AddPluginRegistrarDestructionCallback(callback, registrar);
}

FlutterDesktopViewRef FlutterDesktopPluginRegistrarGetView(
    FlutterDesktopPluginRegistrarRef registrar) {
  FML_DCHECK(registrar != nullptr);
  return flutter::windows_embedder::FromView(
      registrar->engine->view(flutter::windows_embedder::kImplicitViewId));
}

FlutterDesktopViewRef FlutterDesktopPluginRegistrarGetViewById(
    FlutterDesktopPluginRegistrarRef registrar,
    FlutterDesktopViewId view_id) {
  FML_DCHECK(registrar != nullptr);
  return flutter::windows_embedder::FromView(registrar->engine->view(view_id));
}

bool FlutterDesktopPluginRegistrarIsPlatformThread(
    FlutterDesktopPluginRegistrarRef registrar) {
  FML_DCHECK(registrar != nullptr);
  return FlutterDesktopEngineIsPlatformThread(
      flutter::windows_embedder::FromEngine(registrar->engine));
}

void FlutterDesktopPluginRegistrarPostPlatformThreadTask(
    FlutterDesktopPluginRegistrarRef registrar,
    VoidCallback callback,
    VoidCallback on_cancel,
    void* user_data) {
  FML_DCHECK(registrar != nullptr);
  FlutterDesktopEnginePostPlatformThreadTask(
      flutter::windows_embedder::FromEngine(registrar->engine), callback,
      on_cancel, user_data);
}
