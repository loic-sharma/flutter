// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"

#include <chrono>
#include <memory>
#include <string_view>

#include "flutter/fml/logging.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/project_bundle.h"

FlutterDesktopEngineRef FlutterDesktopEngineCreate(
    const FlutterDesktopEngineProperties* engine_properties) {
  FML_DCHECK(engine_properties != nullptr);
  if (!engine_properties) {
    return nullptr;
  }
  flutter::windows_embedder::ProjectBundle project(*engine_properties);
  auto engine = std::make_unique<flutter::windows_embedder::Engine>(project);
  return flutter::windows_embedder::FromEngine(engine.release());
}

bool FlutterDesktopEngineDestroy(FlutterDesktopEngineRef engine_ref) {
  FML_DCHECK(engine_ref != nullptr);
  flutter::windows_embedder::Engine* engine =
      flutter::windows_embedder::ToEngine(engine_ref);
  bool result = true;
  if (engine->running()) {
    result = engine->Stop();
  }
  delete engine;
  return result;
}

bool FlutterDesktopEngineRun(FlutterDesktopEngineRef engine,
                             const char* entry_point) {
  FML_DCHECK(engine != nullptr);
  std::string_view entry_point_view{""};
  if (entry_point != nullptr) {
    entry_point_view = entry_point;
  }
  return flutter::windows_embedder::ToEngine(engine)->Run(entry_point_view);
}

uint64_t FlutterDesktopEngineProcessMessages(FlutterDesktopEngineRef engine) {
  return std::chrono::nanoseconds::max().count();
}

void FlutterDesktopEngineReloadSystemFonts(FlutterDesktopEngineRef engine) {
  FML_DCHECK(engine != nullptr);
  flutter::windows_embedder::ToEngine(engine)->ReloadSystemFonts();
}

FlutterDesktopPluginRegistrarRef FlutterDesktopEngineGetPluginRegistrar(
    FlutterDesktopEngineRef engine,
    const char* plugin_name) {
  FML_DCHECK(engine != nullptr);
  return flutter::windows_embedder::ToEngine(engine)->GetRegistrar();
}

FlutterDesktopMessengerRef FlutterDesktopEngineGetMessenger(
    FlutterDesktopEngineRef engine) {
  FML_DCHECK(engine != nullptr);
  return flutter::windows_embedder::ToEngine(engine)->messenger();
}

FlutterDesktopTextureRegistrarRef FlutterDesktopEngineGetTextureRegistrar(
    FlutterDesktopEngineRef engine) {
  FML_DCHECK(engine != nullptr);
  return flutter::windows_embedder::ToEngine(engine)
      ->texture_registrar_handle();
}

void FlutterDesktopEngineSetNextFrameCallback(FlutterDesktopEngineRef engine,
                                              VoidCallback callback,
                                              void* user_data) {
  FML_DCHECK(engine != nullptr);
  flutter::windows_embedder::ToEngine(engine)->SetNextFrameCallback(
      [callback, user_data]() { callback(user_data); });
}

bool FlutterDesktopEngineIsPlatformThread(FlutterDesktopEngineRef engine) {
  FML_DCHECK(engine != nullptr);
  return flutter::windows_embedder::ToEngine(engine)->IsPlatformThread();
}

void FlutterDesktopEnginePostPlatformThreadTask(FlutterDesktopEngineRef engine,
                                                VoidCallback callback,
                                                VoidCallback on_cancel,
                                                void* user_data) {
  FML_DCHECK(engine != nullptr);
  FML_DCHECK(callback != nullptr) << "Callback must not be null";

  struct Context {
    Context(VoidCallback callback, VoidCallback on_cancel, void* user_data)
        : callback(callback), on_cancel(on_cancel), user_data(user_data) {}

    ~Context() {
      if (!invoked && on_cancel) {
        on_cancel(user_data);
      }
    }

    VoidCallback callback;
    VoidCallback on_cancel;
    void* user_data;
    bool invoked = false;

    FML_DISALLOW_COPY_AND_ASSIGN(Context);
  };

  auto context = std::make_shared<Context>(callback, on_cancel, user_data);
  flutter::windows_embedder::ToEngine(engine)->task_runner()->PostTask(
      [context]() {
        context->invoked = true;
        context->callback(context->user_data);
      });
}

FlutterDesktopEngineRef FlutterDesktopEngineForId(int64_t engine_id) {
  return flutter::windows_embedder::FromEngine(
      flutter::windows_embedder::Engine::FromId(engine_id));
}
