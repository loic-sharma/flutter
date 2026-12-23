// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/flutter_windows_view.h"

#include <algorithm>
#include <utility>

#include "flutter/common/constants.h"
#include "flutter/fml/platform/win/wstring_conversion.h"
#include "flutter/shell/platform/common/accessibility_bridge.h"
#include "flutter/shell/platform/windows/keyboard_key_channel_handler.h"
#include "flutter/shell/platform/windows/text_input_plugin.h"
#include "flutter/third_party/accessibility/ax/platform/ax_platform_node_win.h"

namespace flutter {

FlutterWindowsView::FlutterWindowsView(
    FlutterViewId view_id,
    FlutterWindowsEngine* engine,
    std::unique_ptr<WindowBindingHandler> window_binding,
    bool is_sized_to_content,
    const BoxConstraints& box_constraints,
    FlutterWindowsViewSizingDelegate* sizing_delegate,
    std::shared_ptr<WindowsProcTable> windows_proc_table)
    : view_id_(view_id),
      engine_(engine),
      binding_handler_(std::move(window_binding)),
      pointer_tracker_(std::make_unique<PointerTracker>(
          view_id,
          [engine](const FlutterPointerEvent& event) {
            engine->SendPointerEvent(event);
          })),
      render_surface_manager_(std::make_unique<RenderSurfaceManager>(
          engine,
          std::move(windows_proc_table),
          [this]() { return GetWindowHandle(); },
          sizing_delegate)),
      is_sized_to_content_(is_sized_to_content),
      box_constraints_(box_constraints),
      sizing_delegate_(sizing_delegate) {
  // Give the binding handler a pointer back to self.
  binding_handler_->SetView(this);
}

FlutterWindowsView::~FlutterWindowsView() {
  // The view owns the child window.
  // Notify the engine the view's child window will no longer be visible.
  engine_->OnWindowStateEvent(GetWindowHandle(), WindowStateEvent::kHide);

  render_surface_manager_->DestroyRenderSurface();
}

bool FlutterWindowsView::OnEmptyFrameGenerated() {
  return render_surface_manager_->OnEmptyFrameGenerated();
}

bool FlutterWindowsView::OnFrameGenerated(size_t width, size_t height) {
  return render_surface_manager_->OnFrameGenerated(width, height,
                                                   IsSizedToContent());
}

void FlutterWindowsView::ForceRedraw() {
  render_surface_manager_->ForceRedraw();
}

// Called on the platform thread.
bool FlutterWindowsView::OnWindowSizeChanged(size_t width, size_t height) {
  if (IsSizedToContent()) {
    // No resize synchronization needed for views sized to content.
    // Still send metrics so the engine renders at the correct viewport size
    // (e.g. after the child window is resized to the host's client area).
    SendWindowMetrics(width, height, binding_handler_->GetDpiScale());
    return true;
  }

  return render_surface_manager_->OnWindowSizeChanged(
      width, height, [this, width, height]() {
        SendWindowMetrics(width, height, binding_handler_->GetDpiScale());
      });
}

void FlutterWindowsView::OnWindowRepaint() {
  ForceRedraw();
}

void FlutterWindowsView::OnPointerMove(double x,
                                       double y,
                                       FlutterPointerDeviceKind device_kind,
                                       int32_t device_id,
                                       uint64_t buttons,
                                       uint32_t rotation,
                                       uint32_t pressure,
                                       int modifiers_state) {
  engine_->keyboard_key_handler()->SyncModifiersIfNeeded(modifiers_state);
  pointer_tracker_->OnPointerMove(x, y, device_kind, device_id, buttons,
                                  rotation, pressure);
}

void FlutterWindowsView::OnPointerDown(double x,
                                       double y,
                                       FlutterPointerDeviceKind device_kind,
                                       int32_t device_id,
                                       uint64_t buttons,
                                       uint32_t rotation,
                                       uint32_t pressure) {
  pointer_tracker_->OnPointerDown(x, y, device_kind, device_id, buttons,
                                  rotation, pressure);
}

void FlutterWindowsView::OnPointerUp(double x,
                                     double y,
                                     FlutterPointerDeviceKind device_kind,
                                     int32_t device_id,
                                     uint64_t buttons) {
  pointer_tracker_->OnPointerUp(x, y, device_kind, device_id, buttons);
}

void FlutterWindowsView::OnPointerLeave(double x,
                                        double y,
                                        FlutterPointerDeviceKind device_kind,
                                        int32_t device_id) {
  pointer_tracker_->OnPointerLeave(x, y, device_kind, device_id);
}

void FlutterWindowsView::OnPointerPanZoomStart(int32_t device_id) {
  PointerLocation point = binding_handler_->GetPrimaryPointerLocation();
  pointer_tracker_->OnPointerPanZoomStart(device_id, point.x, point.y);
}

void FlutterWindowsView::OnPointerPanZoomUpdate(int32_t device_id,
                                                double pan_x,
                                                double pan_y,
                                                double scale,
                                                double rotation) {
  pointer_tracker_->OnPointerPanZoomUpdate(device_id, pan_x, pan_y, scale,
                                           rotation);
}

void FlutterWindowsView::OnPointerPanZoomEnd(int32_t device_id) {
  pointer_tracker_->OnPointerPanZoomEnd(device_id);
}

void FlutterWindowsView::OnText(const std::u16string& text) {
  SendText(text);
}

void FlutterWindowsView::OnKey(int key,
                               int scancode,
                               int action,
                               char32_t character,
                               bool extended,
                               bool was_down,
                               KeyEventCallback callback) {
  SendKey(key, scancode, action, character, extended, was_down, callback);
}

void FlutterWindowsView::OnFocus(FlutterViewFocusState focus_state,
                                 FlutterViewFocusDirection direction) {
  SendFocus(focus_state, direction);
}

void FlutterWindowsView::OnComposeBegin() {
  SendComposeBegin();
}

void FlutterWindowsView::OnComposeCommit() {
  SendComposeCommit();
}

void FlutterWindowsView::OnComposeEnd() {
  SendComposeEnd();
}

void FlutterWindowsView::OnComposeChange(const std::u16string& text,
                                         int cursor_pos) {
  SendComposeChange(text, cursor_pos);
}

void FlutterWindowsView::OnScroll(double x,
                                  double y,
                                  double delta_x,
                                  double delta_y,
                                  int scroll_offset_multiplier,
                                  FlutterPointerDeviceKind device_kind,
                                  int32_t device_id) {
  pointer_tracker_->OnScroll(x, y, delta_x, delta_y, scroll_offset_multiplier,
                             device_kind, device_id);
}

void FlutterWindowsView::OnScrollInertiaCancel(int32_t device_id) {
  PointerLocation point = binding_handler_->GetPrimaryPointerLocation();
  pointer_tracker_->OnScrollInertiaCancel(device_id, point.x, point.y);
}

void FlutterWindowsView::OnUpdateSemanticsEnabled(bool enabled) {
  engine_->UpdateSemanticsEnabled(enabled);
}

gfx::NativeViewAccessible FlutterWindowsView::GetNativeViewAccessible() {
  if (!accessibility_bridge_) {
    return nullptr;
  }

  return accessibility_bridge_->GetChildOfAXFragmentRoot();
}

void FlutterWindowsView::OnCursorRectUpdated(const Rect& rect) {
  binding_handler_->OnCursorRectUpdated(rect);
}

void FlutterWindowsView::OnResetImeComposing() {
  binding_handler_->OnResetImeComposing();
}

// Sends new size information to FlutterEngine.
void FlutterWindowsView::SendWindowMetrics(size_t width,
                                           size_t height,
                                           double pixel_ratio) const {
  FlutterEngineDisplayId display_id = binding_handler_->GetDisplayId();
  FlutterWindowMetricsEvent event = {};
  event.struct_size = sizeof(event);
  event.width = width;
  event.height = height;
  event.has_constraints = true;
  auto const constraints = GetConstraints();
  event.min_width_constraint =
      static_cast<size_t>(constraints.smallest().width());
  event.min_height_constraint =
      static_cast<size_t>(constraints.smallest().height());
  event.max_width_constraint =
      static_cast<size_t>(constraints.biggest().width());
  event.max_height_constraint =
      static_cast<size_t>(constraints.biggest().height());
  event.pixel_ratio = pixel_ratio;
  event.display_id = display_id;
  event.view_id = view_id_;
  engine_->SendWindowMetricsEvent(event);
}

FlutterWindowMetricsEvent FlutterWindowsView::CreateWindowMetricsEvent() const {
  PhysicalWindowBounds bounds = binding_handler_->GetPhysicalWindowBounds();
  double pixel_ratio = binding_handler_->GetDpiScale();
  FlutterEngineDisplayId display_id = binding_handler_->GetDisplayId();

  FlutterWindowMetricsEvent event = {};
  event.struct_size = sizeof(event);
  event.width = bounds.width;
  event.height = bounds.height;
  auto constraints = GetConstraints();
  event.has_constraints = true;
  event.min_width_constraint =
      static_cast<size_t>(constraints.smallest().width());
  event.min_height_constraint =
      static_cast<size_t>(constraints.smallest().height());
  event.max_width_constraint =
      static_cast<size_t>(constraints.biggest().width());
  event.max_height_constraint =
      static_cast<size_t>(constraints.biggest().height());
  event.pixel_ratio = pixel_ratio;
  event.display_id = display_id;
  event.view_id = view_id_;

  return event;
}

void FlutterWindowsView::SendInitialBounds() {
  // Non-implicit views' initial window metrics are sent when the view is added
  // to the engine.
  if (!IsImplicitView()) {
    return;
  }

  engine_->SendWindowMetricsEvent(CreateWindowMetricsEvent());
}

void FlutterWindowsView::SendText(const std::u16string& text) {
  engine_->text_input_plugin()->TextHook(text);
}

void FlutterWindowsView::SendKey(int key,
                                 int scancode,
                                 int action,
                                 char32_t character,
                                 bool extended,
                                 bool was_down,
                                 KeyEventCallback callback) {
  engine_->keyboard_key_handler()->KeyboardHook(
      key, scancode, action, character, extended, was_down,
      [engine = engine_, view_id = view_id_, key, scancode, action, character,
       extended, was_down, callback = std::move(callback)](bool handled) {
        if (!handled) {
          engine->text_input_plugin()->KeyboardHook(
              key, scancode, action, character, extended, was_down);
        }
        if (engine->view(view_id)) {
          callback(handled);
        }
      });
}

void FlutterWindowsView::SendFocus(FlutterViewFocusState focus_state,
                                   FlutterViewFocusDirection direction) {
  FlutterViewFocusEvent event = {};
  event.struct_size = sizeof(event);
  event.view_id = view_id_;
  event.state = focus_state;
  event.direction = direction;
  engine_->SendViewFocusEvent(event);
}

void FlutterWindowsView::SendComposeBegin() {
  engine_->text_input_plugin()->ComposeBeginHook();
}

void FlutterWindowsView::SendComposeCommit() {
  engine_->text_input_plugin()->ComposeCommitHook();
}

void FlutterWindowsView::SendComposeEnd() {
  engine_->text_input_plugin()->ComposeEndHook();
}

void FlutterWindowsView::SendComposeChange(const std::u16string& text,
                                           int cursor_pos) {
  engine_->text_input_plugin()->ComposeChangeHook(text, cursor_pos);
}

void FlutterWindowsView::SetFirstFrameCallback(fml::closure callback) {
  std::scoped_lock lock(first_frame_callback_mutex_);
  first_frame_callback_ = std::move(callback);
}

void FlutterWindowsView::FireFirstFrameCallbackIfSet() {
  std::scoped_lock lock(first_frame_callback_mutex_);
  if (first_frame_callback_) {
    fml::closure callback = std::move(first_frame_callback_);
    first_frame_callback_ = nullptr;
    engine_->task_runner()->PostTask(std::move(callback));
  }
}

void FlutterWindowsView::OnFramePresented() {
  // Called on the engine's raster thread.
  FireFirstFrameCallbackIfSet();
  render_surface_manager_->OnFramePresented();
}

bool FlutterWindowsView::ClearSoftwareBitmap() {
  return binding_handler_->OnBitmapSurfaceCleared();
}

bool FlutterWindowsView::PresentSoftwareBitmap(const void* allocation,
                                               size_t row_bytes,
                                               size_t height) {
  bool result =
      binding_handler_->OnBitmapSurfaceUpdated(allocation, row_bytes, height);
  if (result) {
    // The software compositor does not call OnFramePresented, so fire the
    // first frame callback here.
    FireFirstFrameCallbackIfSet();
  }
  return result;
}

FlutterViewId FlutterWindowsView::view_id() const {
  return view_id_;
}

bool FlutterWindowsView::IsImplicitView() const {
  return view_id_ == kImplicitViewId;
}

void FlutterWindowsView::CreateRenderSurface() {
  if (engine_->egl_manager()) {
    PhysicalWindowBounds bounds = binding_handler_->GetPhysicalWindowBounds();
    render_surface_manager_->CreateRenderSurface(bounds.width, bounds.height);
  }
}

egl::WindowSurface* FlutterWindowsView::surface() const {
  return render_surface_manager_->surface();
}

void FlutterWindowsView::OnHighContrastChanged() {
  engine_->UpdateHighContrastMode();
}

HWND FlutterWindowsView::GetWindowHandle() const {
  return binding_handler_->GetWindowHandle();
}

FlutterWindowsEngine* FlutterWindowsView::GetEngine() const {
  return engine_;
}

void FlutterWindowsView::AnnounceAlert(const std::wstring& text) {
  auto alert_delegate = binding_handler_->GetAlertDelegate();
  if (!alert_delegate) {
    return;
  }
  alert_delegate->SetText(fml::WideStringToUtf16(text));
  ui::AXPlatformNodeWin* alert_node = binding_handler_->GetAlert();
  NotifyWinEventWrapper(alert_node, ax::mojom::Event::kAlert);
}

void FlutterWindowsView::NotifyWinEventWrapper(ui::AXPlatformNodeWin* node,
                                               ax::mojom::Event event) {
  if (node) {
    node->NotifyAccessibilityEvent(event);
  }
}

ui::AXFragmentRootDelegateWin* FlutterWindowsView::GetAxFragmentRootDelegate() {
  return accessibility_bridge_.get();
}

ui::AXPlatformNodeWin* FlutterWindowsView::AlertNode() const {
  return binding_handler_->GetAlert();
}

std::shared_ptr<AccessibilityBridgeWindows>
FlutterWindowsView::CreateAccessibilityBridge() {
  return std::make_shared<AccessibilityBridgeWindows>(this);
}

void FlutterWindowsView::UpdateSemanticsEnabled(bool enabled) {
  if (semantics_enabled_ != enabled) {
    semantics_enabled_ = enabled;

    if (!semantics_enabled_ && accessibility_bridge_) {
      accessibility_bridge_.reset();
    } else if (semantics_enabled_ && !accessibility_bridge_) {
      accessibility_bridge_ = CreateAccessibilityBridge();
    }
  }
}

void FlutterWindowsView::OnDwmCompositionChanged() {
  render_surface_manager_->UpdateVsync();
}

void FlutterWindowsView::OnWindowStateEvent(HWND hwnd, WindowStateEvent event) {
  engine_->OnWindowStateEvent(hwnd, event);
}

bool FlutterWindowsView::Focus() {
  return binding_handler_->Focus();
}

bool FlutterWindowsView::IsSizedToContent() const {
  return is_sized_to_content_;
}

void FlutterWindowsView::SetSizedToContent(bool sized_to_content) {
  is_sized_to_content_ = sized_to_content;
  engine_->SendWindowMetricsEvent(CreateWindowMetricsEvent());
}

BoxConstraints FlutterWindowsView::GetConstraints() const {
  if (!is_sized_to_content_) {
    PhysicalWindowBounds bounds = binding_handler_->GetPhysicalWindowBounds();
    return BoxConstraints(Size(bounds.width, bounds.height),
                          Size(bounds.width, bounds.height));
  }

  Size smallest = box_constraints_.smallest();
  Size biggest = box_constraints_.biggest();
  if (sizing_delegate_) {
    auto const work_area = sizing_delegate_->GetWorkArea();
    double const width = std::min(static_cast<double>(work_area.width),
                                  box_constraints_.biggest().width());
    double const height = std::min(static_cast<double>(work_area.height),
                                   box_constraints_.biggest().height());
    biggest = Size(width, height);
  }
  return BoxConstraints(smallest, biggest);
}

}  // namespace flutter
