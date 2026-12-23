// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/platform_view_manager.h"

namespace flutter {
namespace windows_embedder {

PlatformViewManager::PlatformViewManager(PlatformTaskRunner* task_runner)
    : task_runner_(task_runner), alive_(std::make_shared<bool>(true)) {}

PlatformViewManager::~PlatformViewManager() {
  *alive_ = false;
}

void PlatformViewManager::RegisterPlatformViewType(
    std::string_view type_name,
    const FlutterPlatformViewTypeEntry& type) {
  if (type_name.empty() || !type.factory) {
    return;
  }
  platform_view_types_[std::string(type_name)] = type;
}

bool PlatformViewManager::HasPlatformViewType(
    std::string_view type_name) const {
  return platform_view_types_.find(std::string(type_name)) !=
         platform_view_types_.end();
}

bool PlatformViewManager::AddPlatformView(PlatformViewId id,
                                          std::string_view type_name) {
  if (HasPlatformView(id)) {
    return false;
  }
  auto type_it = platform_view_types_.find(std::string(type_name));
  if (type_it == platform_view_types_.end() || !type_it->second.factory) {
    return false;
  }

  std::string type_copy(type_name);
  FlutterPlatformViewTypeEntry entry = type_it->second;
  pending_platform_views_[id] = [id, type_copy = std::move(type_copy),
                                 entry](HWND parent_window) -> HWND {
    FlutterPlatformViewCreationParameters params = {};
    params.struct_size = sizeof(FlutterPlatformViewCreationParameters);
    params.parent_window = parent_window;
    params.platform_view_type = type_copy.c_str();
    params.user_data = entry.user_data;
    params.platform_view_id = id;
    return entry.factory(&params);
  };
  return true;
}

void PlatformViewManager::InstantiatePlatformView(PlatformViewId id,
                                                  HWND parent_window) {
  auto pending_it = pending_platform_views_.find(id);
  if (pending_it == pending_platform_views_.end()) {
    return;
  }
  auto factory = std::move(pending_it->second);
  pending_platform_views_.erase(pending_it);

  auto create_fn = [this, alive = alive_, id, parent_window,
                    factory = std::move(factory)]() {
    if (!*alive) {
      return;
    }
    HWND hwnd = factory(parent_window);
    if (hwnd != nullptr) {
      platform_views_[id] = hwnd;
    }
  };

  if (task_runner_) {
    task_runner_->RunNowOrPostTask(std::move(create_fn));
  } else {
    create_fn();
  }
}

std::optional<HWND> PlatformViewManager::GetNativeHandleForId(
    PlatformViewId id) const {
  auto it = platform_views_.find(id);
  if (it == platform_views_.end()) {
    return std::nullopt;
  }
  return it->second;
}

bool PlatformViewManager::FocusPlatformView(PlatformViewId id,
                                            FocusChangeDirection direction,
                                            bool focus) {
  auto view_it = platform_views_.find(id);
  if (view_it != platform_views_.end()) {
    if (focus && view_it->second != nullptr) {
      ::SetFocus(view_it->second);
    }
    return true;
  }
  return pending_platform_views_.find(id) != pending_platform_views_.end();
}

bool PlatformViewManager::HasPlatformView(PlatformViewId id) const {
  return platform_views_.find(id) != platform_views_.end() ||
         pending_platform_views_.find(id) != pending_platform_views_.end();
}

}  // namespace windows_embedder
}  // namespace flutter
