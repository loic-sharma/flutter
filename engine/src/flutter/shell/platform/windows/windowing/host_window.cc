// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/host_window.h"

#include <cmath>
#include <cwchar>
#include <iterator>
#include <mutex>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/platform/rect_helper.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr wchar_t kHostWindowClassName[] = L"FLUTTER_HOST_WINDOW";

std::mutex& HostWindowClassMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

size_t& HostWindowClassRefCount() {
  static size_t ref_count = 0;
  return ref_count;
}

std::atomic<uint64_t>& NextCreationSequence() {
  static std::atomic<uint64_t> sequence{1};
  return sequence;
}

DWORD GetWindowStyleForRegular(bool resizable) {
  DWORD style = WS_OVERLAPPEDWINDOW;
  if (!resizable) {
    style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
  }
  return style;
}

DWORD GetWindowStyleForDialog(std::optional<HWND> const& owner_window,
                              bool resizable) {
  DWORD style = WS_OVERLAPPED | WS_CAPTION;
  if (resizable) {
    style |= WS_THICKFRAME;
  }
  if (!owner_window) {
    style |= WS_MINIMIZEBOX | WS_SYSMENU;
  }
  return style;
}

DWORD GetExtendedWindowStyleForDialog(std::optional<HWND> const& owner_window) {
  DWORD ex_style = WS_EX_DLGMODALFRAME;
  if (owner_window &&
      (::GetWindowLongPtrW(*owner_window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) {
    ex_style |= WS_EX_TOOLWINDOW;
  }
  return ex_style;
}

DWORD GetWindowStyleForSatellite(bool resizable) {
  DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
  if (resizable) {
    style |= WS_THICKFRAME | WS_MAXIMIZEBOX;
  }
  return style;
}

std::shared_ptr<WindowsProcTable> ResolveProcTable(Engine* engine) {
  if (engine && engine->windows_proc_table()) {
    return engine->windows_proc_table();
  }
  return std::make_shared<WindowsProcTable>();
}

}  // namespace

// static
std::unique_ptr<HostWindow> HostWindow::CreateRegularWindow(
    HostWindowDelegate* delegate,
    Engine* engine,
    const flutter::WindowSizeRequest& preferred_size,
    const flutter::BoxConstraints& constraints,
    LPCWSTR title,
    bool sized_to_content,
    bool resizable) {
  FML_CHECK(sized_to_content || preferred_size.has_preferred_view_size);

  auto win32 = ResolveProcTable(engine);
  DWORD const style = GetWindowStyleForRegular(resizable);
  std::optional<flutter::Size> const initial_size =
      SizingPolicy::GetInitialWindowSize(*win32, preferred_size, constraints,
                                         style, /*extended_window_style=*/0,
                                         /*owner_hwnd=*/std::nullopt,
                                         sized_to_content);

  HostWindowCreationConfig config;
  config.archetype = WindowArchetype::kRegular;
  config.delegate = delegate;
  config.engine = engine;
  config.task_runner = engine ? engine->task_runner() : nullptr;
  config.display_manager = engine ? engine->display_manager() : nullptr;
  config.windows_proc_table = std::move(win32);
  config.window_style = style;
  config.extended_window_style = 0;
  config.title = title ? title : L"";
  config.box_constraints = constraints;
  config.initial_window_rect = flutter::Rect(
      flutter::Point(CW_USEDEFAULT, CW_USEDEFAULT),
      initial_size.value_or(flutter::Size(CW_USEDEFAULT, CW_USEDEFAULT)));
  config.cmd_show = SW_SHOWNORMAL;
  config.sized_to_content = sized_to_content;
  config.resizable = resizable;
  return Create(config);
}

// static
std::unique_ptr<HostWindow> HostWindow::CreateDialogWindow(
    HostWindowDelegate* delegate,
    Engine* engine,
    const flutter::WindowSizeRequest& preferred_size,
    const flutter::BoxConstraints& constraints,
    LPCWSTR title,
    std::optional<HWND> const& owner_window,
    bool sized_to_content,
    bool resizable) {
  FML_CHECK(sized_to_content || preferred_size.has_preferred_view_size);

  auto win32 = ResolveProcTable(engine);
  DWORD const style = GetWindowStyleForDialog(owner_window, resizable);
  DWORD const ex_style = GetExtendedWindowStyleForDialog(owner_window);
  std::optional<flutter::Size> const initial_size =
      SizingPolicy::GetInitialWindowSize(*win32, preferred_size, constraints,
                                         style, ex_style, owner_window,
                                         sized_to_content);

  flutter::Point origin(CW_USEDEFAULT, CW_USEDEFAULT);
  if (!sized_to_content && owner_window && initial_size.has_value()) {
    RECT frame = {};
    if (SUCCEEDED(::DwmGetWindowAttribute(*owner_window,
                                          DWMWA_EXTENDED_FRAME_BOUNDS, &frame,
                                          sizeof(frame)))) {
      origin = flutter::Point(static_cast<double>(frame.left + frame.right -
                                                  initial_size->width()) *
                                  0.5,
                              static_cast<double>(frame.top + frame.bottom -
                                                  initial_size->height()) *
                                  0.5);
    }
  }

  HostWindowCreationConfig config;
  config.archetype = WindowArchetype::kDialog;
  config.delegate = delegate;
  config.engine = engine;
  config.task_runner = engine ? engine->task_runner() : nullptr;
  config.display_manager = engine ? engine->display_manager() : nullptr;
  config.windows_proc_table = std::move(win32);
  config.window_style = style;
  config.extended_window_style = ex_style;
  config.title = title ? title : L"";
  config.box_constraints = constraints;
  config.initial_window_rect = flutter::Rect(
      origin,
      initial_size.value_or(flutter::Size(CW_USEDEFAULT, CW_USEDEFAULT)));
  config.owner_window = owner_window;
  config.cmd_show = SW_SHOWNORMAL;
  config.sized_to_content = sized_to_content;
  config.resizable = resizable;
  return Create(config);
}

// static
std::unique_ptr<HostWindow> HostWindow::CreateTooltipWindow(
    HostWindowDelegate* delegate,
    Engine* engine,
    const flutter::BoxConstraints& constraints,
    flutter::GetWindowPositionCallback get_position_callback,
    HWND parent) {
  auto win32 = ResolveProcTable(engine);
  double const initial_width =
      static_cast<double>(constraints.smallest().width());
  double const initial_height =
      static_cast<double>(constraints.smallest().height());

  HostWindowCreationConfig config;
  config.archetype = WindowArchetype::kTooltip;
  config.delegate = delegate;
  config.engine = engine;
  config.task_runner = engine ? engine->task_runner() : nullptr;
  config.display_manager = engine ? engine->display_manager() : nullptr;
  config.windows_proc_table = std::move(win32);
  config.window_style = WS_POPUP;
  config.extended_window_style = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
  config.title = L"";
  config.box_constraints = constraints;
  config.initial_window_rect = flutter::Rect(
      flutter::Point(0, 0), flutter::Size(initial_width, initial_height));
  config.owner_window = parent;
  config.cmd_show = SW_SHOWNOACTIVATE;
  config.sized_to_content = true;
  config.resizable = false;
  config.get_position_callback = get_position_callback;
  return Create(config);
}

// static
std::unique_ptr<HostWindow> HostWindow::CreatePopupWindow(
    HostWindowDelegate* delegate,
    Engine* engine,
    const flutter::BoxConstraints& constraints,
    flutter::GetWindowPositionCallback get_position_callback,
    HWND parent) {
  auto win32 = ResolveProcTable(engine);
  double const initial_width =
      static_cast<double>(constraints.smallest().width());
  double const initial_height =
      static_cast<double>(constraints.smallest().height());

  HostWindowCreationConfig config;
  config.archetype = WindowArchetype::kPopup;
  config.delegate = delegate;
  config.engine = engine;
  config.task_runner = engine ? engine->task_runner() : nullptr;
  config.display_manager = engine ? engine->display_manager() : nullptr;
  config.windows_proc_table = std::move(win32);
  config.window_style = WS_POPUP;
  config.extended_window_style = WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
  config.title = L"";
  config.box_constraints = constraints;
  config.initial_window_rect = flutter::Rect(
      flutter::Point(0, 0), flutter::Size(initial_width, initial_height));
  config.owner_window = parent;
  config.cmd_show = SW_SHOWNOACTIVATE;
  config.sized_to_content = true;
  config.resizable = false;
  config.get_position_callback = get_position_callback;
  return Create(config);
}

// static
std::unique_ptr<HostWindow> HostWindow::CreateSatelliteWindow(
    HostWindowDelegate* delegate,
    Engine* engine,
    const flutter::WindowSizeRequest& preferred_size,
    const flutter::BoxConstraints& constraints,
    flutter::GetWindowPositionCallback get_position_callback,
    HWND parent,
    LPCWSTR title,
    bool sized_to_content,
    bool resizable) {
  FML_CHECK(sized_to_content || preferred_size.has_preferred_view_size);

  auto win32 = ResolveProcTable(engine);
  DWORD const style = GetWindowStyleForSatellite(resizable);
  std::optional<flutter::Size> const initial_size =
      SizingPolicy::GetInitialWindowSize(*win32, preferred_size, constraints,
                                         style, /*extended_window_style=*/0,
                                         parent, sized_to_content);

  HostWindowCreationConfig config;
  config.archetype = WindowArchetype::kSatellite;
  config.delegate = delegate;
  config.engine = engine;
  config.task_runner = engine ? engine->task_runner() : nullptr;
  config.display_manager = engine ? engine->display_manager() : nullptr;
  config.windows_proc_table = std::move(win32);
  config.window_style = style;
  config.extended_window_style = 0;
  config.title = title ? title : L"";
  config.box_constraints = constraints;
  config.initial_window_rect = flutter::Rect(
      flutter::Point(CW_USEDEFAULT, CW_USEDEFAULT),
      initial_size.value_or(flutter::Size(CW_USEDEFAULT, CW_USEDEFAULT)));
  config.owner_window = parent;
  config.cmd_show = SW_SHOWNORMAL;
  config.sized_to_content = sized_to_content;
  config.resizable = resizable;
  config.get_position_callback = get_position_callback;
  return Create(config);
}

// static
std::unique_ptr<HostWindow> HostWindow::Create(
    const HostWindowCreationConfig& config) {
  auto host_window = std::unique_ptr<HostWindow>(new HostWindow(config));
  if (!host_window->Initialize(config)) {
    return nullptr;
  }
  return host_window;
}

HostWindow::HostWindow(const HostWindowCreationConfig& config)
    : archetype_(config.archetype),
      delegate_(config.delegate),
      display_manager_(config.display_manager),
      windows_proc_table_(config.windows_proc_table),
      cmd_show_(config.cmd_show),
      creation_sequence_(NextCreationSequence().fetch_add(1)),
      alive_token_(std::make_shared<std::atomic<bool>>(true)) {
  if (!windows_proc_table_) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }

  chrome_policy_ = std::make_unique<WindowChromePolicy>(windows_proc_table_);

  bool const deferred_positioned_sizing =
      (archetype_ == WindowArchetype::kPopup ||
       archetype_ == WindowArchetype::kTooltip);
  PlatformTaskRunner* task_runner =
      config.task_runner
          ? config.task_runner
          : (config.engine ? config.engine->task_runner() : nullptr);
  sizing_policy_ = std::make_unique<SizingPolicy>(
      windows_proc_table_, task_runner, config.box_constraints,
      config.sized_to_content, config.resizable, deferred_positioned_sizing);

  if (archetype_ == WindowArchetype::kTooltip) {
    positioning_policy_ = std::make_unique<PositioningPolicy>(
        PositioningPolicy::Mode::kTooltip, windows_proc_table_,
        config.get_position_callback, config.owner_window.value_or(nullptr));
  } else if (archetype_ == WindowArchetype::kPopup) {
    positioning_policy_ = std::make_unique<PositioningPolicy>(
        PositioningPolicy::Mode::kPopup, windows_proc_table_,
        config.get_position_callback, config.owner_window.value_or(nullptr));
  } else if (archetype_ == WindowArchetype::kSatellite) {
    positioning_policy_ = std::make_unique<PositioningPolicy>(
        PositioningPolicy::Mode::kSatellite, windows_proc_table_,
        config.get_position_callback, config.owner_window.value_or(nullptr));
  }

  if (archetype_ == WindowArchetype::kDialog) {
    modal_policy_ = std::make_unique<ModalPolicy>();
  }

  if (archetype_ == WindowArchetype::kRegular) {
    fullscreen_policy_ = std::make_unique<FullscreenPolicy>(
        windows_proc_table_, config.taskbar_hook);
  }

  sizing_policy_->SetCallbacks(
      [this]() {
        if (view_controller_ && view_controller_->view()) {
          view_controller_->view()->SetSizedToContent(false);
        }
      },
      [this]() { SendCurrentWindowMetrics(); },
      [this](int32_t phys_w, int32_t phys_h) {
        if (positioning_policy_ && window_handle_) {
          positioning_policy_->OnContentSized(
              window_handle_, phys_w, phys_h,
              [this]() { SendCurrentWindowMetrics(); });
        }
      });
}

HostWindow::~HostWindow() {
  // Invalidate callbacks before tearing down view_controller_ or policies.
  if (alive_token_) {
    alive_token_->store(false);
  }
  if (sizing_policy_) {
    sizing_policy_->Invalidate();
  }

  // Destroy view_controller_ FIRST so the FlutterView and any raster-thread
  // sizing delegate calls finish while all HostWindow policies are still alive.
  view_controller_.reset();

  if (window_handle_ != nullptr) {
    delegate_ = nullptr;
    HWND const hwnd = window_handle_;
    ::DestroyWindow(hwnd);
  }

  sizing_policy_.reset();
  positioning_policy_.reset();
  modal_policy_.reset();
  fullscreen_policy_.reset();
  chrome_policy_.reset();

  if (class_registered_) {
    UnregisterWindowClass();
    class_registered_ = false;
  }
}

bool HostWindow::Initialize(const HostWindowCreationConfig& config) {
  if (!RegisterWindowClass()) {
    return false;
  }
  class_registered_ = true;

  HINSTANCE const instance = ::GetModuleHandleW(nullptr);
  int const x = static_cast<int>(config.initial_window_rect.left());
  int const y = static_cast<int>(config.initial_window_rect.top());
  int const width = static_cast<int>(config.initial_window_rect.width());
  int const height = static_cast<int>(config.initial_window_rect.height());

  HWND const created = ::CreateWindowExW(
      config.extended_window_style, kHostWindowClassName, config.title.c_str(),
      config.window_style, x, y, width, height,
      config.owner_window.value_or(nullptr), nullptr, instance, this);
  if (!created) {
    FML_LOG(ERROR) << "Failed to create host window, error="
                   << ::GetLastError();
    return false;
  }

  if (chrome_policy_) {
    chrome_policy_->UpdateTheme(window_handle_);
    chrome_policy_->AlignOriginWithFrame(window_handle_);
  }

  if (positioning_policy_) {
    positioning_policy_->OnWindowCreated(window_handle_);
  }

  if (modal_policy_) {
    modal_policy_->OnWindowCreated(window_handle_,
                                   config.owner_window.has_value());
  }

  if (config.engine != nullptr) {
    if (!InitializeFlutterView(config.engine, config)) {
      return false;
    }
  }

  return true;
}

bool HostWindow::InitializeFlutterView(Engine* engine,
                                       const HostWindowCreationConfig& config) {
  RECT client_rect = {};
  ::GetClientRect(window_handle_, &client_rect);
  unsigned int const width =
      static_cast<unsigned int>(std::max<LONG>(1, RectWidth(client_rect)));
  unsigned int const height =
      static_cast<unsigned int>(std::max<LONG>(1, RectHeight(client_rect)));

  auto child_window = std::make_unique<Win32Window>(windows_proc_table_);
  if (!child_window->InitializeChild("FLUTTERVIEW", width, height)) {
    return false;
  }

  std::unique_ptr<FlutterView> view = engine->CreateView(
      std::move(child_window), config.sized_to_content, config.box_constraints,
      /*allow_implicit_view=*/false,
      config.sized_to_content ? static_cast<FlutterViewSizingDelegate*>(this)
                              : nullptr);
  if (!view) {
    return false;
  }

  view_controller_ =
      std::make_unique<FlutterViewController>(nullptr, std::move(view));

  engine->UpdateAccessibilityFeatures();

  HWND const child_hwnd = GetFlutterViewWindowHandle();
  if (child_hwnd) {
    ::SetParent(child_hwnd, window_handle_);
    ::MoveWindow(child_hwnd, 0, 0, RectWidth(client_rect),
                 RectHeight(client_rect), TRUE);
  }

  // Defer showing the host window until the first Flutter frame renders.
  std::weak_ptr<std::atomic<bool>> weak_alive = alive_token_;
  view_controller_->view()->SetFirstFrameCallback([this, weak_alive]() {
    auto alive = weak_alive.lock();
    if (!alive || !alive->load() || !window_handle_ ||
        !::IsWindow(window_handle_)) {
      return;
    }
    OnFirstFrame();
    ::ShowWindow(window_handle_, cmd_show_);
    if (delegate_) {
      delegate_->OnShow(this, window_handle_);
    }
  });

  return true;
}

// static
bool HostWindow::RegisterWindowClass() {
  std::lock_guard<std::mutex> lock(HostWindowClassMutex());
  size_t& ref_count = HostWindowClassRefCount();
  if (ref_count == 0) {
    HINSTANCE const instance = ::GetModuleHandleW(nullptr);
    HICON icon = ::LoadIconW(instance, MAKEINTRESOURCEW(101));
    if (!icon) {
      icon = ::LoadIconW(nullptr, IDI_APPLICATION);
    }

    WNDCLASSEXW window_class = {};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = HostWindow::WndProc;
    window_class.hInstance = instance;
    window_class.hIcon = icon;
    window_class.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = kHostWindowClassName;
    if (!::RegisterClassExW(&window_class) &&
        ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return false;
    }
  }
  ++ref_count;
  return true;
}

// static
void HostWindow::UnregisterWindowClass() {
  std::lock_guard<std::mutex> lock(HostWindowClassMutex());
  size_t& ref_count = HostWindowClassRefCount();
  if (ref_count == 0) {
    return;
  }
  --ref_count;
  if (ref_count == 0) {
    ::UnregisterClassW(kHostWindowClassName, ::GetModuleHandleW(nullptr));
  }
}

// static
HostWindow* HostWindow::GetThisFromHandle(HWND hwnd) {
  if (!hwnd || !::IsWindow(hwnd)) {
    return nullptr;
  }
  wchar_t class_name[256] = {};
  int const len = ::GetClassNameW(hwnd, class_name,
                                  static_cast<int>(std::size(class_name)));
  if (len <= 0 || std::wcscmp(class_name, kHostWindowClassName) != 0) {
    return nullptr;
  }
  return reinterpret_cast<HostWindow*>(
      ::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

// static
std::vector<HostWindow*> HostWindow::GetOwnedWindows(HWND owner_hwnd) {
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
          HostWindow* const window = GetThisFromHandle(hwnd);
          if (window && !window->is_being_destroyed()) {
            enum_data->owned_windows->push_back(window);
          }
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&data));

  return owned_windows;
}

// static
flutter::ActualWindowSize HostWindow::GetWindowContentSize(HWND hwnd) {
  return SizingPolicy::GetWindowContentSize(hwnd);
}

// static
LRESULT CALLBACK HostWindow::WndProc(HWND hwnd,
                                     UINT message,
                                     WPARAM wparam,
                                     LPARAM lparam) {
  if (message == WM_NCCREATE) {
    auto* const cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
    auto* const window =
        cs ? reinterpret_cast<HostWindow*>(cs->lpCreateParams) : nullptr;
    if (window) {
      ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(window));
      window->window_handle_ = hwnd;
      if (window->windows_proc_table_) {
        window->windows_proc_table_->EnableNonClientDpiScaling(hwnd);
      }
    }
    return ::DefWindowProcW(hwnd, message, wparam, lparam);
  }

  HostWindow* const window = GetThisFromHandle(hwnd);
  if (!window) {
    return ::DefWindowProcW(hwnd, message, wparam, lparam);
  }

  return window->HandleMessage(hwnd, message, wparam, lparam);
}

LRESULT HostWindow::HandleMessage(HWND hwnd,
                                  UINT message,
                                  WPARAM wparam,
                                  LPARAM lparam) {
  if (message == WM_DESTROY) {
    is_being_destroyed_ = true;

    // Hide and unparent the child FlutterView HWND BEFORE Win32 transitively
    // destroys child HWNDs so the raster thread can finish RemoveView cleanly.
    if (HWND const child_hwnd = GetFlutterViewWindowHandle()) {
      ::ShowWindow(child_hwnd, SW_HIDE);
      ::SetParent(child_hwnd, nullptr);
    }

    if (modal_policy_) {
      if (HostWindow* const owner = GetOwnerWindow()) {
        ModalPolicy::UpdateModalState(owner->GetWindowHandle());
        owner->FocusRootView();
      }
    }

    if (delegate_) {
      if (auto const res =
              delegate_->OnTopLevelWindowProc(hwnd, message, wparam, lparam)) {
        return *res;
      }
      if (auto const res =
              delegate_->OnMessage(this, hwnd, message, wparam, lparam)) {
        return *res;
      }
    }

    return ::DefWindowProcW(hwnd, message, wparam, lparam);
  }

  if (message == WM_NCDESTROY) {
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    window_handle_ = nullptr;
    if (delegate_) {
      delegate_->OnWindowDestroyed(this, hwnd);
    }
    return 0;
  }

  if (delegate_) {
    if (auto const res =
            delegate_->OnTopLevelWindowProc(hwnd, message, wparam, lparam)) {
      return *res;
    }
    if (auto const res =
            delegate_->OnMessage(this, hwnd, message, wparam, lparam)) {
      return *res;
    }
  }

  if (positioning_policy_) {
    auto default_dpi_handler = [this, hwnd, message, wparam,
                                lparam]() -> LRESULT {
      if (chrome_policy_) {
        if (auto res =
                chrome_policy_->HandleMessage(hwnd, message, wparam, lparam)) {
          return *res;
        }
      }
      return ::DefWindowProcW(hwnd, message, wparam, lparam);
    };

    if (auto const res = positioning_policy_->HandleMessage(
            hwnd, message, wparam, lparam, default_dpi_handler)) {
      return *res;
    }
  }

  switch (message) {
    case WM_GETMINMAXINFO:
      if (sizing_policy_) {
        if (auto const res = sizing_policy_->HandleGetMinMaxInfo(
                hwnd, reinterpret_cast<MINMAXINFO*>(lparam), GetFullscreen())) {
          return *res;
        }
      }
      break;

    case WM_SIZE:
      if (HWND const child_hwnd = GetFlutterViewWindowHandle()) {
        ::MoveWindow(child_hwnd, 0, 0, LOWORD(lparam), HIWORD(lparam), TRUE);
      }
      break;

    case WM_ACTIVATE:
      HandleWindowActivation(hwnd, wparam);
      return 0;

    case WM_WINDOWPOSCHANGED: {
      for (HostWindow* const owned : HostWindow::GetOwnedWindows(hwnd)) {
        if (owned->positioning_policy() &&
            owned->positioning_policy()->mode() ==
                PositioningPolicy::Mode::kSatellite) {
          owned->OnParentMoved();
        }
      }
      break;
    }
  }

  if (chrome_policy_) {
    if (auto const res =
            chrome_policy_->HandleMessage(hwnd, message, wparam, lparam)) {
      return *res;
    }
  }

  return ::DefWindowProcW(hwnd, message, wparam, lparam);
}

void HostWindow::HandleWindowActivation(HWND hwnd, WPARAM wparam) {
  if (LOWORD(wparam) == WA_INACTIVE) {
    return;
  }

  if (ModalPolicy::RedirectActivationIfDisabled(hwnd)) {
    return;
  }

  FocusRootView();
}

void HostWindow::DidUpdateViewSize(size_t width, size_t height) {
  if (sizing_policy_ && window_handle_) {
    sizing_policy_->DidUpdateViewSize(window_handle_, width, height);
  }
}

PhysicalWindowBounds HostWindow::GetWorkArea() const {
  if (positioning_policy_) {
    return positioning_policy_->GetParentWorkArea();
  }
  if (sizing_policy_ && window_handle_) {
    return sizing_policy_->GetWorkArea(window_handle_);
  }
  return PhysicalWindowBounds{10000, 10000};
}

HWND HostWindow::GetFlutterViewWindowHandle() const {
  if (view_controller_ && view_controller_->view()) {
    return view_controller_->view()->GetWindowHandle();
  }
  return nullptr;
}

void HostWindow::SetContentSize(const flutter::WindowSizeRequest& size) {
  if (!sizing_policy_ || !window_handle_) {
    return;
  }
  if (fullscreen_policy_ && fullscreen_policy_->GetFullscreen()) {
    auto& saved = fullscreen_policy_->mutable_saved_window_info();
    if (saved.has_value()) {
      sizing_policy_->SetContentSize(window_handle_, size, &saved->rect,
                                     saved->style, saved->ex_style, saved->dpi);
      return;
    }
  }
  sizing_policy_->SetContentSize(window_handle_, size);
}

void HostWindow::SetConstraints(const flutter::WindowConstraints& constraints) {
  if (!sizing_policy_ || !window_handle_) {
    return;
  }
  if (fullscreen_policy_ && fullscreen_policy_->GetFullscreen()) {
    auto& saved = fullscreen_policy_->mutable_saved_window_info();
    if (saved.has_value()) {
      sizing_policy_->SetConstraints(window_handle_, constraints, &saved->rect,
                                     saved->style, saved->ex_style, saved->dpi);
      return;
    }
  }
  sizing_policy_->SetConstraints(window_handle_, constraints);
}

void HostWindow::SetFullscreen(
    bool fullscreen,
    std::optional<FlutterEngineDisplayId> display_id) {
  if (fullscreen_policy_ && window_handle_) {
    fullscreen_policy_->SetFullscreen(window_handle_, fullscreen, display_id,
                                      display_manager_);
  }
}

bool HostWindow::GetFullscreen() const {
  return fullscreen_policy_ ? fullscreen_policy_->GetFullscreen() : false;
}

void HostWindow::UpdatePosition() {
  if (positioning_policy_ && sizing_policy_ && window_handle_) {
    positioning_policy_->UpdatePosition(
        window_handle_, sizing_policy_->physical_width(),
        sizing_policy_->physical_height(),
        [this]() { SendCurrentWindowMetrics(); });
  }
}

void HostWindow::OnParentMoved() {
  if (positioning_policy_ && window_handle_) {
    positioning_policy_->OnParentMoved(window_handle_);
  }
}

void HostWindow::SetSatelliteParent(HWND new_parent) {
  if (positioning_policy_ && window_handle_) {
    positioning_policy_->SetSatelliteParent(window_handle_, new_parent);
  }
}

HostWindow* HostWindow::GetOwnerWindow() const {
  if (!window_handle_) {
    return nullptr;
  }
  if (HWND const owner = ::GetWindow(window_handle_, GW_OWNER)) {
    return GetThisFromHandle(owner);
  }
  return nullptr;
}

void HostWindow::UpdateModalState() {
  if (window_handle_) {
    ModalPolicy::UpdateModalState(window_handle_);
  }
}

void HostWindow::FocusRootView() {
  if (view_controller_ && view_controller_->view()) {
    view_controller_->view()->Focus();
  } else if (HWND const child = GetFlutterViewWindowHandle()) {
    ::SetFocus(child);
  }
  if (delegate_ && window_handle_) {
    delegate_->OnFocus(this, window_handle_);
  }
}

void HostWindow::OnFirstFrame() {
  if (positioning_policy_ && window_handle_) {
    positioning_policy_->OnFirstFrame(window_handle_,
                                      [this]() { SendCurrentWindowMetrics(); });
  }
}

void HostWindow::Destroy() {
  if (window_handle_ != nullptr && ::IsWindow(window_handle_)) {
    ::DestroyWindow(window_handle_);
  }
}

void HostWindow::SendCurrentWindowMetrics() {
  if (view_controller_ && view_controller_->view() &&
      view_controller_->engine()) {
    auto const metrics_event =
        view_controller_->view()->CreateWindowMetricsEvent();
    view_controller_->engine()->SendWindowMetricsEvent(metrics_event);
  }
}

}  // namespace windows_embedder
}  // namespace flutter
