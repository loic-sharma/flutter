// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_WIN32_WINDOW_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_WIN32_WINDOW_H_

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

// Narrow interface for domain controllers to handle Win32 window messages.
class WindowMessageHandler {
 public:
  virtual ~WindowMessageHandler() = default;

  // Handles a Win32 window message. If an engaged LRESULT is returned, routing
  // stops and the value is returned directly from WndProc without calling
  // DefWindowProc.
  virtual std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                                     UINT message,
                                                     WPARAM wparam,
                                                     LPARAM lparam) = 0;
};

// Modular Win32 message router supporting exact-message, range, and fallback
// handlers.
class WindowMessageRouter {
 public:
  WindowMessageRouter();
  ~WindowMessageRouter();

  void RegisterHandler(UINT message, WindowMessageHandler* handler);
  void RegisterRangeHandler(UINT min_message,
                            UINT max_message,
                            WindowMessageHandler* handler);
  void RegisterFallbackHandler(WindowMessageHandler* handler);
  void UnregisterHandler(WindowMessageHandler* handler);

  std::optional<LRESULT> Route(HWND hwnd,
                               UINT message,
                               WPARAM wparam,
                               LPARAM lparam) const;

 private:
  struct RangeEntry {
    UINT min_message;
    UINT max_message;
    WindowMessageHandler* handler;
  };

  std::unordered_map<UINT, std::vector<WindowMessageHandler*>> exact_handlers_;
  std::vector<RangeEntry> range_handlers_;
  std::vector<WindowMessageHandler*> fallback_handlers_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowMessageRouter);
};

// Thin Win32 HWND wrapper with modular message routing, ref-counted window
// class registration, DPI tracking, and software bitmap blitting.
class Win32Window {
 public:
  static constexpr UINT kWmDpiChangedBeforeParent = 0x02E2;

  explicit Win32Window(std::shared_ptr<WindowsProcTable> proc_table = nullptr);
  virtual ~Win32Window();

  // Initializes as a child HWND on HWND_MESSAGE ready to be reparented.
  bool InitializeChild(const char* title,
                       unsigned int width,
                       unsigned int height);

  // Generic window creation helper.
  bool Create(const std::wstring& class_name,
              const std::wstring& title,
              int x,
              int y,
              int width,
              int height,
              HWND parent,
              DWORD style = WS_CHILD | WS_VISIBLE,
              DWORD ex_style = 0);

  void Show(int cmd_show = SW_SHOW);
  void Destroy();
  bool Focus();

  HWND GetWindowHandle() const { return window_handle_; }
  UINT GetDpi() const { return current_dpi_; }
  float GetDpiScale() const;
  RECT GetClientArea() const;

  UINT width() const { return current_width_; }
  UINT height() const { return current_height_; }

  WindowMessageRouter& message_router() { return message_router_; }
  const WindowMessageRouter& message_router() const { return message_router_; }

  const std::shared_ptr<WindowsProcTable>& proc_table() const {
    return proc_table_;
  }

  // Software rendering helpers for GDI fallback presentation.
  virtual bool ClearSoftwareBitmap();
  virtual bool PresentSoftwareBitmap(const void* allocation,
                                     size_t row_bytes,
                                     size_t height);

  // Win32 call wrappers exposed for deterministic unit testing.
  virtual LRESULT Win32DefWindowProc(HWND hwnd,
                                     UINT msg,
                                     WPARAM wparam,
                                     LPARAM lparam);
  virtual BOOL Win32PeekMessage(LPMSG lp_msg,
                                UINT w_msg_filter_min,
                                UINT w_msg_filter_max,
                                UINT w_remove_msg);
  virtual uint32_t Win32MapVkToChar(uint32_t virtual_key);
  virtual UINT Win32DispatchMessage(UINT msg, WPARAM wparam, LPARAM lparam);

  static Win32Window* FromHandle(HWND window) noexcept;

 protected:
  virtual LRESULT HandleMessage(UINT message,
                                WPARAM wparam,
                                LPARAM lparam) noexcept;

 private:
  static LRESULT CALLBACK WndProc(HWND window,
                                  UINT message,
                                  WPARAM wparam,
                                  LPARAM lparam) noexcept;

  bool RegisterWindowClass(const std::wstring& class_name, HINSTANCE instance);
  void UnregisterWindowClass();

  std::shared_ptr<WindowsProcTable> proc_table_;
  WindowMessageRouter message_router_;

  HWND window_handle_ = nullptr;
  std::wstring window_class_name_;
  HINSTANCE class_instance_ = nullptr;
  bool class_registered_ = false;

  UINT current_dpi_ = 96;
  UINT current_width_ = 0;
  UINT current_height_ = 0;

  FML_DISALLOW_COPY_AND_ASSIGN(Win32Window);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_VIEW_WIN32_WINDOW_H_
