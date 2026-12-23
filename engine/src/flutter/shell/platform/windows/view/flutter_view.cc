// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/flutter_view.h"

#include <algorithm>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/platform/dpi_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {
constexpr UINT kDefaultWheelScrollLines = 3;
}  // namespace

FlutterView::FlutterView(FlutterViewId view_id,
                         Engine* engine,
                         std::unique_ptr<Win32Window> window,
                         bool is_sized_to_content,
                         const flutter::BoxConstraints& box_constraints,
                         FlutterViewSizingDelegate* sizing_delegate,
                         std::shared_ptr<WindowsProcTable> windows_proc_table)
    : view_id_(view_id),
      engine_(engine),
      windows_proc_table_(std::move(windows_proc_table)),
      window_(std::move(window)),
      is_sized_to_content_(is_sized_to_content),
      box_constraints_(box_constraints),
      sizing_delegate_(sizing_delegate) {
  FML_DCHECK(engine_ != nullptr);
  FML_DCHECK(window_ != nullptr);

  if (!windows_proc_table_) {
    windows_proc_table_ = engine_->windows_proc_table();
  }

  render_surface_ = std::make_unique<RenderSurface>(engine_->egl_manager());
  resize_coordinator_ = std::make_unique<ResizeCoordinator>(
      windows_proc_table_,
      [runner = engine_->task_runner()](fml::closure task) {
        runner->PostTask(std::move(task));
      },
      [runner = engine_->task_runner()](std::chrono::milliseconds timeout) {
        runner->PollOnce(timeout);
      },
      [this](size_t width, size_t height) {
        return ResizeRenderSurface(width, height);
      });

  pointer_controller_ =
      std::make_unique<PointerInputController>(this, windows_proc_table_);
  direct_manipulation_ = std::make_unique<DirectManipulationController>(
      pointer_controller_.get(), windows_proc_table_);
  keyboard_controller_ = std::make_unique<KeyboardInputController>(this);
  ime_controller_ = std::make_unique<ImeController>(this, GetWindowHandle());
  accessibility_host_ = std::make_unique<AccessibilityHost>(this);

  RegisterMessageHandlers();

  if (HWND hwnd = GetWindowHandle()) {
    const PhysicalWindowBounds bounds = GetPhysicalWindowBounds();
    if (direct_manipulation_->Init(
            hwnd, static_cast<unsigned int>(bounds.width),
            static_cast<unsigned int>(bounds.height)) < 0) {
      direct_manipulation_->Destroy();
    }
    if ((bounds.width > 0 || bounds.height > 0) || ::IsWindowVisible(hwnd)) {
      engine_->OnWindowStateEvent(hwnd, WindowStateEvent::kShow);
    }
  }
}

FlutterView::~FlutterView() {
  if (engine_) {
    if (HWND hwnd = GetWindowHandle()) {
      engine_->OnWindowStateEvent(hwnd, WindowStateEvent::kHide);
    }
  }
  UnregisterMessageHandlers();
  if (direct_manipulation_) {
    direct_manipulation_->Destroy();
  }
  DestroyRenderSurface();
}

void FlutterView::RegisterMessageHandlers() {
  if (!window_) {
    return;
  }
  auto& router = window_->message_router();
  if (CursorHandler* cursor_handler = engine_->cursor_handler()) {
    cursor_handler->RegisterMessageHandlers(router);
  }
  direct_manipulation_->RegisterMessageHandlers(router);
  pointer_controller_->RegisterMessageHandlers(router);
  keyboard_controller_->RegisterMessageHandlers(router);
  ime_controller_->RegisterMessageHandlers(router);
  accessibility_host_->RegisterMessageHandlers(router);
  router.RegisterHandler(WM_SIZE, this);
  router.RegisterHandler(WM_SHOWWINDOW, this);
  router.RegisterHandler(WM_PAINT, this);
  router.RegisterHandler(WM_DPICHANGED, this);
  router.RegisterHandler(Win32Window::kWmDpiChangedBeforeParent, this);
  router.RegisterHandler(WM_SETFOCUS, this);
  router.RegisterHandler(WM_KILLFOCUS, this);
  router.RegisterHandler(WM_THEMECHANGED, this);
  router.RegisterHandler(WM_SETTINGCHANGE, this);
  router.RegisterHandler(WM_SYSCOLORCHANGE, this);
  router.RegisterHandler(WM_DWMCOMPOSITIONCHANGED, this);
}

void FlutterView::UnregisterMessageHandlers() {
  if (!window_) {
    return;
  }
  auto& router = window_->message_router();
  if (CursorHandler* cursor_handler = engine_->cursor_handler()) {
    cursor_handler->UnregisterMessageHandlers(router);
  }
  if (direct_manipulation_) {
    direct_manipulation_->UnregisterMessageHandlers(router);
  }
  if (pointer_controller_) {
    pointer_controller_->UnregisterMessageHandlers(router);
  }
  if (keyboard_controller_) {
    router.UnregisterHandler(keyboard_controller_.get());
  }
  if (ime_controller_) {
    router.UnregisterHandler(ime_controller_.get());
  }
  if (accessibility_host_) {
    router.UnregisterHandler(accessibility_host_.get());
  }
  router.UnregisterHandler(this);
}

bool FlutterView::IsImplicitView() const {
  return view_id_ == kImplicitViewId;
}

HWND FlutterView::GetWindowHandle() const {
  return window_ ? window_->GetWindowHandle() : nullptr;
}

bool FlutterView::CreateRenderSurface() {
  if (!engine_->egl_manager()) {
    return false;
  }
  PhysicalWindowBounds bounds = GetPhysicalWindowBounds();
  return render_surface_->Create(
      GetWindowHandle(), bounds.width, bounds.height, NeedsVsync(),
      engine_->running(), [engine = engine_](fml::closure task) {
        return engine->PostRasterThreadTask(std::move(task));
      });
}

void FlutterView::DestroyRenderSurface() {
  if (!render_surface_) {
    return;
  }
  render_surface_->Destroy(
      engine_->running(), [engine = engine_](fml::closure task) {
        return engine->PostRasterThreadTask(std::move(task));
      });
}

void FlutterView::StopDirectManipulation() {
  if (direct_manipulation_) {
    direct_manipulation_->Destroy();
  }
}

bool FlutterView::ResizeRenderSurface(size_t width, size_t height) {
  return render_surface_->Resize(GetWindowHandle(), width, height);
}

void FlutterView::SendInitialBounds() {
  if (!IsImplicitView()) {
    return;
  }
  engine_->SendWindowMetricsEvent(CreateWindowMetricsEvent());
}

void FlutterView::ForceRedraw() {
  if (!resize_coordinator_->IsResizePending()) {
    engine_->ScheduleFrame();
  }
}

bool FlutterView::OnWindowSizeChanged(size_t width, size_t height) {
  if (IsSizedToContent() || !engine_->egl_manager() ||
      !render_surface_->HasValidSurface() || !engine_->running()) {
    SendWindowMetrics(width, height, window_->GetDpiScale());
    return true;
  }

  egl::WindowSurface* surface = render_surface_->surface();
  if (!ResizeCoordinator::ShouldSyncResize(false, true, surface->width(),
                                           surface->height(), width, height)) {
    SendWindowMetrics(width, height, window_->GetDpiScale());
    return true;
  }

  return resize_coordinator_->BeginResizeAndWait(
      width, height, [this, width, height]() {
        SendWindowMetrics(width, height, window_->GetDpiScale());
      });
}

void FlutterView::OnWindowDpiChanged(UINT dpi) {
  PhysicalWindowBounds bounds = GetPhysicalWindowBounds();
  const double pixel_ratio =
      static_cast<double>(dpi) / static_cast<double>(kDefaultDpi);
  SendWindowMetrics(bounds.width, bounds.height, pixel_ratio);
}

void FlutterView::OnDwmCompositionChanged() {
  render_surface_->UpdateVsync(
      NeedsVsync(), engine_->running(), [engine = engine_](fml::closure task) {
        return engine->PostRasterThreadTask(std::move(task));
      });
}

void FlutterView::OnCursorRectUpdated(const Rect& rect) {
  if (ime_controller_) {
    ime_controller_->OnCursorRectUpdated(rect, window_->GetDpiScale());
  }
}

void FlutterView::OnResetImeComposing() {
  if (ime_controller_) {
    ime_controller_->ResetComposing();
  }
}

void FlutterView::UpdateSemanticsEnabled(bool enabled) {
  if (semantics_enabled_ != enabled) {
    semantics_enabled_ = enabled;

    if (!semantics_enabled_) {
      accessibility_bridge_.reset();
      if (accessibility_host_) {
        accessibility_host_->ResetAxFragmentRoot();
      }
    } else if (!accessibility_bridge_) {
      if (accessibility_host_) {
        accessibility_host_->ResetAxFragmentRoot();
      }
      accessibility_bridge_ = CreateAccessibilityBridge();
    }
  }
}

void FlutterView::OnSemanticsUpdate(const FlutterSemanticsUpdate2* update) {
  std::shared_ptr<AccessibilityBridgeWindows> bridge = accessibility_bridge_;
  if (!bridge || !update) {
    return;
  }

  for (size_t i = 0; i < update->node_count; ++i) {
    const FlutterSemanticsNode2* node = update->nodes[i];
    bridge->AddFlutterSemanticsNodeUpdate(*node);
  }

  for (size_t i = 0; i < update->custom_action_count; ++i) {
    const FlutterSemanticsCustomAction2* action = update->custom_actions[i];
    bridge->AddFlutterSemanticsCustomActionUpdate(*action);
  }

  bridge->CommitUpdates();
}

void FlutterView::AnnounceAlert(const std::wstring& text) {
  if (!accessibility_host_) {
    return;
  }
  if (HWND hwnd = GetWindowHandle()) {
    accessibility_host_->CreateAxFragmentRoot(hwnd);
  }
  accessibility_host_->AnnounceAlert(text);
}

std::shared_ptr<AccessibilityBridgeWindows>
FlutterView::CreateAccessibilityBridge() {
  return std::make_shared<AccessibilityBridgeWindows>(this);
}

void FlutterView::OnUpdateSemanticsEnabled(bool enabled) {
  engine_->UpdateSemanticsEnabled(enabled);
}

ui::AXFragmentRootDelegateWin* FlutterView::GetAxFragmentRootDelegate() {
  return accessibility_bridge_.get();
}

gfx::NativeViewAccessible FlutterView::GetNativeViewAccessible() {
  if (!accessibility_bridge_) {
    return nullptr;
  }
  return accessibility_bridge_->GetChildOfAXFragmentRoot();
}

bool FlutterView::IsIAccessibleExEnabled() const {
  return engine_->iaccessibleex_enabled();
}

void FlutterView::DispatchSemanticsAction(AccessibilityNodeId target,
                                          FlutterSemanticsAction action,
                                          fml::MallocMapping data) {
  engine_->DispatchSemanticsAction(view_id_, target, action, std::move(data));
}

bool FlutterView::NeedsVsync() const {
  return !windows_proc_table_->DwmIsCompositionEnabled();
}

void FlutterView::SetSizedToContent(bool sized_to_content) {
  is_sized_to_content_ = sized_to_content;
  engine_->SendWindowMetricsEvent(CreateWindowMetricsEvent());
}

flutter::BoxConstraints FlutterView::GetConstraints() const {
  if (!is_sized_to_content_) {
    PhysicalWindowBounds bounds = GetPhysicalWindowBounds();
    return flutter::BoxConstraints(
        flutter::Size(static_cast<double>(bounds.width),
                      static_cast<double>(bounds.height)),
        flutter::Size(static_cast<double>(bounds.width),
                      static_cast<double>(bounds.height)));
  }

  flutter::Size smallest = box_constraints_.smallest();
  flutter::Size biggest = box_constraints_.biggest();
  if (sizing_delegate_) {
    const PhysicalWindowBounds work_area = sizing_delegate_->GetWorkArea();
    const double width = std::min(static_cast<double>(work_area.width),
                                  box_constraints_.biggest().width());
    const double height = std::min(static_cast<double>(work_area.height),
                                   box_constraints_.biggest().height());
    biggest = flutter::Size(width, height);
  }
  return flutter::BoxConstraints(smallest, biggest);
}

FlutterWindowMetricsEvent FlutterView::CreateWindowMetricsEvent() const {
  const PhysicalWindowBounds bounds = GetPhysicalWindowBounds();
  const double pixel_ratio = window_->GetDpiScale();
  const FlutterEngineDisplayId display_id = GetDisplayId();
  const flutter::BoxConstraints constraints = GetConstraints();

  FlutterWindowMetricsEvent event = {};
  event.struct_size = sizeof(event);
  event.width = bounds.width;
  event.height = bounds.height;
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

void FlutterView::SetFirstFrameCallback(fml::closure callback) {
  std::lock_guard<std::mutex> lock(first_frame_callback_mutex_);
  first_frame_callback_ = std::move(callback);
}

void FlutterView::FireFirstFrameCallbackIfSet() {
  fml::closure callback;
  {
    std::lock_guard<std::mutex> lock(first_frame_callback_mutex_);
    if (first_frame_callback_) {
      callback = std::move(first_frame_callback_);
      first_frame_callback_ = nullptr;
    }
  }
  if (callback) {
    engine_->task_runner()->PostTask(std::move(callback));
  }
}

bool FlutterView::Focus() {
  return window_ ? window_->Focus() : false;
}

IDXGIAdapter* FlutterView::GetGraphicsAdapter() {
  IDXGIAdapter* adapter = nullptr;
  if (!engine_->GetGraphicsAdapter(&adapter)) {
    return nullptr;
  }
  return adapter;
}

egl::WindowSurface* FlutterView::surface() const {
  return render_surface_ ? render_surface_->surface() : nullptr;
}

bool FlutterView::OnEmptyFrameGenerated() {
  if (!render_surface_->HasValidSurface()) {
    return false;
  }
  return resize_coordinator_->OnEmptyFrameGenerated();
}

bool FlutterView::OnFrameGenerated(size_t width, size_t height) {
  if (IsSizedToContent()) {
    if (!render_surface_->Resize(GetWindowHandle(), width, height)) {
      return false;
    }
    if (sizing_delegate_) {
      sizing_delegate_->DidUpdateViewSize(width, height);
    }
    return true;
  }

  if (!render_surface_->HasValidSurface()) {
    return false;
  }
  return resize_coordinator_->OnFrameGenerated(width, height);
}

void FlutterView::OnFramePresented() {
  FireFirstFrameCallbackIfSet();
  resize_coordinator_->OnFramePresented();
}

bool FlutterView::ClearSurface() {
  return window_ ? window_->ClearSoftwareBitmap() : false;
}

bool FlutterView::PresentSoftwareBitmap(const void* allocation,
                                        size_t row_bytes,
                                        size_t height) {
  const bool result =
      window_ ? window_->PresentSoftwareBitmap(allocation, row_bytes, height)
              : false;
  if (result) {
    FireFirstFrameCallbackIfSet();
  }
  return result;
}

std::optional<LRESULT> FlutterView::HandleWindowMessage(HWND hwnd,
                                                        UINT message,
                                                        WPARAM wparam,
                                                        LPARAM lparam) {
  switch (message) {
    case WM_SIZE: {
      const size_t width = LOWORD(lparam);
      const size_t height = HIWORD(lparam);
      OnWindowSizeChanged(width, height);
      if (hwnd != nullptr) {
        engine_->OnWindowStateEvent(hwnd, (width == 0 && height == 0)
                                              ? WindowStateEvent::kHide
                                              : WindowStateEvent::kShow);
      }
      return 0;
    }
    case WM_SHOWWINDOW:
      if (hwnd != nullptr) {
        engine_->OnWindowStateEvent(
            hwnd, wparam ? WindowStateEvent::kShow : WindowStateEvent::kHide);
      }
      return std::nullopt;
    case WM_PAINT:
      ForceRedraw();
      return std::nullopt;
    case WM_DPICHANGED:
    case Win32Window::kWmDpiChangedBeforeParent:
      OnWindowDpiChanged(window_->GetDpi());
      return std::nullopt;
    case WM_SETFOCUS:
      if (hwnd != nullptr) {
        engine_->OnWindowStateEvent(hwnd, WindowStateEvent::kFocus);
      }
      engine_->SendViewFocusEvent(view_id_, FlutterViewFocusState::kFocused,
                                  FlutterViewFocusDirection::kUndefined);
      return std::nullopt;
    case WM_KILLFOCUS:
      if (hwnd != nullptr) {
        engine_->OnWindowStateEvent(hwnd, WindowStateEvent::kUnfocus);
      }
      engine_->SendViewFocusEvent(view_id_, FlutterViewFocusState::kUnfocused,
                                  FlutterViewFocusDirection::kUndefined);
      return std::nullopt;
    case WM_THEMECHANGED:
      engine_->UpdateHighContrastMode();
      return std::nullopt;
    case WM_SETTINGCHANGE:
      engine_->UpdateHighContrastMode();
      if (SettingsPlugin* settings = engine_->settings_plugin()) {
        settings->SendSettings();
      }
      return std::nullopt;
    case WM_SYSCOLORCHANGE:
      engine_->UpdateHighContrastMode();
      return std::nullopt;
    case WM_DWMCOMPOSITIONCHANGED:
      engine_->OnDwmCompositionChanged();
      return std::nullopt;
    default:
      return std::nullopt;
  }
}

FlutterViewId FlutterView::GetViewId() const {
  return view_id_;
}

void FlutterView::SendPointerEvent(const FlutterPointerEvent& event) {
  engine_->SendPointerEvent(event);
}

void FlutterView::SyncModifiersIfNeeded(int modifiers_state) {
  if (KeyboardKeyHandler* handler = engine_->keyboard_key_handler()) {
    handler->SyncModifiersIfNeeded(modifiers_state);
  }
}

LPARAM FlutterView::GetMessageExtraInfo() const {
  return ::GetMessageExtraInfo();
}

HWND FlutterView::GetCapture() const {
  return ::GetCapture();
}

HWND FlutterView::SetCapture(HWND hwnd) {
  return ::SetCapture(hwnd);
}

BOOL FlutterView::ReleaseCapture() {
  return ::ReleaseCapture();
}

BOOL FlutterView::TrackMouseEvent(LPTRACKMOUSEEVENT tme) {
  return ::TrackMouseEvent(tme);
}

BOOL FlutterView::GetCursorPos(LPPOINT point) const {
  return ::GetCursorPos(point);
}

BOOL FlutterView::ScreenToClient(HWND hwnd, LPPOINT point) const {
  return ::ScreenToClient(hwnd, point);
}

UINT FlutterView::GetWheelScrollLines() const {
  UINT lines_per_scroll = kDefaultWheelScrollLines;
  ::SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &lines_per_scroll, 0);
  return lines_per_scroll;
}

void FlutterView::OnText(const std::u16string& text) {
  if (TextInputPlugin* text_input = engine_->text_input_plugin()) {
    text_input->TextHook(text);
  }
}

void FlutterView::OnKey(int key,
                        int scancode,
                        int action,
                        char32_t character,
                        bool extended,
                        bool was_down,
                        KeyEventCallback callback) {
  KeyboardKeyHandler* key_handler = engine_->keyboard_key_handler();
  if (!key_handler) {
    callback(false);
    return;
  }
  key_handler->KeyboardHook(
      key, scancode, action, character, extended, was_down,
      [engine_id = reinterpret_cast<int64_t>(engine_), view_id = view_id_, key,
       scancode, action, character, extended, was_down,
       callback = std::move(callback)](bool handled) {
        Engine* live_engine = Engine::FromId(engine_id);
        if (!live_engine) {
          return;
        }
        if (!handled && live_engine->text_input_plugin()) {
          live_engine->text_input_plugin()->KeyboardHook(
              key, scancode, action, character, extended, was_down);
        }
        if (live_engine->view(view_id)) {
          callback(handled);
        }
      });
}

void FlutterView::OnComposeBegin() {
  if (TextInputPlugin* text_input = engine_->text_input_plugin()) {
    text_input->ComposeBeginHook();
  }
}

void FlutterView::OnComposeCommit() {
  if (TextInputPlugin* text_input = engine_->text_input_plugin()) {
    text_input->ComposeCommitHook();
  }
}

void FlutterView::OnComposeEnd() {
  if (TextInputPlugin* text_input = engine_->text_input_plugin()) {
    text_input->ComposeEndHook();
  }
}

void FlutterView::OnComposeChange(const std::u16string& text, int cursor_pos) {
  if (TextInputPlugin* text_input = engine_->text_input_plugin()) {
    text_input->ComposeChangeHook(text, cursor_pos);
  }
}

BOOL FlutterView::Win32PeekMessage(LPMSG lp_msg,
                                   UINT w_msg_filter_min,
                                   UINT w_msg_filter_max,
                                   UINT w_remove_msg) {
  return window_->Win32PeekMessage(lp_msg, w_msg_filter_min, w_msg_filter_max,
                                   w_remove_msg);
}

uint32_t FlutterView::Win32MapVkToChar(uint32_t virtual_key) {
  return window_->Win32MapVkToChar(virtual_key);
}

UINT FlutterView::Win32DispatchMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
  return window_->Win32DispatchMessage(msg, wparam, lparam);
}

LRESULT FlutterView::Win32DefWindowProc(HWND hwnd,
                                        UINT msg,
                                        WPARAM wparam,
                                        LPARAM lparam) {
  return window_->Win32DefWindowProc(hwnd, msg, wparam, lparam);
}

PhysicalWindowBounds FlutterView::GetPhysicalWindowBounds() const {
  if (!window_) {
    return {0, 0};
  }
  if (window_->GetWindowHandle() != nullptr) {
    RECT rect = window_->GetClientArea();
    return {static_cast<size_t>(std::max<LONG>(0, rect.right - rect.left)),
            static_cast<size_t>(std::max<LONG>(0, rect.bottom - rect.top))};
  }
  return {window_->width(), window_->height()};
}

FlutterEngineDisplayId FlutterView::GetDisplayId() const {
  HWND hwnd = GetWindowHandle();
  if (!hwnd) {
    return 0;
  }
  HMONITOR monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  return reinterpret_cast<FlutterEngineDisplayId>(monitor);
}

void FlutterView::SendWindowMetrics(size_t width,
                                    size_t height,
                                    double pixel_ratio) const {
  const flutter::BoxConstraints constraints = GetConstraints();
  FlutterWindowMetricsEvent event = {};
  event.struct_size = sizeof(event);
  event.width = width;
  event.height = height;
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
  event.display_id = GetDisplayId();
  event.view_id = view_id_;
  engine_->SendWindowMetricsEvent(event);
}

}  // namespace windows_embedder
}  // namespace flutter
