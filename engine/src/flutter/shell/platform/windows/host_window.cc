// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/host_window.h"
#include "flutter/shell/platform/windows/host_window_dialog.h"
#include "flutter/shell/platform/windows/host_window_popup.h"
#include "flutter/shell/platform/windows/host_window_regular.h"
#include "flutter/shell/platform/windows/host_window_satellite.h"
#include "flutter/shell/platform/windows/host_window_tooltip.h"

#include <dwmapi.h>

#include "flutter/shell/platform/windows/dpi_utils.h"
#include "flutter/shell/platform/windows/flutter_window.h"
#include "flutter/shell/platform/windows/flutter_windows_view_controller.h"
#include "flutter/shell/platform/windows/wchar_util.h"
#include "flutter/shell/platform/windows/window_manager.h"

namespace {

constexpr wchar_t kWindowClassName[] = L"FLUTTER_HOST_WINDOW";

// Clamps |size| to the size of the virtual screen. Both the parameter and
// return size are in physical coordinates.
flutter::Size ClampToVirtualScreen(flutter::Size size) {
  double const virtual_screen_width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
  double const virtual_screen_height = GetSystemMetrics(SM_CYVIRTUALSCREEN);

  return flutter::Size(std::clamp(size.width(), 0.0, virtual_screen_width),
                       std::clamp(size.height(), 0.0, virtual_screen_height));
}

// Retrieves the calling thread's last-error code message as a string,
// or a fallback message if the error message cannot be formatted.
std::string GetLastErrorAsString() {
  LPWSTR message_buffer = nullptr;

  if (DWORD const size = FormatMessage(
          FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
              FORMAT_MESSAGE_IGNORE_INSERTS,
          nullptr, GetLastError(), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
          reinterpret_cast<LPTSTR>(&message_buffer), 0, nullptr)) {
    std::wstring const wide_message(message_buffer, size);
    LocalFree(message_buffer);
    message_buffer = nullptr;

    if (int const buffer_size =
            WideCharToMultiByte(CP_UTF8, 0, wide_message.c_str(), -1, nullptr,
                                0, nullptr, nullptr)) {
      std::string message(buffer_size, 0);
      WideCharToMultiByte(CP_UTF8, 0, wide_message.c_str(), -1, &message[0],
                          buffer_size, nullptr, nullptr);
      return message;
    }
  }

  if (message_buffer) {
    LocalFree(message_buffer);
  }
  std::ostringstream oss;
  oss << "Format message failed with 0x" << std::hex << std::setfill('0')
      << std::setw(8) << GetLastError();
  return oss.str();
}

// Checks whether the window class of name |class_name| is registered for the
// current application.
bool IsClassRegistered(LPCWSTR class_name) {
  WNDCLASSEX window_class = {};
  return GetClassInfoEx(GetModuleHandle(nullptr), class_name, &window_class) !=
         0;
}

// Window attribute that enables dark mode window decorations.
//
// Redefined in case the developer's machine has a Windows SDK older than
// version 10.0.22000.0.
// See:
// https://docs.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

// Updates the window frame's theme to match the system theme.
void UpdateTheme(HWND window) {
  // Registry key for app theme preference.
  const wchar_t kGetPreferredBrightnessRegKey[] =
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
  const wchar_t kGetPreferredBrightnessRegValue[] = L"AppsUseLightTheme";

  // A value of 0 indicates apps should use dark mode. A non-zero or missing
  // value indicates apps should use light mode.
  DWORD light_mode;
  DWORD light_mode_size = sizeof(light_mode);
  LSTATUS const result =
      RegGetValue(HKEY_CURRENT_USER, kGetPreferredBrightnessRegKey,
                  kGetPreferredBrightnessRegValue, RRF_RT_REG_DWORD, nullptr,
                  &light_mode, &light_mode_size);

  if (result == ERROR_SUCCESS) {
    BOOL enable_dark_mode = light_mode == 0;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE,
                          &enable_dark_mode, sizeof(enable_dark_mode));
  }
}

// Inserts |content| into the window tree.
void SetChildContent(HWND content, HWND window) {
  SetParent(content, window);
  RECT client_rect;
  GetClientRect(window, &client_rect);
  MoveWindow(content, client_rect.left, client_rect.top,
             client_rect.right - client_rect.left,
             client_rect.bottom - client_rect.top, true);
}

flutter::BoxConstraints FromWindowConstraints(
    const flutter::WindowConstraints& preferred_constraints) {
  std::optional<flutter::Size> smallest, biggest;
  if (preferred_constraints.has_view_constraints) {
    smallest = flutter::Size(preferred_constraints.view_min_width,
                             preferred_constraints.view_min_height);
    if (preferred_constraints.view_max_width > 0 &&
        preferred_constraints.view_max_height > 0) {
      biggest = flutter::Size(preferred_constraints.view_max_width,
                              preferred_constraints.view_max_height);
    }
  }

  return flutter::BoxConstraints(smallest, biggest);
}

}  // namespace

namespace flutter {

std::unique_ptr<HostWindow> HostWindow::CreateRegularWindow(
    WindowManager* window_manager,
    FlutterWindowsEngine* engine,
    const WindowSizeRequest& preferred_size,
    const WindowConstraints& preferred_constraints,
    LPCWSTR title,
    bool sized_to_content,
    bool resizable) {
  return std::unique_ptr<HostWindow>(
      new HostWindowRegular(window_manager, engine, preferred_size,
                            FromWindowConstraints(preferred_constraints), title,
                            sized_to_content, resizable));
}

std::unique_ptr<HostWindow> HostWindow::CreateDialogWindow(
    WindowManager* window_manager,
    FlutterWindowsEngine* engine,
    const WindowSizeRequest& preferred_size,
    const WindowConstraints& preferred_constraints,
    LPCWSTR title,
    HWND parent,
    bool sized_to_content,
    bool resizable) {
  return std::unique_ptr<HostWindow>(new HostWindowDialog(
      window_manager, engine, preferred_size,
      FromWindowConstraints(preferred_constraints), title,
      parent ? parent : std::optional<HWND>(), sized_to_content, resizable));
}

std::unique_ptr<HostWindow> HostWindow::CreateTooltipWindow(
    WindowManager* window_manager,
    FlutterWindowsEngine* engine,
    const WindowConstraints& preferred_constraints,
    GetWindowPositionCallback get_position_callback,
    HWND parent) {
  return std::unique_ptr<HostWindowTooltip>(new HostWindowTooltip(
      window_manager, engine, FromWindowConstraints(preferred_constraints),
      get_position_callback, parent));
}

std::unique_ptr<HostWindow> HostWindow::CreatePopupWindow(
    WindowManager* window_manager,
    FlutterWindowsEngine* engine,
    const WindowConstraints& preferred_constraints,
    GetWindowPositionCallback get_position_callback,
    HWND parent) {
  return std::unique_ptr<HostWindowPopup>(new HostWindowPopup(
      window_manager, engine, FromWindowConstraints(preferred_constraints),
      get_position_callback, parent));
}

std::unique_ptr<HostWindow> HostWindow::CreateSatelliteWindow(
    WindowManager* window_manager,
    FlutterWindowsEngine* engine,
    const WindowSizeRequest& preferred_size,
    const WindowConstraints& preferred_constraints,
    GetWindowPositionCallback get_position_callback,
    HWND parent,
    LPCWSTR title,
    bool sized_to_content,
    bool resizable) {
  return std::unique_ptr<HostWindowSatellite>(new HostWindowSatellite(
      window_manager, engine, preferred_size,
      FromWindowConstraints(preferred_constraints), get_position_callback,
      parent, title, sized_to_content, resizable));
}

HostWindow::HostWindow(WindowManager* window_manager,
                       FlutterWindowsEngine* engine)
    : window_manager_(window_manager), engine_(engine) {}

void HostWindow::InitializeFlutterView(
    HostWindowInitializationParams const& params) {
  // Set up the view.
  auto view_window = std::make_unique<FlutterWindow>(
      params.initial_window_rect.width(), params.initial_window_rect.height(),
      engine_->display_manager(), engine_->windows_proc_table());

  std::unique_ptr<FlutterWindowsView> view =
      engine_->CreateView(std::move(view_window), params.is_sized_to_content,
                          params.box_constraints, /*allow_implicit_view=*/false,
                          params.sizing_delegate);
  FML_CHECK(view != nullptr);

  view_controller_ =
      std::make_unique<FlutterWindowsViewController>(nullptr, std::move(view));
  FML_CHECK(engine_->running());
  // The Windows embedder listens to accessibility updates using the
  // view's HWND. The embedder's accessibility features may be stale if
  // the app was in headless mode.
  engine_->UpdateAccessibilityFeatures();

  // Register the window class.
  if (!IsClassRegistered(kWindowClassName)) {
    auto const idi_app_icon = 101;
    WNDCLASSEX window_class = {};
    window_class.cbSize = sizeof(WNDCLASSEX);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = HostWindow::WndProc;
    window_class.hInstance = GetModuleHandle(nullptr);
    window_class.hIcon =
        LoadIcon(window_class.hInstance, MAKEINTRESOURCE(idi_app_icon));
    if (!window_class.hIcon) {
      window_class.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    }
    window_class.hCursor = LoadCursor(nullptr, IDC_ARROW);
    window_class.lpszClassName = kWindowClassName;

    FML_CHECK(RegisterClassEx(&window_class));
  }

  // Create the native window.
  window_handle_ = CreateWindowEx(
      params.extended_window_style, kWindowClassName, params.title,
      params.window_style, params.initial_window_rect.left(),
      params.initial_window_rect.top(), params.initial_window_rect.width(),
      params.initial_window_rect.height(),
      params.owner_window ? *params.owner_window : nullptr, nullptr,
      GetModuleHandle(nullptr), engine_->windows_proc_table().get());
  FML_CHECK(window_handle_ != nullptr);

  // Adjust the window position so its origin aligns with the top-left corner
  // of the window frame, not the window rectangle (which includes the
  // drop-shadow). This adjustment must be done post-creation since the frame
  // rectangle is only available after the window has been created.
  AlignOriginWithFrame();

  UpdateTheme(window_handle_);

  SetChildContent(view_controller_->view()->GetWindowHandle(), window_handle_);

  // Defer showing the window until the first frame is rendered so the user
  // doesn't see a blank window. Each view has its own first-frame callback,
  // so this works correctly for multi-window apps.
  view_controller_->view()->SetFirstFrameCallback(
      [this, weak_alive = std::weak_ptr<int>(alive_), hwnd = window_handle_,
       cmd_show = params.nCmdShow]() {
        if (weak_alive.expired() || !::IsWindow(hwnd)) {
          return;
        }
        OnFirstFrame();
        ShowWindow(hwnd, cmd_show);
      });
  archetype_ = params.archetype;
  SetWindowLongPtr(window_handle_, GWLP_USERDATA,
                   reinterpret_cast<LONG_PTR>(this));
}

void HostWindow::OnFirstFrame() {}

void HostWindow::AlignOriginWithFrame() {
  RECT frame_rect;
  if (FAILED(DwmGetWindowAttribute(window_handle_, DWMWA_EXTENDED_FRAME_BOUNDS,
                                   &frame_rect, sizeof(frame_rect)))) {
    return;
  }
  RECT window_rect;
  if (!GetWindowRect(window_handle_, &window_rect)) {
    return;
  }

  LONG const left_dropshadow_width = frame_rect.left - window_rect.left;
  LONG const top_dropshadow_height = window_rect.top - frame_rect.top;
  if (left_dropshadow_width == 0 && top_dropshadow_height == 0) {
    return;
  }

  SetWindowPos(window_handle_, nullptr,
               window_rect.left - left_dropshadow_width,
               window_rect.top - top_dropshadow_height, 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
}

HostWindow::~HostWindow() {
  if (view_controller_) {
    // Unregister the window class. Fail silently if other windows are still
    // using the class, as only the last window can successfully unregister it.
    if (!UnregisterClass(kWindowClassName, GetModuleHandle(nullptr))) {
      // Clear the error state after the failed unregistration.
      SetLastError(ERROR_SUCCESS);
    }
  }
}

HostWindow* HostWindow::GetThisFromHandle(HWND hwnd) {
  if (!hwnd) {
    return nullptr;
  }
  wchar_t class_name[256];
  if (!GetClassName(hwnd, class_name, sizeof(class_name) / sizeof(wchar_t))) {
    FML_LOG(ERROR) << "Failed to get class name for window handle " << hwnd
                   << ": " << GetLastErrorAsString();
    return nullptr;
  }
  // Ignore window handles that do not match the expected class name.
  if (wcscmp(class_name, kWindowClassName) != 0) {
    return nullptr;
  }

  return reinterpret_cast<HostWindow*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
}

HWND HostWindow::GetWindowHandle() const {
  return window_handle_;
}

HWND HostWindow::GetFlutterViewWindowHandle() const {
  return view_controller_ && view_controller_->view()
             ? view_controller_->view()->GetWindowHandle()
             : nullptr;
}

void HostWindow::FocusRootViewOf(HostWindow* window) {
  if (window == nullptr || !window->view_controller_ ||
      !window->view_controller_->view()) {
    return;
  }
  if (HWND child_content =
          window->view_controller_->view()->GetWindowHandle()) {
    SetFocus(child_content);
  }
}

void HostWindow::HandleWindowActivation(HWND hwnd, WPARAM wparam) {
  if (LOWORD(wparam) == WA_INACTIVE) {
    // The window is being deactivated; leave focus untouched. Focusing this
    // window's view would call SetFocus on its content, which reactivates the
    // window (SetFocus activates the parent of the focused window) and pulls it
    // back to the top of the z-order, taking activation from the window that is
    // being activated.
    return;
  }

  if (!IsWindowEnabled(hwnd)) {
    // Prevent a disabled window (e.g. the owner of a modal dialog) from being
    // activated using the task switcher by redirecting focus and activation to
    // the first enabled descendant.
    if (HostWindow* const enabled_descendant = FindFirstEnabledDescendant()) {
      SetActiveWindow(enabled_descendant->GetWindowHandle());
      FocusRootViewOf(this);
    }
    return;
  }

  FocusRootViewOf(this);
}

LRESULT HostWindow::WndProc(HWND hwnd,
                            UINT message,
                            WPARAM wparam,
                            LPARAM lparam) {
  if (message == WM_NCCREATE) {
    auto* const create_struct = reinterpret_cast<CREATESTRUCT*>(lparam);
    auto* const windows_proc_table =
        static_cast<WindowsProcTable*>(create_struct->lpCreateParams);
    windows_proc_table->EnableNonClientDpiScaling(hwnd);
  } else if (HostWindow* const window = GetThisFromHandle(hwnd)) {
    return window->HandleMessage(hwnd, message, wparam, lparam);
  }

  return DefWindowProc(hwnd, message, wparam, lparam);
}

LRESULT HostWindow::HandleMessage(HWND hwnd,
                                  UINT message,
                                  WPARAM wparam,
                                  LPARAM lparam) {
  auto result = engine_->window_proc_delegate_manager()->OnTopLevelWindowProc(
      window_handle_, message, wparam, lparam);
  if (result) {
    return *result;
  }

  switch (message) {
    case WM_DESTROY:
      is_being_destroyed_ = true;
      break;

    case WM_NCLBUTTONDOWN: {
      // Fix for 500ms hang after user clicks on the title bar, but before
      // moving mouse. Reference:
      // https://gamedev.net/forums/topic/672094-keeping-things-moving-during-win32-moveresize-events/5254386/
      if (SendMessage(window_handle_, WM_NCHITTEST, wparam, lparam) ==
          HTCAPTION) {
        POINT cursorPos;
        // Get the current cursor position and synthesize WM_MOUSEMOVE to
        // unblock default window proc implementation for WM_NCLBUTTONDOWN at
        // HTCAPTION.
        GetCursorPos(&cursorPos);
        ScreenToClient(window_handle_, &cursorPos);
        PostMessage(window_handle_, WM_MOUSEMOVE, 0,
                    MAKELPARAM(cursorPos.x, cursorPos.y));
      }
      break;
    }

    case WM_DPICHANGED: {
      auto* const new_scaled_window_rect = reinterpret_cast<RECT*>(lparam);
      LONG const width =
          new_scaled_window_rect->right - new_scaled_window_rect->left;
      LONG const height =
          new_scaled_window_rect->bottom - new_scaled_window_rect->top;
      SetWindowPos(hwnd, nullptr, new_scaled_window_rect->left,
                   new_scaled_window_rect->top, width, height,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      return 0;
    }

    case WM_GETMINMAXINFO: {
      RECT window_rect;
      GetWindowRect(hwnd, &window_rect);
      RECT client_rect;
      GetClientRect(hwnd, &client_rect);
      LONG const non_client_width = (window_rect.right - window_rect.left) -
                                    (client_rect.right - client_rect.left);
      LONG const non_client_height = (window_rect.bottom - window_rect.top) -
                                     (client_rect.bottom - client_rect.top);

      UINT const dpi = flutter::GetDpiForHWND(hwnd);
      double const scale_factor =
          static_cast<double>(dpi) / USER_DEFAULT_SCREEN_DPI;

      MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lparam);
      Size const min_physical_size = ClampToVirtualScreen(Size(
          box_constraints_.smallest().width() * scale_factor + non_client_width,
          box_constraints_.smallest().height() * scale_factor +
              non_client_height));

      info->ptMinTrackSize.x = min_physical_size.width();
      info->ptMinTrackSize.y = min_physical_size.height();
      Size const max_physical_size = ClampToVirtualScreen(Size(
          box_constraints_.biggest().width() * scale_factor + non_client_width,
          box_constraints_.biggest().height() * scale_factor +
              non_client_height));

      info->ptMaxTrackSize.x = max_physical_size.width();
      info->ptMaxTrackSize.y = max_physical_size.height();
      return 0;
    }

    case WM_SIZE: {
      auto child_content = GetFlutterViewWindowHandle();
      if (child_content != nullptr) {
        // Resize and reposition the child content window.
        RECT client_rect;
        GetClientRect(hwnd, &client_rect);
        MoveWindow(child_content, client_rect.left, client_rect.top,
                   client_rect.right - client_rect.left,
                   client_rect.bottom - client_rect.top, TRUE);
      }
      return 0;
    }

    case WM_ACTIVATE:
      HandleWindowActivation(hwnd, wparam);
      return 0;

    case WM_WINDOWPOSCHANGED: {
      // Satellites are anchored to this window's client area, which can move
      // even if the window itself does not (e.g. when a DPI change resizes the
      // title bar).
      auto const* const window_pos = reinterpret_cast<WINDOWPOS*>(lparam);
      UINT const kNoClientChange = SWP_NOMOVE | SWP_NOSIZE;
      if (window_pos &&
          ((window_pos->flags & kNoClientChange) != kNoClientChange ||
           (window_pos->flags & SWP_FRAMECHANGED))) {
        for (HostWindow* const owned : GetOwnedWindows()) {
          if (owned->GetArchetype() == WindowArchetype::kSatellite) {
            static_cast<HostWindowSatellite*>(owned)->OnParentMoved();
          }
        }
      }
      break;
    }

    case WM_DWMCOLORIZATIONCOLORCHANGED:
      UpdateTheme(hwnd);
      return 0;

    default:
      break;
  }

  if (!view_controller_) {
    return 0;
  }

  return DefWindowProc(hwnd, message, wparam, lparam);
}

void HostWindow::SetContentSize(const WindowSizeRequest& size) {
  if (!size.has_preferred_view_size) {
    return;
  }

  if (GetFullscreen()) {
    const auto& saved_info = fullscreen_controller_.saved_window_info();
    std::optional<Size> const window_size = GetWindowSizeForClientSize(
        *engine_->windows_proc_table(),
        Size(size.preferred_view_width, size.preferred_view_height),
        box_constraints_.smallest(), box_constraints_.biggest(),
        saved_info.style, saved_info.ex_style, window_handle_);
    if (!window_size) {
      return;
    }

    fullscreen_controller_.UpdateSavedWindowGeometry(
        ActualWindowSize{.width = size.preferred_view_width,
                         .height = size.preferred_view_height},
        static_cast<LONG>(window_size->width()),
        static_cast<LONG>(window_size->height()));
  } else {
    WINDOWINFO window_info = {.cbSize = sizeof(WINDOWINFO)};
    GetWindowInfo(window_handle_, &window_info);

    std::optional<Size> const window_size = GetWindowSizeForClientSize(
        *engine_->windows_proc_table(),
        Size(size.preferred_view_width, size.preferred_view_height),
        box_constraints_.smallest(), box_constraints_.biggest(),
        window_info.dwStyle, window_info.dwExStyle, window_handle_);

    if (!window_size) {
      return;
    }

    SetWindowPos(window_handle_, NULL, 0, 0, window_size->width(),
                 window_size->height(),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

void HostWindow::SetConstraints(const WindowConstraints& constraints) {
  box_constraints_ = FromWindowConstraints(constraints);

  if (GetFullscreen()) {
    const auto& saved_info = fullscreen_controller_.saved_window_info();
    std::optional<Size> const window_size = GetWindowSizeForClientSize(
        *engine_->windows_proc_table(),
        Size(saved_info.client_size.width, saved_info.client_size.height),
        box_constraints_.smallest(), box_constraints_.biggest(),
        saved_info.style, saved_info.ex_style, window_handle_);
    if (!window_size) {
      return;
    }

    fullscreen_controller_.UpdateSavedWindowGeometry(
        saved_info.client_size, static_cast<LONG>(window_size->width()),
        static_cast<LONG>(window_size->height()));
  } else {
    auto const client_size = GetWindowContentSize(window_handle_);
    auto const current_size = Size(client_size.width, client_size.height);
    WINDOWINFO window_info = {.cbSize = sizeof(WINDOWINFO)};
    GetWindowInfo(window_handle_, &window_info);
    std::optional<Size> const window_size = GetWindowSizeForClientSize(
        *engine_->windows_proc_table(), current_size,
        box_constraints_.smallest(), box_constraints_.biggest(),
        window_info.dwStyle, window_info.dwExStyle, window_handle_);

    if (window_size && current_size != window_size) {
      SetWindowPos(window_handle_, NULL, 0, 0, window_size->width(),
                   window_size->height(),
                   SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }
}

void HostWindow::SetFullscreen(
    bool fullscreen,
    std::optional<FlutterEngineDisplayId> display_id) {
  fullscreen_controller_.SetFullscreen(
      window_handle_, engine_->display_manager().get(),
      engine_->windows_proc_table().get(), fullscreen, display_id);
}

bool HostWindow::GetFullscreen() const {
  return fullscreen_controller_.GetFullscreen();
}

ActualWindowSize HostWindow::GetWindowContentSize(HWND hwnd) {
  RECT rect = {};
  if (!GetClientRect(hwnd, &rect)) {
    return {.width = 0, .height = 0};
  }
  double const dpr = FlutterDesktopGetDpiForHWND(hwnd) /
                     static_cast<double>(USER_DEFAULT_SCREEN_DPI);
  return {
      .width = rect.right / dpr,
      .height = rect.bottom / dpr,
  };
}

std::optional<Size> HostWindow::GetWindowSizeForClientSize(
    WindowsProcTable const& win32,
    Size const& client_size,
    std::optional<Size> smallest,
    std::optional<Size> biggest,
    DWORD window_style,
    DWORD extended_window_style,
    std::optional<HWND> const& owner_hwnd) {
  UINT const dpi = GetDpiForHWND(owner_hwnd ? *owner_hwnd : nullptr);
  double const scale_factor =
      static_cast<double>(dpi) / USER_DEFAULT_SCREEN_DPI;
  RECT rect = {
      .right = static_cast<LONG>(client_size.width() * scale_factor),
      .bottom = static_cast<LONG>(client_size.height() * scale_factor)};

  if (!win32.AdjustWindowRectExForDpi(&rect, window_style, FALSE,
                                      extended_window_style, dpi)) {
    FML_LOG(ERROR) << "Failed to run AdjustWindowRectExForDpi: "
                   << GetLastErrorAsString();
    return std::nullopt;
  }

  double width = static_cast<double>(rect.right - rect.left);
  double height = static_cast<double>(rect.bottom - rect.top);

  // Apply size constraints.
  double const non_client_width = width - (client_size.width() * scale_factor);
  double const non_client_height =
      height - (client_size.height() * scale_factor);
  if (smallest) {
    flutter::Size min_physical_size = ClampToVirtualScreen(
        flutter::Size(smallest->width() * scale_factor + non_client_width,
                      smallest->height() * scale_factor + non_client_height));
    width = std::max(width, min_physical_size.width());
    height = std::max(height, min_physical_size.height());
  }
  if (biggest) {
    flutter::Size max_physical_size = ClampToVirtualScreen(
        flutter::Size(biggest->width() * scale_factor + non_client_width,
                      biggest->height() * scale_factor + non_client_height));
    width = std::min(width, max_physical_size.width());
    height = std::min(height, max_physical_size.height());
  }

  return flutter::Size{width, height};
}

std::optional<Size> HostWindow::GetInitialWindowSize(
    FlutterWindowsEngine* engine,
    const WindowSizeRequest& preferred_size,
    const BoxConstraints& constraints,
    DWORD window_style,
    DWORD extended_window_style,
    std::optional<HWND> const& owner_window,
    bool sized_to_content) {
  double client_width;
  double client_height;
  if (sized_to_content) {
    // Use the minimum constraint as the initial window size. The window will
    // be resized to match the rendered content after the first frame.
    client_width = std::max(1.0, constraints.smallest().width());
    client_height = std::max(1.0, constraints.smallest().height());
  } else {
    client_width = preferred_size.preferred_view_width;
    client_height = preferred_size.preferred_view_height;
  }

  return GetWindowSizeForClientSize(
      *engine->windows_proc_table(), Size(client_width, client_height),
      constraints.smallest(), constraints.biggest(), window_style,
      extended_window_style, owner_window);
}

void HostWindow::EnableRecursively(bool enable) {
  EnableWindow(window_handle_, enable);

  for (HostWindow* const owned : GetOwnedWindows()) {
    owned->EnableRecursively(enable);
  }
}

HostWindow* HostWindow::FindFirstEnabledDescendant() const {
  if (IsWindowEnabled(window_handle_)) {
    return const_cast<HostWindow*>(this);
  }

  for (HostWindow* const owned : GetOwnedWindows()) {
    if (HostWindow* const result = owned->FindFirstEnabledDescendant()) {
      return result;
    }
  }

  return nullptr;
}

std::vector<HostWindow*> HostWindow::GetOwnedWindows() const {
  std::vector<HostWindow*> owned_windows;
  struct EnumData {
    HWND owner_window_handle;
    std::vector<HostWindow*>* owned_windows;
  } data{window_handle_, &owned_windows};

  EnumWindows(
      [](HWND hwnd, LPARAM lparam) -> BOOL {
        auto* const data = reinterpret_cast<EnumData*>(lparam);
        if (GetWindow(hwnd, GW_OWNER) == data->owner_window_handle) {
          HostWindow* const window = GetThisFromHandle(hwnd);
          if (window && !window->is_being_destroyed_) {
            data->owned_windows->push_back(window);
          }
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&data));

  return owned_windows;
}

HostWindow* HostWindow::GetOwnerWindow() const {
  if (HWND const owner_window_handle = GetWindow(GetWindowHandle(), GW_OWNER)) {
    return GetThisFromHandle(owner_window_handle);
  }
  return nullptr;
};

void HostWindow::DisableRecursively() {
  // Disable the window itself.
  EnableWindow(window_handle_, false);

  for (HostWindow* const owned : GetOwnedWindows()) {
    owned->DisableRecursively();
  }
}

void HostWindow::UpdateModalStateLayer() {
  auto children = GetOwnedWindows();

  if (children.empty()) {
    // Leaf window in the active path, enable it.
    EnableWindow(window_handle_, true);
  } else {
    // Non-leaf window in the active path, disable it and process children.
    EnableWindow(window_handle_, false);

    // On same level of window hierarchy the most recently created window
    // will remain enabled.
    auto latest_child = *std::max_element(
        children.begin(), children.end(), [](HostWindow* a, HostWindow* b) {
          return a->view_controller_->view()->view_id() <
                 b->view_controller_->view()->view_id();
        });

    for (HostWindow* const child : children) {
      if (child == latest_child) {
        child->UpdateModalStateLayer();
      } else {
        child->DisableRecursively();
      }
    }
  }
}

}  // namespace flutter
