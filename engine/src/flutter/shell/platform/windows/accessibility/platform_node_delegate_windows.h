// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_PLATFORM_NODE_DELEGATE_WINDOWS_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_PLATFORM_NODE_DELEGATE_WINDOWS_H_

#include <windows.h>

#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/accessibility_bridge.h"
#include "flutter/shell/platform/common/flutter_platform_node_delegate.h"
#include "flutter/third_party/accessibility/ax/platform/ax_platform_node.h"
#include "flutter/third_party/accessibility/ax/platform/ax_unique_id.h"

namespace flutter {
namespace windows_embedder {

// The Windows implementation of FlutterPlatformNodeDelegate.
//
// This class implements a wrapper around the Windows accessibility objects
// that compose the accessibility tree.
class PlatformNodeDelegateWindows : public FlutterPlatformNodeDelegate {
 public:
  // Narrow interface for querying the host view's window handle and
  // accessibility mode.
  class ViewDelegate {
   public:
    virtual ~ViewDelegate() = default;

    // Returns the HWND associated with the host view.
    virtual HWND GetWindowHandle() const = 0;

    // Returns whether IAccessibleEx / UIA exposure is enabled.
    virtual bool IsIAccessibleExEnabled() const = 0;
  };

  PlatformNodeDelegateWindows(std::weak_ptr<AccessibilityBridge> bridge,
                              ViewDelegate* view_delegate);
  ~PlatformNodeDelegateWindows() override;

  // |ui::AXPlatformNodeDelegate|
  bool IsIAccessibleExEnabled() override;

  // |ui::AXPlatformNodeDelegate|
  void Init(std::weak_ptr<OwnerBridge> bridge, ui::AXNode* node) override;

  // |ui::AXPlatformNodeDelegate|
  gfx::NativeViewAccessible GetNativeViewAccessible() override;

  // |ui::AXPlatformNodeDelegate|
  gfx::NativeViewAccessible HitTestSync(
      int screen_physical_pixel_x,
      int screen_physical_pixel_y) const override;

  // |FlutterPlatformNodeDelegate|
  gfx::Rect GetBoundsRect(
      const ui::AXCoordinateSystem coordinate_system,
      const ui::AXClippingBehavior clipping_behavior,
      ui::AXOffscreenResult* offscreen_result) const override;

  // Dispatches a Windows accessibility event of the specified type, generated
  // by the accessibility node associated with this object. This is a
  // convenience wrapper around |NotifyAccessibilityEvent|.
  virtual void DispatchWinAccessibilityEvent(ax::mojom::Event event_type);

  // Sets the accessibility focus to the accessibility node associated with
  // this object.
  void SetFocus();

  // |ui::AXPlatformNodeDelegate|
  gfx::AcceleratedWidget GetTargetForNativeAccessibilityEvent() override;

  // |FlutterPlatformNodeDelegate|
  ui::AXPlatformNode* GetPlatformNode() const override;

 private:
  ui::AXPlatformNode* ax_platform_node_ = nullptr;
  std::weak_ptr<AccessibilityBridge> bridge_;
  ViewDelegate* view_delegate_;

  FML_DISALLOW_COPY_AND_ASSIGN(PlatformNodeDelegateWindows);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_PLATFORM_NODE_DELEGATE_WINDOWS_H_
