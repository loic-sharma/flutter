// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/policies/modal_policy.h"

#include <algorithm>

#include "flutter/shell/platform/windows/view/flutter_view_controller.h"
#include "flutter/shell/platform/windows/windowing/host_window.h"

namespace flutter {
namespace windows_embedder {

namespace {

int64_t GetWindowSortKey(const HostWindow* window) {
  if (window && window->view_controller() &&
      window->view_controller()->view()) {
    return window->view_controller()->view()->view_id();
  }
  return window ? static_cast<int64_t>(window->creation_sequence()) : -1;
}

}  // namespace

void ModalPolicy::OnWindowCreated(HWND hwnd, bool has_owner) {
  if (!hwnd || !has_owner) {
    return;
  }

  if (HMENU menu = ::GetSystemMenu(hwnd, FALSE)) {
    ::EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
  }
  UpdateModalState(hwnd);
}

// static
std::vector<HostWindow*> ModalPolicy::GetOwnedWindows(HWND owner_hwnd) {
  std::vector<HostWindow*> owned_windows;
  if (!owner_hwnd) {
    return owned_windows;
  }

  struct EnumData {
    HWND owner_window_handle;
    std::vector<HostWindow*>* owned_windows;
  } data{owner_hwnd, &owned_windows};

  ::EnumWindows(
      [](HWND hwnd, LPARAM lparam) -> BOOL {
        auto* const enum_data = reinterpret_cast<EnumData*>(lparam);
        if (::GetWindow(hwnd, GW_OWNER) == enum_data->owner_window_handle) {
          HostWindow* const window = HostWindow::GetThisFromHandle(hwnd);
          if (window && !window->is_being_destroyed() &&
              window->modal_policy() != nullptr) {
            enum_data->owned_windows->push_back(window);
          }
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&data));

  return owned_windows;
}

// static
void ModalPolicy::EnableRecursively(HWND hwnd, bool enable) {
  if (!hwnd) {
    return;
  }
  ::EnableWindow(hwnd, enable ? TRUE : FALSE);

  for (HostWindow* const owned : GetOwnedWindows(hwnd)) {
    EnableRecursively(owned->GetWindowHandle(), enable);
  }
}

// static
void ModalPolicy::DisableRecursively(HWND hwnd) {
  EnableRecursively(hwnd, false);
}

// static
HostWindow* ModalPolicy::FindFirstEnabledDescendant(HWND hwnd) {
  if (!hwnd) {
    return nullptr;
  }
  if (::IsWindowEnabled(hwnd)) {
    return HostWindow::GetThisFromHandle(hwnd);
  }

  for (HostWindow* const owned : GetOwnedWindows(hwnd)) {
    if (HostWindow* const result =
            FindFirstEnabledDescendant(owned->GetWindowHandle())) {
      return result;
    }
  }

  return nullptr;
}

// static
void ModalPolicy::UpdateModalStateLayer(HWND root) {
  if (!root) {
    return;
  }

  std::vector<HostWindow*> children = GetOwnedWindows(root);
  if (children.empty()) {
    ::EnableWindow(root, TRUE);
    return;
  }

  ::EnableWindow(root, FALSE);

  auto latest_child_it = std::max_element(
      children.begin(), children.end(), [](HostWindow* a, HostWindow* b) {
        return GetWindowSortKey(a) < GetWindowSortKey(b);
      });
  HostWindow* const latest_child = *latest_child_it;

  for (HostWindow* const child : children) {
    if (child == latest_child) {
      UpdateModalStateLayer(child->GetWindowHandle());
    } else {
      DisableRecursively(child->GetWindowHandle());
    }
  }
}

// static
void ModalPolicy::UpdateModalState(HWND hwnd) {
  if (!hwnd) {
    return;
  }

  HWND root = hwnd;
  while (HWND const owner = ::GetWindow(root, GW_OWNER)) {
    if (!HostWindow::GetThisFromHandle(owner)) {
      break;
    }
    root = owner;
  }
  UpdateModalStateLayer(root);
}

// static
bool ModalPolicy::RedirectActivationIfDisabled(HWND hwnd) {
  if (!hwnd || ::IsWindowEnabled(hwnd)) {
    return false;
  }

  if (HostWindow* const descendant = FindFirstEnabledDescendant(hwnd)) {
    if (descendant->GetWindowHandle() != hwnd) {
      ::SetActiveWindow(descendant->GetWindowHandle());
      return true;
    }
  }
  return false;
}

}  // namespace windows_embedder
}  // namespace flutter
