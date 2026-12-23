// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/accessibility/accessibility_host.h"

#include <oleacc.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include "flutter/fml/logging.h"
#include "flutter/fml/platform/win/wstring_conversion.h"

namespace flutter {
namespace windows_embedder {

AccessibilityHost::AccessibilityHost(Delegate* delegate) : delegate_(delegate) {
  FML_DCHECK(delegate_);
}

AccessibilityHost::~AccessibilityHost() {
  ResetAxFragmentRoot();
}

void AccessibilityHost::RegisterMessageHandlers(WindowMessageRouter& router) {
  router.RegisterHandler(WM_GETOBJECT, this);
}

std::optional<LRESULT> AccessibilityHost::HandleWindowMessage(HWND hwnd,
                                                              UINT message,
                                                              WPARAM wparam,
                                                              LPARAM lparam) {
  if (message == WM_GETOBJECT) {
    LRESULT lresult = OnGetObject(hwnd, wparam, lparam);
    if (lresult) {
      return lresult;
    }
  }
  return std::nullopt;
}

void AccessibilityHost::AnnounceAlert(const std::wstring& text) {
  if (!alert_delegate_ || !alert_node_) {
    return;
  }
  alert_delegate_->SetText(fml::WideStringToUtf16(text));
  NotifyWinEvent(alert_node_.get(), ax::mojom::Event::kAlert);
}

gfx::NativeViewAccessible AccessibilityHost::GetNativeViewAccessible() {
  if (!delegate_ || delegate_->GetNativeViewAccessible() == nullptr) {
    return nullptr;
  }
  if (ax_fragment_root_) {
    return ax_fragment_root_->GetNativeViewAccessible();
  }
  return delegate_->GetNativeViewAccessible();
}

void AccessibilityHost::CreateAxFragmentRoot(HWND hwnd) {
  if (ax_fragment_root_) {
    return;
  }
  ui::AXFragmentRootDelegateWin* fragment_delegate =
      delegate_ ? delegate_->GetAxFragmentRootDelegate() : nullptr;
  ax_fragment_root_ =
      std::make_unique<ui::AXFragmentRootWin>(hwnd, fragment_delegate);
  alert_delegate_ =
      std::make_unique<AlertPlatformNodeDelegate>(*ax_fragment_root_);
  ui::AXPlatformNode* alert_node =
      ui::AXPlatformNodeWin::Create(alert_delegate_.get());
  alert_node_.reset(static_cast<ui::AXPlatformNodeWin*>(alert_node));
  ax_fragment_root_->SetAlertNode(alert_node_.get());
}

void AccessibilityHost::ResetAxFragmentRoot() {
  if (ax_fragment_root_) {
    ax_fragment_root_->SetAlertNode(nullptr);
  }
  alert_node_.reset();
  alert_delegate_.reset();
  ax_fragment_root_.reset();
}

void AccessibilityHost::NotifyWinEvent(ui::AXPlatformNodeWin* node,
                                       ax::mojom::Event event) {
  if (node) {
    node->NotifyAccessibilityEvent(event);
  }
}

LRESULT AccessibilityHost::OnGetObject(HWND hwnd,
                                       WPARAM wparam,
                                       LPARAM lparam) {
  LRESULT reference_result = static_cast<LRESULT>(0L);

  // Only the lower 32 bits of lparam are valid when checking the object id
  // because it sometimes gets sign-extended incorrectly (but not always).
  DWORD obj_id = static_cast<DWORD>(static_cast<DWORD_PTR>(lparam));

  bool is_uia_request = static_cast<DWORD>(UiaRootObjectId) == obj_id;
  bool is_msaa_request = static_cast<DWORD>(OBJID_CLIENT) == obj_id;

  if ((is_uia_request || is_msaa_request) && delegate_) {
    // Enable semantics when Windows queries for MSAA or UIA COM objects.
    delegate_->OnUpdateSemanticsEnabled(true);
  }

  gfx::NativeViewAccessible root_view =
      delegate_ ? delegate_->GetNativeViewAccessible() : nullptr;
  if (root_view) {
    CreateAxFragmentRoot(hwnd);
    if (is_uia_request) {
#ifdef FLUTTER_ENGINE_USE_UIA
      // Retrieve UIA object for the root view.
      Microsoft::WRL::ComPtr<IRawElementProviderSimple> root;
      if (SUCCEEDED(
              ax_fragment_root_->GetNativeViewAccessible()->QueryInterface(
                  IID_PPV_ARGS(&root)))) {
        reference_result =
            ::UiaReturnRawElementProvider(hwnd, wparam, lparam, root.Get());
      } else {
        FML_LOG(ERROR) << "Failed to query AX fragment root.";
      }
#endif  // FLUTTER_ENGINE_USE_UIA
    } else if (is_msaa_request) {
      // Return the IAccessible (and IAccessibleEx when enabled) for the root
      // view.
      Microsoft::WRL::ComPtr<IAccessible> root;
      if (SUCCEEDED(
              ax_fragment_root_->GetNativeViewAccessible()->QueryInterface(
                  IID_PPV_ARGS(&root)))) {
        reference_result =
            ::LresultFromObject(IID_IAccessible, wparam, root.Get());
      }
    }
  }
  return reference_result;
}

}  // namespace windows_embedder
}  // namespace flutter
