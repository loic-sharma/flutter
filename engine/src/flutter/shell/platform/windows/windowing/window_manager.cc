// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/window_manager.h"

#include <mutex>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/platform/display_manager.h"
#include "flutter/shell/platform/windows/services/lifecycle_manager.h"
#include "flutter/shell/platform/windows/services/window_proc_delegate_manager.h"
#include "flutter/shell/platform/windows/windowing/policies/sizing_policy.h"
#include "third_party/dart/runtime/include/dart_api.h"

namespace flutter {
namespace windows_embedder {

namespace {

std::mutex& WindowManagerRegistryMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

std::unordered_map<Engine*, WindowManager*>& WindowManagerRegistry() {
  static auto* registry = new std::unordered_map<Engine*, WindowManager*>();
  return *registry;
}

}  // namespace

WindowManager::WindowManager(Engine* engine) : engine_(engine) {
  if (engine_) {
    std::lock_guard<std::mutex> lock(WindowManagerRegistryMutex());
    WindowManagerRegistry()[engine_] = this;
  }
}

WindowManager::~WindowManager() {
  if (engine_) {
    std::lock_guard<std::mutex> lock(WindowManagerRegistryMutex());
    auto it = WindowManagerRegistry().find(engine_);
    if (it != WindowManagerRegistry().end() && it->second == this) {
      WindowManagerRegistry().erase(it);
    }
  }
  OnEngineShutdown();
}

// static
WindowManager* WindowManager::FromEngine(Engine* engine) {
  if (!engine) {
    return nullptr;
  }
  std::lock_guard<std::mutex> lock(WindowManagerRegistryMutex());
  auto it = WindowManagerRegistry().find(engine);
  return it != WindowManagerRegistry().end() ? it->second : nullptr;
}

void WindowManager::Initialize(const flutter::WindowingInitRequest* request) {
  if (!request) {
    return;
  }
  on_message_ = request->on_message;
  if (Dart_CurrentIsolate() != nullptr) {
    isolate_.emplace(flutter::Isolate::Current());
  } else {
    isolate_.reset();
  }
}

FlutterViewId WindowManager::RegisterCreatedWindow(
    std::unique_ptr<HostWindow> window) {
  if (!window || !window->GetWindowHandle()) {
    FML_LOG(ERROR) << "Failed to create host window";
    return -1;
  }
  if (!window->view_controller() || !window->view_controller()->view()) {
    FML_LOG(ERROR) << "Host window created without a FlutterView";
    return -1;
  }

  FlutterViewId const view_id = window->view_controller()->view()->view_id();
  HWND const hwnd = window->GetWindowHandle();
  active_windows_[hwnd] = std::move(window);
  return view_id;
}

FlutterViewId WindowManager::CreateRegularWindow(
    const flutter::RegularWindowCreationRequest* request) {
  if (!request) {
    return -1;
  }
  auto window = HostWindow::CreateRegularWindow(
      this, engine_, request->preferred_size,
      SizingPolicy::FromWindowConstraints(request->preferred_constraints),
      request->title, request->sized_to_content, request->resizable);
  return RegisterCreatedWindow(std::move(window));
}

FlutterViewId WindowManager::CreateDialogWindow(
    const flutter::DialogWindowCreationRequest* request) {
  if (!request) {
    return -1;
  }
  std::optional<HWND> owner = request->parent_or_null
                                  ? std::optional<HWND>(request->parent_or_null)
                                  : std::nullopt;
  auto window = HostWindow::CreateDialogWindow(
      this, engine_, request->preferred_size,
      SizingPolicy::FromWindowConstraints(request->preferred_constraints),
      request->title, owner, request->sized_to_content, request->resizable);
  return RegisterCreatedWindow(std::move(window));
}

FlutterViewId WindowManager::CreateTooltipWindow(
    const flutter::TooltipWindowCreationRequest* request) {
  if (!request) {
    return -1;
  }
  auto window = HostWindow::CreateTooltipWindow(
      this, engine_,
      SizingPolicy::FromWindowConstraints(request->preferred_constraints),
      request->get_position_callback, request->parent);
  return RegisterCreatedWindow(std::move(window));
}

FlutterViewId WindowManager::CreatePopupWindow(
    const flutter::PopupWindowCreationRequest* request) {
  if (!request) {
    return -1;
  }
  auto window = HostWindow::CreatePopupWindow(
      this, engine_,
      SizingPolicy::FromWindowConstraints(request->preferred_constraints),
      request->get_position_callback, request->parent);
  return RegisterCreatedWindow(std::move(window));
}

FlutterViewId WindowManager::CreateSatelliteWindow(
    const flutter::SatelliteWindowCreationRequest* request) {
  if (!request) {
    return -1;
  }
  auto window = HostWindow::CreateSatelliteWindow(
      this, engine_, request->preferred_size,
      SizingPolicy::FromWindowConstraints(request->preferred_constraints),
      request->get_position_callback, request->parent, request->title,
      request->sized_to_content, request->resizable);
  return RegisterCreatedWindow(std::move(window));
}

HWND WindowManager::GetTopLevelWindowHandle(FlutterViewId view_id) const {
  if (engine_) {
    if (FlutterView* view = engine_->view(view_id)) {
      if (HWND view_hwnd = view->GetWindowHandle()) {
        return ::GetAncestor(view_hwnd, GA_ROOT);
      }
    }
  }
  for (const auto& [hwnd, window] : active_windows_) {
    if (window && window->view_controller() &&
        window->view_controller()->view() &&
        window->view_controller()->view()->view_id() == view_id) {
      return hwnd;
    }
  }
  return nullptr;
}

void WindowManager::OnDestroyWindow(HWND hwnd) {
  if (hwnd && ::IsWindow(hwnd)) {
    ::DestroyWindow(hwnd);
  }
}

// static
HostWindow* WindowManager::GetSatelliteWindowFromHandle(HWND hwnd) {
  HostWindow* const window = HostWindow::GetThisFromHandle(hwnd);
  if (!window || window->archetype() != WindowArchetype::kSatellite ||
      !window->positioning_policy()) {
    return nullptr;
  }
  return window;
}

HostWindow* WindowManager::FindWindowByHandle(HWND hwnd) const {
  auto it = active_windows_.find(hwnd);
  return it != active_windows_.end() ? it->second.get() : nullptr;
}

void WindowManager::OnPreEngineRestart() {
  // The isolate state will be completely lost after a hot restart, so notifying
  // the old isolate about destroying windows can erroneously trigger shutdown.
  on_message_ = nullptr;
  isolate_.reset();
  OnEngineShutdown();
}

void WindowManager::OnEngineShutdown() {
  // Destroy active windows before clearing |on_message_| so WM_DESTROY
  // reaches the isolate when shutting down normally. Iterating via begin()
  // avoids invalidation when WM_NCDESTROY erases entries from active_windows_.
  while (!active_windows_.empty()) {
    auto it = active_windows_.begin();
    HWND const hwnd = it->first;
    if (it->second) {
      it->second->Destroy();
    }
    auto after = active_windows_.find(hwnd);
    if (after != active_windows_.end()) {
      active_windows_.erase(after);
    }
  }

  on_message_ = nullptr;
  isolate_.reset();
}

std::optional<LRESULT> WindowManager::OnMessage(HostWindow* window,
                                                HWND hwnd,
                                                UINT message,
                                                WPARAM wparam,
                                                LPARAM lparam) {
  if (engine_) {
    // DisplayManager::HandleWindowMessage and LifecycleManager::WindowProc run
    // once via Engine::TopLevelWindowProc (via OnTopLevelWindowProc before
    // OnMessage). Here we only forward focus transitions not handled by
    // LifecycleManager::WindowProc.
    if (LifecycleManager* lifecycle = engine_->lifecycle_manager()) {
      if (message == WM_ACTIVATE && LOWORD(wparam) == WA_INACTIVE) {
        lifecycle->OnWindowStateEvent(hwnd, WindowStateEvent::kUnfocus);
      } else if (message == WM_KILLFOCUS) {
        lifecycle->OnWindowStateEvent(hwnd, WindowStateEvent::kUnfocus);
      } else if (message == WM_SETFOCUS) {
        lifecycle->OnWindowStateEvent(hwnd, WindowStateEvent::kFocus);
      }
    }
  }

  FlutterView* view = (window && window->view_controller())
                          ? window->view_controller()->view()
                          : nullptr;
  if (!view) {
    return std::nullopt;
  }

  if (on_message_ == nullptr) {
    return std::nullopt;
  }

  flutter::WindowsMessage message_struct = {
      .view_id = view->view_id(),
      .hwnd = hwnd,
      .message = message,
      .wParam = wparam,
      .lParam = lparam,
      .result = 0,
      .handled = false,
  };

  std::optional<flutter::IsolateScope> scope;
  if (isolate_.has_value()) {
    scope.emplace(*isolate_);
  }
  on_message_(&message_struct);
  if (message_struct.handled) {
    return message_struct.result;
  }
  return std::nullopt;
}

std::optional<LRESULT> WindowManager::OnTopLevelWindowProc(HWND hwnd,
                                                           UINT message,
                                                           WPARAM wparam,
                                                           LPARAM lparam) {
  if (engine_ && engine_->window_proc_delegate_manager()) {
    return engine_->window_proc_delegate_manager()->OnTopLevelWindowProc(
        hwnd, message, wparam, lparam);
  }
  return std::nullopt;
}

void WindowManager::OnWindowDestroyed(HostWindow* window, HWND hwnd) {
  if (engine_ && engine_->lifecycle_manager()) {
    engine_->lifecycle_manager()->OnWindowStateEvent(hwnd,
                                                     WindowStateEvent::kHide);
  }
  active_windows_.erase(hwnd);
}

void WindowManager::OnShow(HostWindow* window, HWND hwnd) {
  if (engine_ && engine_->lifecycle_manager()) {
    engine_->lifecycle_manager()->OnWindowStateEvent(hwnd,
                                                     WindowStateEvent::kShow);
  }
}

void WindowManager::OnFocus(HostWindow* window, HWND hwnd) {
  if (engine_ && engine_->lifecycle_manager()) {
    engine_->lifecycle_manager()->OnWindowStateEvent(hwnd,
                                                     WindowStateEvent::kFocus);
  }
}

}  // namespace windows_embedder
}  // namespace flutter
