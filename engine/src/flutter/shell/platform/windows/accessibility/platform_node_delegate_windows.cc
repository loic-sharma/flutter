// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/accessibility/platform_node_delegate_windows.h"

#include <oleacc.h>

#include "flutter/fml/logging.h"
#include "flutter/third_party/accessibility/ax/ax_clipping_behavior.h"
#include "flutter/third_party/accessibility/ax/ax_coordinate_system.h"

namespace flutter {
namespace windows_embedder {

PlatformNodeDelegateWindows::PlatformNodeDelegateWindows(
    std::weak_ptr<AccessibilityBridge> bridge,
    ViewDelegate* view_delegate)
    : bridge_(bridge), view_delegate_(view_delegate) {
  FML_DCHECK(!bridge_.expired())
      << "Expired AccessibilityBridge passed to node delegate";
  FML_DCHECK(view_delegate_);
}

PlatformNodeDelegateWindows::~PlatformNodeDelegateWindows() {
  if (ax_platform_node_) {
    ax_platform_node_->Destroy();
  }
}

bool PlatformNodeDelegateWindows::IsIAccessibleExEnabled() {
  return view_delegate_->IsIAccessibleExEnabled();
}

void PlatformNodeDelegateWindows::Init(std::weak_ptr<OwnerBridge> bridge,
                                       ui::AXNode* node) {
  FlutterPlatformNodeDelegate::Init(bridge, node);
  ax_platform_node_ = ui::AXPlatformNode::Create(this);
  FML_DCHECK(ax_platform_node_) << "Failed to create AXPlatformNode";
}

gfx::NativeViewAccessible
PlatformNodeDelegateWindows::GetNativeViewAccessible() {
  FML_DCHECK(ax_platform_node_) << "AXPlatformNode hasn't been created";
  return ax_platform_node_->GetNativeViewAccessible();
}

gfx::NativeViewAccessible PlatformNodeDelegateWindows::HitTestSync(
    int screen_physical_pixel_x,
    int screen_physical_pixel_y) const {
  ui::AXOffscreenResult result;
  gfx::Rect rect = GetBoundsRect(ui::AXCoordinateSystem::kScreenPhysicalPixels,
                                 ui::AXClippingBehavior::kUnclipped, &result);
  gfx::Point screen_point(screen_physical_pixel_x, screen_physical_pixel_y);
  if (!rect.Contains(screen_point)) {
    return nullptr;
  }

  auto bridge = bridge_.lock();
  FML_DCHECK(bridge);
  for (const ui::AXNode* child : GetAXNode()->children()) {
    std::shared_ptr<PlatformNodeDelegateWindows> win_delegate =
        std::static_pointer_cast<PlatformNodeDelegateWindows>(
            bridge->GetFlutterPlatformNodeDelegateFromID(child->id()).lock());
    FML_DCHECK(win_delegate)
        << "No FlutterPlatformNodeDelegate found for node " << child->id();
    auto hit_view = win_delegate->HitTestSync(screen_physical_pixel_x,
                                              screen_physical_pixel_y);
    if (hit_view) {
      return hit_view;
    }
  }

  return ax_platform_node_->GetNativeViewAccessible();
}

gfx::Rect PlatformNodeDelegateWindows::GetBoundsRect(
    const ui::AXCoordinateSystem coordinate_system,
    const ui::AXClippingBehavior clipping_behavior,
    ui::AXOffscreenResult* offscreen_result) const {
  gfx::Rect bounds = FlutterPlatformNodeDelegate::GetBoundsRect(
      coordinate_system, clipping_behavior, offscreen_result);
  POINT origin{bounds.x(), bounds.y()};
  POINT extent{bounds.x() + bounds.width(), bounds.y() + bounds.height()};
  HWND hwnd = view_delegate_->GetWindowHandle();
  ::ClientToScreen(hwnd, &origin);
  ::ClientToScreen(hwnd, &extent);
  return gfx::Rect(origin.x, origin.y, extent.x - origin.x,
                   extent.y - origin.y);
}

void PlatformNodeDelegateWindows::DispatchWinAccessibilityEvent(
    ax::mojom::Event event_type) {
  if (ax_platform_node_) {
    ax_platform_node_->NotifyAccessibilityEvent(event_type);
  }
}

void PlatformNodeDelegateWindows::SetFocus() {
  VARIANT varchild{};
  varchild.vt = VT_I4;
  varchild.lVal = CHILDID_SELF;
  GetNativeViewAccessible()->accSelect(SELFLAG_TAKEFOCUS, varchild);
}

gfx::AcceleratedWidget
PlatformNodeDelegateWindows::GetTargetForNativeAccessibilityEvent() {
  return view_delegate_->GetWindowHandle();
}

ui::AXPlatformNode* PlatformNodeDelegateWindows::GetPlatformNode() const {
  return ax_platform_node_;
}

}  // namespace windows_embedder
}  // namespace flutter
