// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_MODAL_POLICY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_MODAL_POLICY_H_

#include <windows.h>

#include <functional>
#include <vector>

#include "flutter/fml/macros.h"

namespace flutter {
namespace windows_embedder {

class HostWindow;

// Policy governing modal ownership chains for Dialog HostWindows:
// - Disables SC_CLOSE on owned dialogs' system menu
// - Walks the owner tree to enable only the latest leaf modal dialog
// - Redirects WM_ACTIVATE on disabled owners to the first enabled descendant
// - Recomputes modal state and focuses the owner's root view on WM_DESTROY
class ModalPolicy {
 public:
  ModalPolicy() = default;
  ~ModalPolicy() = default;

  // Initializes system-menu and modal state after |hwnd| is created with an
  // optional |owner_window|.
  void OnWindowCreated(HWND hwnd, bool has_owner);

  // Recursively enables or disables |hwnd| and all active owned HostWindows.
  static void EnableRecursively(HWND hwnd, bool enable);

  // Recursively disables |hwnd| and all active owned HostWindows.
  static void DisableRecursively(HWND hwnd);

  // Returns the first enabled HostWindow descendant in the modal ownership
  // tree rooted at |hwnd|, or nullptr if none is enabled.
  static HostWindow* FindFirstEnabledDescendant(HWND hwnd);

  // Updates enabled/disabled state across the subtree rooted at |root|,
  // keeping only the most recently created leaf branch enabled.
  static void UpdateModalStateLayer(HWND root);

  // Walks up the GW_OWNER chain from |hwnd| to the root owner and updates the
  // entire branch via |UpdateModalStateLayer|.
  static void UpdateModalState(HWND hwnd);

  // Returns active (non-destroying) HostWindows directly owned by |owner_hwnd|.
  static std::vector<HostWindow*> GetOwnedWindows(HWND owner_hwnd);

  // Handles WM_ACTIVATE redirection when a disabled window receives activation.
  // Returns true if activation was redirected to an enabled descendant.
  static bool RedirectActivationIfDisabled(HWND hwnd);

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(ModalPolicy);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_MODAL_POLICY_H_
