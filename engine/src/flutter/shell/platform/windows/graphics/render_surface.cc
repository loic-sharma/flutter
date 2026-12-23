// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/graphics/render_surface.h"

#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/make_copyable.h"

namespace flutter {
namespace windows_embedder {

RenderSurface::RenderSurface(egl::Manager* egl_manager)
    : egl_manager_(egl_manager) {}

RenderSurface::~RenderSurface() {
  if (surface_) {
    surface_->Destroy();
    surface_.reset();
  }
}

bool RenderSurface::Create(HWND hwnd,
                           size_t width,
                           size_t height,
                           bool needs_vsync,
                           bool engine_running,
                           const PostRasterTaskFn& post_raster_task) {
  FML_DCHECK(surface_ == nullptr);
  if (!egl_manager_) {
    return false;
  }

  surface_ = egl_manager_->CreateWindowSurface(hwnd, width, height);
  if (!surface_) {
    return false;
  }

  UpdateVsync(needs_vsync, engine_running, post_raster_task);
  return true;
}

bool RenderSurface::Resize(HWND hwnd, size_t width, size_t height) {
  FML_DCHECK(surface_ != nullptr);
  if (!egl_manager_ || !surface_) {
    return false;
  }

  if (width == surface_->width() && height == surface_->height()) {
    return true;
  }

  const bool existing_vsync = surface_->vsync_enabled();

  if (!surface_->Destroy()) {
    FML_LOG(ERROR) << "View resize failed to destroy surface";
    return false;
  }

  std::unique_ptr<egl::WindowSurface> resized_surface =
      egl_manager_->CreateWindowSurface(hwnd, width, height);
  if (!resized_surface) {
    FML_LOG(ERROR) << "View resize failed to create surface";
    return false;
  }

  if (!resized_surface->MakeCurrent() ||
      !resized_surface->SetVSyncEnabled(existing_vsync)) {
    // Failing to update vsync may cause unnecessary blocking, not failure.
    FML_LOG(ERROR) << "View resize failed to set vsync";
  }

  surface_ = std::move(resized_surface);
  return true;
}

void RenderSurface::UpdateVsync(bool needs_vsync,
                                bool engine_running,
                                const PostRasterTaskFn& post_raster_task) {
  if (!egl_manager_ || !surface_) {
    return;
  }

  egl::Manager* egl_manager = egl_manager_;
  egl::WindowSurface* surface = surface_.get();
  auto update_vsync = [egl_manager, surface, needs_vsync]() {
    if (!surface || !surface->IsValid()) {
      return;
    }
    if (!surface->MakeCurrent()) {
      FML_LOG(ERROR) << "Unable to make the render surface current to update "
                        "the swap interval";
      return;
    }
    if (!surface->SetVSyncEnabled(needs_vsync)) {
      FML_LOG(ERROR) << "Unable to update the render surface's swap interval";
    }
    if (egl_manager->render_context() &&
        !egl_manager->render_context()->ClearCurrent()) {
      FML_LOG(ERROR) << "Unable to clear current surface after updating "
                        "the swap interval";
    }
  };

  if (engine_running && post_raster_task) {
    if (!post_raster_task(std::move(update_vsync))) {
      FML_LOG(ERROR) << "Failed to post vsync update task to raster thread";
    }
  } else {
    update_vsync();
  }
}

void RenderSurface::Destroy(bool engine_running,
                            const PostRasterTaskFn& post_raster_task) {
  if (!surface_) {
    return;
  }
  auto owned_surface = std::move(surface_);
  if (engine_running && post_raster_task) {
    auto surface_holder = std::make_shared<std::unique_ptr<egl::WindowSurface>>(
        std::move(owned_surface));
    auto destroy_fn = [surface_holder]() {
      if (*surface_holder) {
        (*surface_holder)->Destroy();
        surface_holder->reset();
      }
    };
    if (!post_raster_task(std::move(destroy_fn))) {
      if (*surface_holder) {
        (*surface_holder)->Destroy();
        surface_holder->reset();
      }
    }
  } else {
    owned_surface->Destroy();
  }
}

void RenderSurface::SetSurfaceForTesting(
    std::unique_ptr<egl::WindowSurface> surface) {
  surface_ = std::move(surface);
}

}  // namespace windows_embedder
}  // namespace flutter
