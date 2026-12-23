// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/view/win32_window.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/platform/win/wstring_conversion.h"
#include "flutter/shell/platform/windows/platform/dpi_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {

std::mutex& WindowClassRegistryMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

std::unordered_map<std::wstring, size_t>& WindowClassRefCounts() {
  static auto* counts = new std::unordered_map<std::wstring, size_t>();
  return *counts;
}

template <typename Vector, typename Handler>
void EraseHandlerFromVector(Vector& vec, Handler* target) {
  vec.erase(std::remove(vec.begin(), vec.end(), target), vec.end());
}

}  // namespace

WindowMessageRouter::WindowMessageRouter() = default;
WindowMessageRouter::~WindowMessageRouter() = default;

void WindowMessageRouter::RegisterHandler(UINT message,
                                          WindowMessageHandler* handler) {
  if (!handler) {
    return;
  }
  auto& list = exact_handlers_[message];
  if (std::find(list.begin(), list.end(), handler) == list.end()) {
    list.push_back(handler);
  }
}

void WindowMessageRouter::RegisterRangeHandler(UINT min_message,
                                               UINT max_message,
                                               WindowMessageHandler* handler) {
  if (!handler || min_message > max_message) {
    return;
  }
  range_handlers_.push_back(RangeEntry{min_message, max_message, handler});
}

void WindowMessageRouter::RegisterFallbackHandler(
    WindowMessageHandler* handler) {
  if (!handler) {
    return;
  }
  if (std::find(fallback_handlers_.begin(), fallback_handlers_.end(),
                handler) == fallback_handlers_.end()) {
    fallback_handlers_.push_back(handler);
  }
}

void WindowMessageRouter::UnregisterHandler(WindowMessageHandler* handler) {
  if (!handler) {
    return;
  }
  for (auto it = exact_handlers_.begin(); it != exact_handlers_.end();) {
    EraseHandlerFromVector(it->second, handler);
    if (it->second.empty()) {
      it = exact_handlers_.erase(it);
    } else {
      ++it;
    }
  }
  range_handlers_.erase(
      std::remove_if(range_handlers_.begin(), range_handlers_.end(),
                     [handler](const RangeEntry& entry) {
                       return entry.handler == handler;
                     }),
      range_handlers_.end());
  EraseHandlerFromVector(fallback_handlers_, handler);
}

std::optional<LRESULT> WindowMessageRouter::Route(HWND hwnd,
                                                  UINT message,
                                                  WPARAM wparam,
                                                  LPARAM lparam) const {
  auto exact_it = exact_handlers_.find(message);
  if (exact_it != exact_handlers_.end()) {
    auto handlers = exact_it->second;
    for (WindowMessageHandler* handler : handlers) {
      if (auto result =
              handler->HandleWindowMessage(hwnd, message, wparam, lparam)) {
        return result;
      }
    }
  }

  auto range_copy = range_handlers_;
  for (const RangeEntry& entry : range_copy) {
    if (message >= entry.min_message && message <= entry.max_message) {
      if (auto result = entry.handler->HandleWindowMessage(hwnd, message,
                                                           wparam, lparam)) {
        return result;
      }
    }
  }

  auto fallback_copy = fallback_handlers_;
  for (WindowMessageHandler* handler : fallback_copy) {
    if (auto result =
            handler->HandleWindowMessage(hwnd, message, wparam, lparam)) {
      return result;
    }
  }

  return std::nullopt;
}

Win32Window::Win32Window(std::shared_ptr<WindowsProcTable> proc_table)
    : proc_table_(std::move(proc_table)), current_dpi_(GetDpiForHWND(nullptr)) {
  if (!proc_table_) {
    proc_table_ = std::make_shared<WindowsProcTable>();
  }
}

Win32Window::~Win32Window() {
  Destroy();
}

bool Win32Window::InitializeChild(const char* title,
                                  unsigned int width,
                                  unsigned int height) {
  std::wstring wide_title =
      title ? fml::Utf8ToWideString(title) : L"FLUTTERVIEW";
  return Create(wide_title, wide_title, CW_USEDEFAULT, CW_USEDEFAULT,
                static_cast<int>(width), static_cast<int>(height), HWND_MESSAGE,
                WS_CHILD | WS_VISIBLE, 0);
}

bool Win32Window::Create(const std::wstring& class_name,
                         const std::wstring& title,
                         int x,
                         int y,
                         int width,
                         int height,
                         HWND parent,
                         DWORD style,
                         DWORD ex_style) {
  Destroy();

  HINSTANCE instance = ::GetModuleHandle(nullptr);
  if (!RegisterWindowClass(class_name, instance)) {
    return false;
  }

  current_width_ = width > 0 ? static_cast<UINT>(width) : 0;
  current_height_ = height > 0 ? static_cast<UINT>(height) : 0;

  HWND hwnd =
      ::CreateWindowExW(ex_style, class_name.c_str(), title.c_str(), style, x,
                        y, width, height, parent, nullptr, instance, this);
  if (hwnd == nullptr) {
    auto error = ::GetLastError();
    LPWSTR message = nullptr;
    ::FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER |
                         FORMAT_MESSAGE_FROM_SYSTEM |
                         FORMAT_MESSAGE_IGNORE_INSERTS,
                     nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                     reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    if (message) {
      ::OutputDebugStringW(message);
      ::LocalFree(message);
    }
    UnregisterWindowClass();
    return false;
  }

  return true;
}

void Win32Window::Show(int cmd_show) {
  if (window_handle_) {
    ::ShowWindow(window_handle_, cmd_show);
  }
}

void Win32Window::Destroy() {
  if (window_handle_) {
    HWND hwnd = window_handle_;
    window_handle_ = nullptr;
    ::SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
    ::DestroyWindow(hwnd);
  }
  UnregisterWindowClass();
}

bool Win32Window::Focus() {
  if (window_handle_ == nullptr) {
    return false;
  }
  return ::SetFocus(window_handle_) != nullptr;
}

float Win32Window::GetDpiScale() const {
  return static_cast<float>(current_dpi_) / static_cast<float>(kDefaultDpi);
}

RECT Win32Window::GetClientArea() const {
  RECT rect = {};
  if (window_handle_ && ::GetClientRect(window_handle_, &rect)) {
    return rect;
  }
  rect.right = static_cast<LONG>(current_width_);
  rect.bottom = static_cast<LONG>(current_height_);
  return rect;
}

bool Win32Window::ClearSoftwareBitmap() {
  if (!window_handle_) {
    return false;
  }
  HDC dc = ::GetDC(window_handle_);
  if (!dc) {
    return false;
  }
  bool result = ::PatBlt(dc, 0, 0, static_cast<int>(current_width_),
                         static_cast<int>(current_height_), BLACKNESS) != FALSE;
  ::ReleaseDC(window_handle_, dc);
  return result;
}

bool Win32Window::PresentSoftwareBitmap(const void* allocation,
                                        size_t row_bytes,
                                        size_t height) {
  if (!window_handle_ || !allocation || row_bytes < 4 || height == 0) {
    return false;
  }
  HDC dc = ::GetDC(window_handle_);
  if (!dc) {
    return false;
  }
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = static_cast<LONG>(row_bytes / 4);
  bmi.bmiHeader.biHeight = -static_cast<LONG>(height);
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  bmi.bmiHeader.biSizeImage = 0;
  int ret = ::SetDIBitsToDevice(
      dc, 0, 0, static_cast<DWORD>(row_bytes / 4), static_cast<DWORD>(height),
      0, 0, 0, static_cast<UINT>(height), allocation, &bmi, DIB_RGB_COLORS);
  ::ReleaseDC(window_handle_, dc);
  return ret != 0;
}

LRESULT Win32Window::Win32DefWindowProc(HWND hwnd,
                                        UINT msg,
                                        WPARAM wparam,
                                        LPARAM lparam) {
  return ::DefWindowProcW(hwnd, msg, wparam, lparam);
}

BOOL Win32Window::Win32PeekMessage(LPMSG lp_msg,
                                   UINT w_msg_filter_min,
                                   UINT w_msg_filter_max,
                                   UINT w_remove_msg) {
  return ::PeekMessage(lp_msg, window_handle_, w_msg_filter_min,
                       w_msg_filter_max, w_remove_msg);
}

uint32_t Win32Window::Win32MapVkToChar(uint32_t virtual_key) {
  return ::MapVirtualKey(virtual_key, MAPVK_VK_TO_CHAR);
}

UINT Win32Window::Win32DispatchMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
  return static_cast<UINT>(::SendMessage(window_handle_, msg, wparam, lparam));
}

// static
Win32Window* Win32Window::FromHandle(HWND window) noexcept {
  return reinterpret_cast<Win32Window*>(
      ::GetWindowLongPtr(window, GWLP_USERDATA));
}

// static
LRESULT CALLBACK Win32Window::WndProc(HWND window,
                                      UINT message,
                                      WPARAM wparam,
                                      LPARAM lparam) noexcept {
  if (message == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCT*>(lparam);
    auto* that = static_cast<Win32Window*>(cs->lpCreateParams);
    if (that) {
      ::SetWindowLongPtr(window, GWLP_USERDATA,
                         reinterpret_cast<LONG_PTR>(that));
      that->window_handle_ = window;
      that->proc_table_->EnableNonClientDpiScaling(window);
      if (auto routed =
              that->message_router_.Route(window, message, wparam, lparam)) {
        return *routed;
      }
    }
    return ::DefWindowProcW(window, message, wparam, lparam);
  }

  if (Win32Window* that = FromHandle(window)) {
    return that->HandleMessage(message, wparam, lparam);
  }

  return ::DefWindowProcW(window, message, wparam, lparam);
}

LRESULT Win32Window::HandleMessage(UINT message,
                                   WPARAM wparam,
                                   LPARAM lparam) noexcept {
  switch (message) {
    case kWmDpiChangedBeforeParent: {
      current_dpi_ = GetDpiForHWND(window_handle_);
      if (auto routed =
              message_router_.Route(window_handle_, message, wparam, lparam)) {
        return *routed;
      }
      return 0;
    }
    case WM_DPICHANGED: {
      const UINT dpi = HIWORD(wparam);
      current_dpi_ = dpi != 0 ? dpi : GetDpiForHWND(window_handle_);
      if (auto routed =
              message_router_.Route(window_handle_, message, wparam, lparam)) {
        return *routed;
      }
      break;
    }
    case WM_SIZE: {
      current_width_ = LOWORD(lparam);
      current_height_ = HIWORD(lparam);
      if (auto routed =
              message_router_.Route(window_handle_, message, wparam, lparam)) {
        return *routed;
      }
      break;
    }
    case WM_NCDESTROY: {
      auto routed =
          message_router_.Route(window_handle_, message, wparam, lparam);
      HWND hwnd = window_handle_;
      window_handle_ = nullptr;
      if (hwnd) {
        ::SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
      }
      if (routed) {
        return *routed;
      }
      return Win32DefWindowProc(hwnd, message, wparam, lparam);
    }
    default: {
      if (auto routed =
              message_router_.Route(window_handle_, message, wparam, lparam)) {
        return *routed;
      }
      break;
    }
  }

  return Win32DefWindowProc(window_handle_, message, wparam, lparam);
}

bool Win32Window::RegisterWindowClass(const std::wstring& class_name,
                                      HINSTANCE instance) {
  std::lock_guard<std::mutex> lock(WindowClassRegistryMutex());
  auto& ref_counts = WindowClassRefCounts();
  auto it = ref_counts.find(class_name);
  if (it != ref_counts.end() && it->second > 0) {
    ++it->second;
    window_class_name_ = class_name;
    class_instance_ = instance;
    class_registered_ = true;
    return true;
  }

  WNDCLASSW window_class{};
  window_class.hCursor = ::LoadCursor(nullptr, IDC_ARROW);
  window_class.lpszClassName = class_name.c_str();
  window_class.style = CS_HREDRAW | CS_VREDRAW;
  window_class.cbClsExtra = 0;
  window_class.cbWndExtra = 0;
  window_class.hInstance = instance;
  window_class.hIcon = nullptr;
  window_class.hbrBackground = nullptr;
  window_class.lpszMenuName = nullptr;
  window_class.lpfnWndProc = WndProc;

  if (!::RegisterClassW(&window_class)) {
    if (::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
      return false;
    }
    ::SetLastError(ERROR_SUCCESS);
  }

  ref_counts[class_name] = 1;
  window_class_name_ = class_name;
  class_instance_ = instance;
  class_registered_ = true;
  return true;
}

void Win32Window::UnregisterWindowClass() {
  if (!class_registered_) {
    return;
  }
  class_registered_ = false;

  std::lock_guard<std::mutex> lock(WindowClassRegistryMutex());
  auto& ref_counts = WindowClassRefCounts();
  auto it = ref_counts.find(window_class_name_);
  if (it != ref_counts.end()) {
    if (it->second > 1) {
      --it->second;
      return;
    }
    ref_counts.erase(it);
  }

  if (!::UnregisterClassW(window_class_name_.c_str(), class_instance_)) {
    // Clear thread-local Win32 error when another component still holds an
    // external window of the same class name.
    ::SetLastError(ERROR_SUCCESS);
  }
}

}  // namespace windows_embedder
}  // namespace flutter
