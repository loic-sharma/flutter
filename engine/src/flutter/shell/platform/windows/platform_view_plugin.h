// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_VIEW_PLUGIN_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_VIEW_PLUGIN_H_

#include "flutter/shell/platform/windows/platform_view_manager.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace flutter {

class FlutterWindowsEngine;

// The concrete implementation of PlatformViewManager that keeps track of
// existing platform view types and instances, and handles their instantiation.
//
// Unless noted otherwise, methods must be called on the platform thread.
class PlatformViewPlugin : public PlatformViewManager {
 public:
  // Platform views can only be created if |engine| is not null.
  PlatformViewPlugin(BinaryMessenger* messenger,
                     TaskRunner* task_runner,
                     FlutterWindowsEngine* engine = nullptr);

  ~PlatformViewPlugin();

  // The runner-facing API calls this method to register a factory
  // corresponding to a platform view identifier supplied to the widget tree.
  void RegisterPlatformViewType(std::string_view type_name,
                                const FlutterPlatformViewTypeEntry& type);

  // Notifies a platform view if its size, in physical pixels, has changed.
  //
  // This is called on the raster thread each time a platform view is presented.
  // It does not block.
  void OnPlatformViewPresented(PlatformViewId id, int width, int height);

  // Called when a platform view's window gained or lost keyboard focus.
  void OnPlatformViewFocusChanged(PlatformViewId id, bool focused);

  // Whether a platform view has keyboard focus.
  bool HasFocusedPlatformView() const;

  // Disposes all platform views. Used when Dart's state is lost.
  void DisposeAllPlatformViews();

  // | PlatformViewManager |
  const char* GetUnsupportedReason() const override;

  // | PlatformViewManager |
  // type_name must correspond to a string that has already been registered
  // with RegisterPlatformViewType.
  bool AddPlatformView(PlatformViewId id, std::string_view type_name) override;

  // | PlatformViewManager |
  bool DisposePlatformView(PlatformViewId id) override;

  // | PlatformViewManager |
  // id must correspond to an identifier that has already been added with
  // AddPlatformView.
  bool FocusPlatformView(PlatformViewId id,
                         FocusChangeDirection direction,
                         bool focus) override;

 private:
  struct Size {
    int width = 0;
    int height = 0;
  };

  std::map<std::string, FlutterPlatformViewTypeEntry, std::less<>>
      platform_view_types_;

  // Shared with tasks posted by the raster thread, so that they can tell if a
  // platform view or this object was destroyed.
  using Instances = std::map<PlatformViewId, FlutterPlatformViewInstance>;
  std::shared_ptr<Instances> platform_views_ = std::make_shared<Instances>();

  // The last platform view that was focused, either by the framework or by the
  // user. Platform views can report focus changes late, so its window may no
  // longer have focus.
  std::optional<PlatformViewId> focused_platform_view_;

  // The most recently presented size of each platform view. Only used by the
  // raster thread.
  std::map<PlatformViewId, Size> presented_sizes_;

  // Pointer to the task runner of the associated engine.
  TaskRunner* task_runner_;

  FlutterWindowsEngine* engine_;
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_VIEW_PLUGIN_H_
