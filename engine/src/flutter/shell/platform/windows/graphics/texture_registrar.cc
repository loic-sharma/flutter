// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/graphics/texture_registrar.h"

#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/embedder/embedder_struct_macros.h"
#include "flutter/shell/platform/windows/graphics/external_texture_d3d.h"
#include "flutter/shell/platform/windows/graphics/external_texture_pixelbuffer.h"

namespace flutter {
namespace windows_embedder {

namespace {
constexpr int64_t kInvalidTexture = -1;
}  // namespace

TextureRegistrar::TextureRegistrar(EmbedderBridge* embedder_bridge,
                                   PlatformTaskRunner* task_runner,
                                   const egl::Manager* egl_manager,
                                   std::shared_ptr<egl::ProcTable> gl)
    : embedder_bridge_(embedder_bridge),
      task_runner_(task_runner),
      egl_manager_(egl_manager),
      gl_(std::move(gl)) {}

TextureRegistrar::~TextureRegistrar() = default;

int64_t TextureRegistrar::RegisterTexture(
    const FlutterDesktopTextureInfo* texture_info) {
  if (!gl_ || !texture_info) {
    return kInvalidTexture;
  }

  if (texture_info->type == kFlutterDesktopPixelBufferTexture) {
    if (!texture_info->pixel_buffer_config.callback) {
      FML_LOG(ERROR) << "Invalid pixel buffer texture callback.";
      return kInvalidTexture;
    }

    return EmplaceTexture(std::make_unique<ExternalTexturePixelBuffer>(
        texture_info->pixel_buffer_config.callback,
        texture_info->pixel_buffer_config.user_data, gl_));
  } else if (texture_info->type == kFlutterDesktopGpuSurfaceTexture) {
    const FlutterDesktopGpuSurfaceTextureConfig* gpu_surface_config =
        &texture_info->gpu_surface_config;
    auto surface_type = SAFE_ACCESS(gpu_surface_config, type,
                                    kFlutterDesktopGpuSurfaceTypeNone);
    if (surface_type == kFlutterDesktopGpuSurfaceTypeDxgiSharedHandle ||
        surface_type == kFlutterDesktopGpuSurfaceTypeD3d11Texture2D) {
      auto callback = SAFE_ACCESS(gpu_surface_config, callback, nullptr);
      if (!callback) {
        FML_LOG(ERROR) << "Invalid GPU surface descriptor callback.";
        return kInvalidTexture;
      }

      auto user_data = SAFE_ACCESS(gpu_surface_config, user_data, nullptr);
      return EmplaceTexture(std::make_unique<ExternalTextureD3d>(
          surface_type, callback, user_data, egl_manager_, gl_));
    }
  }

  FML_LOG(ERROR) << "Attempted to register texture of unsupported type.";
  return kInvalidTexture;
}

int64_t TextureRegistrar::EmplaceTexture(
    std::unique_ptr<ExternalTexture> texture) {
  int64_t texture_id = texture->texture_id();
  {
    std::lock_guard<std::mutex> lock(map_mutex_);
    textures_[texture_id] = std::move(texture);
  }

  if (task_runner_) {
    task_runner_->RunNowOrPostTask(
        [embedder_bridge = embedder_bridge_, texture_id]() {
          if (embedder_bridge) {
            embedder_bridge->RegisterExternalTexture(texture_id);
          }
        });
  }

  return texture_id;
}

void TextureRegistrar::UnregisterTexture(int64_t texture_id,
                                         fml::closure callback) {
  if (task_runner_) {
    task_runner_->RunNowOrPostTask(
        [embedder_bridge = embedder_bridge_, texture_id]() {
          if (embedder_bridge) {
            embedder_bridge->UnregisterExternalTexture(texture_id);
          }
        });
  }

  auto delete_texture = [this, texture_id]() {
    std::unique_ptr<ExternalTexture> texture_to_delete;
    {
      std::lock_guard<std::mutex> lock(map_mutex_);
      auto it = textures_.find(texture_id);
      if (it != textures_.end()) {
        texture_to_delete = std::move(it->second);
        textures_.erase(it);
      }
    }
    // Destroy |texture_to_delete| after releasing |map_mutex_|.
  };

  bool posted = embedder_bridge_ && embedder_bridge_->PostRenderThreadTask(
                                        [delete_texture, callback]() {
                                          delete_texture();
                                          if (callback) {
                                            callback();
                                          }
                                        });

  if (!posted) {
    delete_texture();
    if (callback) {
      callback();
    }
  }
}

bool TextureRegistrar::MarkTextureFrameAvailable(int64_t texture_id) {
  if (task_runner_) {
    task_runner_->RunNowOrPostTask(
        [embedder_bridge = embedder_bridge_, texture_id]() {
          if (embedder_bridge) {
            embedder_bridge->MarkExternalTextureFrameAvailable(texture_id);
          }
        });
  }
  return true;
}

bool TextureRegistrar::PopulateTexture(int64_t texture_id,
                                       size_t width,
                                       size_t height,
                                       FlutterOpenGLTexture* opengl_texture) {
  if (!opengl_texture) {
    return false;
  }
  ExternalTexture* texture = nullptr;
  {
    std::lock_guard<std::mutex> lock(map_mutex_);
    auto it = textures_.find(texture_id);
    if (it == textures_.end()) {
      return false;
    }
    texture = it->second.get();
  }
  return texture->PopulateTexture(width, height, opengl_texture);
}

}  // namespace windows_embedder
}  // namespace flutter
