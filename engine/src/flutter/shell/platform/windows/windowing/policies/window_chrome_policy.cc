// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windowing/policies/window_chrome_policy.h"

#include <dwmapi.h>
#include <utility>

#include "flutter/shell/platform/windows/platform/rect_helper.h"
#include "flutter/shell/platform/windows/platform/windowsx_shim.h"

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

namespace flutter {
namespace windows_embedder {

namespace {

constexpr wchar_t kPersonalizeSubKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t kAppsUseLightThemeValue[] = L"AppsUseLightTheme";

}  // namespace

WindowChromePolicy::WindowChromePolicy(std::shared_ptr<WindowsProcTable> win32)
    : win32_(std::move(win32)) {
  if (!win32_) {
    win32_ = std::make_shared<WindowsProcTable>();
  }
}

WindowChromePolicy::~WindowChromePolicy() = default;

// static
bool WindowChromePolicy::ShouldUseDarkModeFromRegistry() {
  DWORD value = 1;
  DWORD value_size = sizeof(value);
  LSTATUS status = ::RegGetValueW(HKEY_CURRENT_USER, kPersonalizeSubKey,
                                  kAppsUseLightThemeValue, RRF_RT_REG_DWORD,
                                  nullptr, &value, &value_size);
  if (status != ERROR_SUCCESS) {
    return false;
  }
  return value == 0;
}

void WindowChromePolicy::UpdateTheme(HWND hwnd) const {
  if (!hwnd || !::IsWindow(hwnd)) {
    return;
  }
  BOOL const dark_mode = ShouldUseDarkModeFromRegistry() ? TRUE : FALSE;
  win32_->DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark_mode,
                                sizeof(dark_mode));
}

void WindowChromePolicy::AlignOriginWithFrame(HWND hwnd) const {
  if (!hwnd || !::IsWindow(hwnd)) {
    return;
  }
  RECT window_rect = {};
  RECT frame_rect = {};
  if (!::GetWindowRect(hwnd, &window_rect)) {
    return;
  }
  if (FAILED(::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS,
                                     &frame_rect, sizeof(frame_rect)))) {
    return;
  }

  int const dx = window_rect.left - frame_rect.left;
  int const dy = window_rect.top - frame_rect.top;
  if (dx != 0 || dy != 0) {
    ::SetWindowPos(hwnd, nullptr, window_rect.left + dx, window_rect.top + dy,
                   0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

std::optional<LRESULT> WindowChromePolicy::HandleMessage(HWND hwnd,
                                                         UINT message,
                                                         WPARAM wparam,
                                                         LPARAM lparam) {
  switch (message) {
    case WM_NCLBUTTONDOWN: {
      if (wparam == HTCAPTION) {
        // Post a synthetic WM_MOUSEMOVE to work around the Windows modal
        // drag-loop hang when clicking on the caption bar.
        POINT cursor_pos = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (::ScreenToClient(hwnd, &cursor_pos)) {
          ::PostMessageW(hwnd, WM_MOUSEMOVE, 0,
                         MAKELPARAM(cursor_pos.x, cursor_pos.y));
        } else {
          ::PostMessageW(hwnd, WM_MOUSEMOVE, 0, lparam);
        }
      }
      return std::nullopt;
    }

    case WM_DPICHANGED: {
      auto const* const suggested_rect = reinterpret_cast<RECT const*>(lparam);
      if (suggested_rect) {
        ::SetWindowPos(hwnd, nullptr, suggested_rect->left, suggested_rect->top,
                       RectWidth(*suggested_rect), RectHeight(*suggested_rect),
                       SWP_NOZORDER | SWP_NOACTIVATE);
      }
      return 0;
    }

    case WM_DWMCOLORIZATIONCOLORCHANGED:
    case WM_SETTINGCHANGE:
      UpdateTheme(hwnd);
      return std::nullopt;
  }

  return std::nullopt;
}

}  // namespace windows_embedder
}  // namespace flutter
