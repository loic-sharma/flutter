// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_MANAGER_H_

#include <windows.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/flutter_windows_internal.h"

namespace flutter {
namespace windows_embedder {

// Possible reasons for change of keyboard focus.
enum class FocusChangeDirection {
  kProgrammatic,  // Un-directed focus change.
  kForward,       // Keyboard focus moves forwards, e.g. TAB key.
  kBackward,      // Keyboard focus moves backwards, e.g. Shift+TAB.
};

// Tracks registered FlutterPlatformViewTypeEntry factories and PlatformViewId
// instances, scheduling and storing native platform view HWNDs.
class PlatformViewManager {
 public:
  explicit PlatformViewManager(PlatformTaskRunner* task_runner = nullptr);
  virtual ~PlatformViewManager();

  // Registers a platform view factory entry for |type_name|.
  virtual void RegisterPlatformViewType(
      std::string_view type_name,
      const FlutterPlatformViewTypeEntry& type);

  // Returns whether a factory is registered for |type_name|.
  bool HasPlatformViewType(std::string_view type_name) const;

  // Queues a new platform view instance identified by |id| of registered type
  // |type_name|. Returns false if |type_name| is not registered or |id| already
  // exists.
  virtual bool AddPlatformView(PlatformViewId id, std::string_view type_name);

  // Instantiates a queued platform view previously added via AddPlatformView.
  // If a TaskRunner is configured and does not run on the current thread, the
  // factory is invoked asynchronously on the platform task runner.
  virtual void InstantiatePlatformView(PlatformViewId id,
                                       HWND parent_window = nullptr);

  // Returns the HWND corresponding to |id|, or std::nullopt if not
  // instantiated.
  virtual std::optional<HWND> GetNativeHandleForId(PlatformViewId id) const;

  // Updates focus on the platform view identified by |id|.
  virtual bool FocusPlatformView(PlatformViewId id,
                                 FocusChangeDirection direction,
                                 bool focus);

  // Returns whether |id| is tracked either as pending or instantiated.
  bool HasPlatformView(PlatformViewId id) const;

 protected:
  PlatformTaskRunner* task_runner() const { return task_runner_; }

 private:
  std::unordered_map<std::string, FlutterPlatformViewTypeEntry>
      platform_view_types_;
  std::unordered_map<PlatformViewId, HWND> platform_views_;
  std::unordered_map<PlatformViewId, std::function<HWND(HWND)>>
      pending_platform_views_;

  PlatformTaskRunner* task_runner_;
  std::shared_ptr<bool> alive_;

  FML_DISALLOW_COPY_AND_ASSIGN(PlatformViewManager);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_MANAGER_H_
