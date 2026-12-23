// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"

#include "flutter/shell/platform/windows/api/api_handles.h"
#include "flutter/shell/platform/windows/graphics/texture_registrar.h"

int64_t FlutterDesktopTextureRegistrarRegisterExternalTexture(
    FlutterDesktopTextureRegistrarRef texture_registrar,
    const FlutterDesktopTextureInfo* texture_info) {
  if (texture_registrar == nullptr) {
    return -1;
  }
  return flutter::windows_embedder::ToTextureRegistrar(texture_registrar)
      ->RegisterTexture(texture_info);
}

void FlutterDesktopTextureRegistrarUnregisterExternalTexture(
    FlutterDesktopTextureRegistrarRef texture_registrar,
    int64_t texture_id,
    void (*callback)(void* user_data),
    void* user_data) {
  if (texture_registrar == nullptr) {
    if (callback != nullptr) {
      callback(user_data);
    }
    return;
  }
  auto* registrar =
      flutter::windows_embedder::ToTextureRegistrar(texture_registrar);
  if (callback != nullptr) {
    registrar->UnregisterTexture(
        texture_id, [callback, user_data]() { callback(user_data); });
    return;
  }
  registrar->UnregisterTexture(texture_id);
}

bool FlutterDesktopTextureRegistrarMarkExternalTextureFrameAvailable(
    FlutterDesktopTextureRegistrarRef texture_registrar,
    int64_t texture_id) {
  if (texture_registrar == nullptr) {
    return false;
  }
  return flutter::windows_embedder::ToTextureRegistrar(texture_registrar)
      ->MarkTextureFrameAvailable(texture_id);
}
