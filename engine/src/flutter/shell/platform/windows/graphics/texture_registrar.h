// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_TEXTURE_REGISTRAR_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_TEXTURE_REGISTRAR_H_

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/core/embedder_bridge.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "flutter/shell/platform/windows/graphics/egl/proc_table.h"
#include "flutter/shell/platform/windows/graphics/external_texture.h"

namespace flutter {
namespace windows_embedder {

// An object managing the registration of external textures.
// Thread safety: All member methods are thread safe.
class TextureRegistrar {
 public:
  TextureRegistrar(EmbedderBridge* embedder_bridge,
                   PlatformTaskRunner* task_runner,
                   const egl::Manager* egl_manager,
                   std::shared_ptr<egl::ProcTable> gl);
  ~TextureRegistrar();

  // Registers a texture described by the given |texture_info| object.
  // Returns the non-zero, positive texture id or -1 on error.
  int64_t RegisterTexture(const FlutterDesktopTextureInfo* texture_info);

  // Attempts to unregister the texture identified by |texture_id|.
  // Deletes the ExternalTexture on the raster thread before invoking
  // |callback|.
  void UnregisterTexture(int64_t texture_id, fml::closure callback = nullptr);

  // Notifies the engine about a new frame being available.
  // Returns true on success.
  bool MarkTextureFrameAvailable(int64_t texture_id);

  // Attempts to populate the given |texture| by copying the
  // contents of the texture identified by |texture_id|.
  // Returns true on success.
  bool PopulateTexture(int64_t texture_id,
                       size_t width,
                       size_t height,
                       FlutterOpenGLTexture* texture);

 private:
  int64_t EmplaceTexture(std::unique_ptr<ExternalTexture> texture);

  EmbedderBridge* embedder_bridge_ = nullptr;
  PlatformTaskRunner* task_runner_ = nullptr;
  const egl::Manager* egl_manager_ = nullptr;
  std::shared_ptr<egl::ProcTable> gl_;

  // All registered textures, keyed by their IDs.
  std::unordered_map<int64_t, std::unique_ptr<ExternalTexture>> textures_;
  std::mutex map_mutex_;

  FML_DISALLOW_COPY_AND_ASSIGN(TextureRegistrar);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_GRAPHICS_TEXTURE_REGISTRAR_H_
