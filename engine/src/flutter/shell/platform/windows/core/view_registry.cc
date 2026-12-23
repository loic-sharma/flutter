// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/view_registry.h"

#include <mutex>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

ViewRegistry::ViewRegistry() = default;
ViewRegistry::~ViewRegistry() = default;

FlutterViewId ViewRegistry::AllocateViewId(bool allow_implicit_view) {
  if (!allow_implicit_view && next_view_id_ == kImplicitViewId) {
    ++next_view_id_;
  }
  return next_view_id_++;
}

void ViewRegistry::RegisterView(FlutterViewId view_id, FlutterView* view) {
  std::unique_lock write_lock(views_mutex_);
  FML_DCHECK(views_.find(view_id) == views_.end());
  views_[view_id] = view;
}

void ViewRegistry::UnregisterView(FlutterViewId view_id) {
  std::unique_lock write_lock(views_mutex_);
  FML_DCHECK(views_.find(view_id) != views_.end());
  views_.erase(view_id);
}

void ViewRegistry::UnregisterViewIfPresent(FlutterViewId view_id) {
  std::unique_lock write_lock(views_mutex_);
  views_.erase(view_id);
}

FlutterView* ViewRegistry::FindView(FlutterViewId view_id) const {
  std::shared_lock read_lock(views_mutex_);
  auto it = views_.find(view_id);
  if (it == views_.end()) {
    return nullptr;
  }
  return it->second;
}

bool ViewRegistry::WithViewShared(
    FlutterViewId view_id,
    const std::function<bool(FlutterView*)>& fn) const {
  std::shared_lock read_lock(views_mutex_);
  auto it = views_.find(view_id);
  if (it == views_.end()) {
    return false;
  }
  return fn(it->second);
}

void ViewRegistry::ForEachViewShared(
    const std::function<void(FlutterViewId, FlutterView*)>& fn) const {
  std::shared_lock read_lock(views_mutex_);
  for (const auto& [view_id, view] : views_) {
    fn(view_id, view);
  }
}

std::vector<FlutterViewId> ViewRegistry::GetViewIds() const {
  std::shared_lock read_lock(views_mutex_);
  std::vector<FlutterViewId> ids;
  ids.reserve(views_.size());
  for (const auto& [view_id, view] : views_) {
    ids.push_back(view_id);
  }
  return ids;
}

}  // namespace windows_embedder
}  // namespace flutter
