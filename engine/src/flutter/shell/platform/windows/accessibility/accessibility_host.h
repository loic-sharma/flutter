// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_HOST_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_HOST_H_

#include <windows.h>

#include <memory>
#include <optional>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/alert_platform_node_delegate.h"
#include "flutter/shell/platform/windows/view/win32_window.h"
#include "flutter/third_party/accessibility/ax/platform/ax_fragment_root_delegate_win.h"
#include "flutter/third_party/accessibility/ax/platform/ax_fragment_root_win.h"
#include "flutter/third_party/accessibility/ax/platform/ax_platform_node_win.h"
#include "flutter/third_party/accessibility/gfx/native_widget_types.h"

namespace flutter {
namespace windows_embedder {

// Hosts Win32 WM_GETOBJECT handling and the AXFragmentRootWin / alert node
// lifetime for a Flutter view window.
class AccessibilityHost : public WindowMessageHandler {
 public:
  // Narrow interface connecting AccessibilityHost to the owning view.
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Notifies the engine/view that semantics should be enabled or disabled.
    virtual void OnUpdateSemanticsEnabled(bool enabled) = 0;

    // Returns the fragment root delegate (typically AccessibilityBridgeWindows)
    // or nullptr if semantics are not currently enabled.
    virtual ui::AXFragmentRootDelegateWin* GetAxFragmentRootDelegate() = 0;

    // Returns the native accessible for the semantics tree root, or nullptr if
    // semantics are not currently enabled or have no root yet.
    virtual gfx::NativeViewAccessible GetNativeViewAccessible() = 0;
  };

  explicit AccessibilityHost(Delegate* delegate);
  ~AccessibilityHost() override;

  // Registers this host with |router| for WM_GETOBJECT handling.
  void RegisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

  // Announces |text| using the view's alert accessibility node.
  void AnnounceAlert(const std::wstring& text);

  // Returns the fragment root's native accessible if initialized, or the
  // delegate's root accessible otherwise.
  gfx::NativeViewAccessible GetNativeViewAccessible();

  // Lazily creates |ax_fragment_root_|, |alert_delegate_|, and |alert_node_|
  // for |hwnd|.
  void CreateAxFragmentRoot(HWND hwnd);

  // Tears down |alert_node_|, |alert_delegate_|, and |ax_fragment_root_| when
  // semantics are disabled or the host is destroyed.
  void ResetAxFragmentRoot();

  ui::AXFragmentRootWin* ax_fragment_root() const {
    return ax_fragment_root_.get();
  }
  AlertPlatformNodeDelegate* alert_delegate() const {
    return alert_delegate_.get();
  }
  ui::AXPlatformNodeWin* alert_node() const { return alert_node_.get(); }

 protected:
  // Virtual wrapper around AXPlatformNodeWin::NotifyAccessibilityEvent for
  // unit testability.
  virtual void NotifyWinEvent(ui::AXPlatformNodeWin* node,
                              ax::mojom::Event event);

 private:
  LRESULT OnGetObject(HWND hwnd, WPARAM wparam, LPARAM lparam);

  Delegate* delegate_;
  std::unique_ptr<ui::AXFragmentRootWin> ax_fragment_root_;
  std::unique_ptr<AlertPlatformNodeDelegate> alert_delegate_;
  std::unique_ptr<ui::AXPlatformNodeWin> alert_node_;

  FML_DISALLOW_COPY_AND_ASSIGN(AccessibilityHost);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_HOST_H_
