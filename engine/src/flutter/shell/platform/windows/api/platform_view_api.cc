// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/flutter_windows_internal.h"

#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/services/platform_view_plugin.h"

void FlutterDesktopEngineRegisterPlatformViewType(
    FlutterDesktopEngineRef engine,
    const char* view_type_name,
    FlutterPlatformViewTypeEntry view_type) {
  if (engine == nullptr || view_type_name == nullptr) {
    return;
  }
  auto* target_engine = flutter::windows_embedder::ToEngine(engine);
  if (auto* platform_views = target_engine->platform_view_plugin()) {
    platform_views->RegisterPlatformViewType(view_type_name, view_type);
  }
}
