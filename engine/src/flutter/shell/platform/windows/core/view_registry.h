// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VIEW_REGISTRY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VIEW_REGISTRY_H_

#include <functional>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {

// The implicit view's ID.
constexpr FlutterViewId kImplicitViewId = 0;

class FlutterView;

// Thread-safe registry mapping FlutterViewId to active FlutterView instances.
// Mutations occur only on the platform thread under an exclusive lock; reads
// (such as Present on the raster thread) acquire a shared lock.
class ViewRegistry {
 public:
  ViewRegistry();
  ~ViewRegistry();

  FlutterViewId AllocateViewId(bool allow_implicit_view);

  void RegisterView(FlutterViewId view_id, FlutterView* view);
  void UnregisterView(FlutterViewId view_id);
  void UnregisterViewIfPresent(FlutterViewId view_id);

  FlutterView* FindView(FlutterViewId view_id) const;

  // Invokes |fn| under a shared lock if |view_id| is registered.
  bool WithViewShared(FlutterViewId view_id,
                      const std::function<bool(FlutterView*)>& fn) const;

  // Invokes |fn| for each registered view under a shared lock.
  void ForEachViewShared(
      const std::function<void(FlutterViewId, FlutterView*)>& fn) const;

  std::vector<FlutterViewId> GetViewIds() const;

  // Test hook used by EngineModifier.
  void SetNextViewId(FlutterViewId view_id) { next_view_id_ = view_id; }

 private:
  FlutterViewId next_view_id_ = kImplicitViewId;
  std::unordered_map<FlutterViewId, FlutterView*> views_;
  mutable std::shared_mutex views_mutex_;

  FML_DISALLOW_COPY_AND_ASSIGN(ViewRegistry);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_VIEW_REGISTRY_H_
