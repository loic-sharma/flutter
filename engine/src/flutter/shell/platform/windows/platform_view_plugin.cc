// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform_view_plugin.h"

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"

namespace flutter {

PlatformViewPlugin::PlatformViewPlugin(BinaryMessenger* messenger,
                                       TaskRunner* task_runner,
                                       FlutterWindowsEngine* engine)
    : PlatformViewManager(messenger),
      task_runner_(task_runner),
      engine_(engine) {}

PlatformViewPlugin::~PlatformViewPlugin() {
  // The view may no longer exist, so do not update its visual tree.
  engine_ = nullptr;
  DisposeAllPlatformViews();
}

void PlatformViewPlugin::RegisterPlatformViewType(
    std::string_view type_name,
    const FlutterPlatformViewTypeEntry& type) {
  platform_view_types_.insert_or_assign(std::string(type_name), type);
}

void PlatformViewPlugin::OnPlatformViewPresented(PlatformViewId id,
                                                 int width,
                                                 int height) {
  Size& size = presented_sizes_[id];
  if (size.width == width && size.height == height) {
    return;
  }
  size = {width, height};

  task_runner_->PostTask(
      [weak_instances = std::weak_ptr<Instances>(platform_views_), id, width,
       height]() {
        auto instances = weak_instances.lock();
        if (!instances) {
          return;
        }
        auto instance = instances->find(id);
        if (instance != instances->end() && instance->second.resize) {
          instance->second.resize(instance->second.user_data, width, height);
        }
      });
}

void PlatformViewPlugin::DisposeAllPlatformViews() {
  while (!platform_views_->empty()) {
    DisposePlatformView(platform_views_->begin()->first);
  }
}

const char* PlatformViewPlugin::GetUnsupportedReason() const {
  if (!engine_) {
    return "Platform views are not supported.";
  }
  if (!engine_->has_merged_threads()) {
    return "Platform views require merged platform and UI threads.";
  }
  FlutterWindowsView* view = engine_->view(kImplicitViewId);
  if (!view || !view->SupportsPlatformViews()) {
    return "Platform views require a view that uses DirectComposition.";
  }
  return nullptr;
}

void PlatformViewPlugin::OnPlatformViewFocusChanged(PlatformViewId id,
                                                    bool focused) {
  FlutterWindowsView* view = engine_ ? engine_->view(kImplicitViewId) : nullptr;
  if (!view || !platform_views_->contains(id)) {
    return;
  }
  if (focused) {
    // The notification can be late. Ignore it if focus has moved since.
    if (view->IsChildWindowFocused()) {
      focused_platform_view_ = id;
      SendPlatformViewFocused(id);
    }
    return;
  }
  if (focused_platform_view_ == id && !view->IsChildWindowFocused()) {
    focused_platform_view_ = std::nullopt;
  }
  view->OnChildWindowLostFocus();
}

bool PlatformViewPlugin::HasFocusedPlatformView() const {
  FlutterWindowsView* view = engine_ ? engine_->view(kImplicitViewId) : nullptr;
  return view && focused_platform_view_.has_value() &&
         view->IsChildWindowFocused();
}

bool PlatformViewPlugin::AddPlatformView(PlatformViewId id,
                                         std::string_view type_name) {
  if (const char* reason = GetUnsupportedReason()) {
    FML_LOG(ERROR) << reason;
    return false;
  }
  auto type = platform_view_types_.find(type_name);
  if (type == platform_view_types_.end()) {
    FML_LOG(ERROR) << "Unknown platform view type: " << type_name;
    return false;
  }
  if (platform_views_->contains(id)) {
    FML_LOG(ERROR) << "Platform view already exists: " << id;
    return false;
  }

  // TODO: The framework doesn't say which view displays the platform view.
  FlutterWindowsView* view = engine_->view(kImplicitViewId);
  auto visual = view->AddPlatformViewVisual(id);
  if (!visual) {
    FML_LOG(ERROR) << "Failed to create a visual for platform view " << id;
    return false;
  }

  const std::string name(type_name);
  FlutterPlatformViewCreationParameters parameters = {};
  parameters.struct_size = sizeof(parameters);
  parameters.parent_window = view->GetWindowHandle();
  parameters.platform_view_type = name.c_str();
  parameters.user_data = type->second.user_data;
  parameters.platform_view_id = id;
  parameters.visual = visual.Get();

  FlutterPlatformViewInstance instance = {};
  instance.struct_size = sizeof(instance);
  if (!type->second.factory(&parameters, &instance)) {
    view->RemovePlatformViewVisual(id);
    return false;
  }
  FML_DCHECK(instance.destroy != nullptr);
  platform_views_->emplace(id, instance);
  return true;
}

bool PlatformViewPlugin::DisposePlatformView(PlatformViewId id) {
  auto node = platform_views_->extract(id);
  if (!node) {
    return false;
  }

  // Destroying the focused window would leave the app without keyboard focus.
  if (focused_platform_view_ == id) {
    if (HasFocusedPlatformView()) {
      engine_->view(kImplicitViewId)->Focus();
    }
    focused_platform_view_ = std::nullopt;
  }

  node.mapped().destroy(node.mapped().user_data);

  if (engine_) {
    if (FlutterWindowsView* view = engine_->view(kImplicitViewId)) {
      view->RemovePlatformViewVisual(id);
    }
    // Identifiers are reused after a hot restart. Forget the size so that the
    // next platform view is told its size.
    engine_->PostRasterThreadTask([this, id] { presented_sizes_.erase(id); });
  }
  return true;
}

bool PlatformViewPlugin::FocusPlatformView(PlatformViewId id,
                                           FocusChangeDirection direction,
                                           bool focus) {
  auto instance = platform_views_->find(id);
  if (instance == platform_views_->end()) {
    return false;
  }
  if (focus) {
    if (focused_platform_view_ == id && HasFocusedPlatformView()) {
      return true;
    }
    if (!instance->second.focus) {
      return false;
    }
    focused_platform_view_ = id;
    instance->second.focus(
        instance->second.user_data,
        static_cast<FlutterDesktopPlatformViewFocusDirection>(direction));
    return true;
  }

  // Take focus back, unless it has already moved elsewhere. If it moved to
  // another app, taking it back would activate this app.
  if (focused_platform_view_ == id) {
    if (HasFocusedPlatformView()) {
      engine_->view(kImplicitViewId)->Focus();
    }
    focused_platform_view_ = std::nullopt;
  }
  return true;
}

}  // namespace flutter
