// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_H_

#include <windows.h>

#include <dxgi.h>

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/accessibility/accessibility_bridge_windows.h"
#include "flutter/shell/platform/windows/accessibility/accessibility_host.h"
#include "flutter/shell/platform/windows/graphics/compositor.h"
#include "flutter/shell/platform/windows/graphics/render_surface.h"
#include "flutter/shell/platform/windows/input/direct_manipulation_controller.h"
#include "flutter/shell/platform/windows/input/ime_controller.h"
#include "flutter/shell/platform/windows/input/keyboard_input_controller.h"
#include "flutter/shell/platform/windows/input/pointer_input_controller.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/resize_coordinator.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

class Engine;
class ViewModifier;

struct PhysicalWindowBounds {
  size_t width = 0;
  size_t height = 0;
};

// Delegate interface for views whose size is controlled by Flutter content
// rather than fixed by the host window.
class FlutterViewSizingDelegate {
 public:
  virtual ~FlutterViewSizingDelegate() = default;

  virtual void DidUpdateViewSize(size_t width, size_t height) = 0;
  virtual PhysicalWindowBounds GetWorkArea() const = 0;
};

// Represents a single Flutter view backed by a Win32Window, RenderSurface,
// ResizeCoordinator, and composable input/IME/DirectManipulation controllers.
class FlutterView : public RenderTarget,
                    public WindowMessageHandler,
                    public PointerInputDelegate,
                    public KeyboardInputController::Delegate,
                    public ImeController::Delegate,
                    public AccessibilityHost::Delegate,
                    public AccessibilityBridgeWindows::Delegate {
 public:
  FlutterView(FlutterViewId view_id,
              Engine* engine,
              std::unique_ptr<Win32Window> window,
              bool is_sized_to_content = false,
              const flutter::BoxConstraints& box_constraints =
                  flutter::BoxConstraints(),
              FlutterViewSizingDelegate* sizing_delegate = nullptr,
              std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  ~FlutterView() override;

  FlutterViewId view_id() const { return view_id_; }
  bool IsImplicitView() const;

  HWND GetWindowHandle() const override;
  Engine* GetEngine() const { return engine_; }
  Win32Window* window() const { return window_.get(); }
  RenderSurface* render_surface() const { return render_surface_.get(); }
  ResizeCoordinator* resize_coordinator() const {
    return resize_coordinator_.get();
  }
  PointerInputController* pointer_controller() const {
    return pointer_controller_.get();
  }
  DirectManipulationController* direct_manipulation_controller() const {
    return direct_manipulation_.get();
  }
  KeyboardInputController* keyboard_controller() const {
    return keyboard_controller_.get();
  }
  ImeController* ime_controller() const { return ime_controller_.get(); }
  AccessibilityHost* accessibility_host() const {
    return accessibility_host_.get();
  }
  std::weak_ptr<AccessibilityBridgeWindows> accessibility_bridge() const {
    return accessibility_bridge_;
  }

  // Configures the EGL window surface backing this view if EGL is available.
  virtual bool CreateRenderSurface();
  virtual void DestroyRenderSurface();
  virtual bool ResizeRenderSurface(size_t width, size_t height);

  // Stops DirectManipulation polling on this view during shutdown.
  void StopDirectManipulation();

  // Sends initial metrics for implicit views. Non-implicit views supply their
  // initial metrics in FlutterAddViewInfo.
  virtual void SendInitialBounds();

  // Requests a new frame when no resize is currently in flight.
  virtual void ForceRedraw();

  // Handles platform-thread window size changes, synchronizing OpenGL surface
  // resizes via ResizeCoordinator when needed.
  virtual bool OnWindowSizeChanged(size_t width, size_t height);

  // Handles DPI updates from Win32 messages.
  virtual void OnWindowDpiChanged(UINT dpi);

  // Called when DWM composition toggles; updates surface swap interval.
  virtual void OnDwmCompositionChanged();

  // Updates IME caret rect or resets composing state from TextInputPlugin.
  virtual void OnCursorRectUpdated(const Rect& rect);
  virtual void OnResetImeComposing();

  // Accessibility & semantics integration:
  virtual void UpdateSemanticsEnabled(bool enabled);
  void OnSemanticsUpdate(const FlutterSemanticsUpdate2* update);
  virtual void AnnounceAlert(const std::wstring& text);
  virtual std::shared_ptr<AccessibilityBridgeWindows>
  CreateAccessibilityBridge();

  // AccessibilityHost::Delegate implementation:
  void OnUpdateSemanticsEnabled(bool enabled) override;
  ui::AXFragmentRootDelegateWin* GetAxFragmentRootDelegate() override;
  gfx::NativeViewAccessible GetNativeViewAccessible() override;

  // AccessibilityBridgeWindows::Delegate implementation:
  bool IsIAccessibleExEnabled() const override;
  void DispatchSemanticsAction(AccessibilityNodeId target,
                               FlutterSemanticsAction action,
                               fml::MallocMapping data) override;

  bool NeedsVsync() const;

  bool IsSizedToContent() const { return is_sized_to_content_; }
  void SetSizedToContent(bool sized_to_content);

  flutter::BoxConstraints GetConstraints() const;
  FlutterWindowMetricsEvent CreateWindowMetricsEvent() const;

  void SetFirstFrameCallback(fml::closure callback);
  void FireFirstFrameCallbackIfSet();

  virtual bool Focus();
  IDXGIAdapter* GetGraphicsAdapter();

  // RenderTarget implementation:
  egl::WindowSurface* surface() const override;
  bool OnEmptyFrameGenerated() override;
  bool OnFrameGenerated(size_t width, size_t height) override;
  void OnFramePresented() override;
  bool ClearSurface() override;
  bool PresentSoftwareBitmap(const void* allocation,
                             size_t row_bytes,
                             size_t height) override;

  // WindowMessageHandler implementation:
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

  // PointerInputDelegate implementation:
  FlutterViewId GetViewId() const override;
  void SendPointerEvent(const FlutterPointerEvent& event) override;
  void SyncModifiersIfNeeded(int modifiers_state) override;
  LPARAM GetMessageExtraInfo() const override;
  HWND GetCapture() const override;
  HWND SetCapture(HWND hwnd) override;
  BOOL ReleaseCapture() override;
  BOOL TrackMouseEvent(LPTRACKMOUSEEVENT tme) override;
  BOOL GetCursorPos(LPPOINT point) const override;
  BOOL ScreenToClient(HWND hwnd, LPPOINT point) const override;
  UINT GetWheelScrollLines() const override;

  // KeyboardInputController::Delegate & ImeController::Delegate:
  void OnText(const std::u16string& text) override;
  void OnKey(int key,
             int scancode,
             int action,
             char32_t character,
             bool extended,
             bool was_down,
             KeyEventCallback callback) override;
  void OnComposeBegin() override;
  void OnComposeCommit() override;
  void OnComposeEnd() override;
  void OnComposeChange(const std::u16string& text, int cursor_pos) override;
  BOOL Win32PeekMessage(LPMSG lp_msg,
                        UINT w_msg_filter_min,
                        UINT w_msg_filter_max,
                        UINT w_remove_msg) override;
  uint32_t Win32MapVkToChar(uint32_t virtual_key) override;
  UINT Win32DispatchMessage(UINT msg, WPARAM wparam, LPARAM lparam) override;
  LRESULT Win32DefWindowProc(HWND hwnd,
                             UINT msg,
                             WPARAM wparam,
                             LPARAM lparam) override;

 private:
  friend class ViewModifier;

  PhysicalWindowBounds GetPhysicalWindowBounds() const;
  FlutterEngineDisplayId GetDisplayId() const;
  void SendWindowMetrics(size_t width, size_t height, double pixel_ratio) const;
  void RegisterMessageHandlers();
  void UnregisterMessageHandlers();

  FlutterViewId view_id_;
  Engine* engine_;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  std::unique_ptr<Win32Window> window_;
  std::unique_ptr<RenderSurface> render_surface_;
  std::unique_ptr<ResizeCoordinator> resize_coordinator_;
  std::unique_ptr<DirectManipulationController> direct_manipulation_;
  std::unique_ptr<PointerInputController> pointer_controller_;
  std::unique_ptr<KeyboardInputController> keyboard_controller_;
  std::unique_ptr<ImeController> ime_controller_;
  std::unique_ptr<AccessibilityHost> accessibility_host_;
  std::shared_ptr<AccessibilityBridgeWindows> accessibility_bridge_;

  bool semantics_enabled_ = false;
  bool is_sized_to_content_ = false;
  flutter::BoxConstraints box_constraints_;
  FlutterViewSizingDelegate* sizing_delegate_ = nullptr;

  fml::closure first_frame_callback_;
  std::mutex first_frame_callback_mutex_;

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterView);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_FLUTTER_VIEW_H_
