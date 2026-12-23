// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/dpi_utils.h"

#include "flutter/fml/macros.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr UINT kEffectiveDpiMonitorType = 0;

template <typename T>
bool AssignProcAddress(HMODULE module, const char* name, T*& out_proc) {
  out_proc = reinterpret_cast<T*>(::GetProcAddress(module, name));
  return out_proc != nullptr;
}

class DpiHelper {
 public:
  DpiHelper();
  ~DpiHelper();

  UINT GetDpiForWindow(HWND hwnd);
  UINT GetDpiForMonitor(HMONITOR monitor);

 private:
  using GetDpiForWindow_ = UINT __stdcall(HWND);
  using GetDpiForMonitor_ = HRESULT __stdcall(HMONITOR hmonitor,
                                              UINT dpiType,
                                              UINT* dpiX,
                                              UINT* dpiY);

  GetDpiForWindow_* get_dpi_for_window_ = nullptr;
  GetDpiForMonitor_* get_dpi_for_monitor_ = nullptr;

  HMODULE user32_module_ = nullptr;
  HMODULE shlib_module_ = nullptr;
  bool dpi_for_window_supported_ = false;
  bool dpi_for_monitor_supported_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(DpiHelper);
};

DpiHelper::DpiHelper() {
  if ((user32_module_ = ::LoadLibraryA("User32.dll")) != nullptr) {
    dpi_for_window_supported_ = AssignProcAddress(
        user32_module_, "GetDpiForWindow", get_dpi_for_window_);
  }
  if ((shlib_module_ = ::LoadLibraryA("Shcore.dll")) != nullptr) {
    dpi_for_monitor_supported_ = AssignProcAddress(
        shlib_module_, "GetDpiForMonitor", get_dpi_for_monitor_);
  }
}

DpiHelper::~DpiHelper() {
  if (user32_module_ != nullptr) {
    ::FreeLibrary(user32_module_);
  }
  if (shlib_module_ != nullptr) {
    ::FreeLibrary(shlib_module_);
  }
}

UINT DpiHelper::GetDpiForWindow(HWND hwnd) {
  if (dpi_for_window_supported_ && hwnd != nullptr) {
    return get_dpi_for_window_(hwnd);
  }

  if (dpi_for_monitor_supported_) {
    HMONITOR monitor = nullptr;
    if (hwnd != nullptr) {
      monitor = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    }
    return GetDpiForMonitor(monitor);
  }

  HDC hdc = ::GetDC(hwnd);
  UINT dpi =
      hdc ? static_cast<UINT>(::GetDeviceCaps(hdc, LOGPIXELSX)) : kDefaultDpi;
  if (hdc) {
    ::ReleaseDC(hwnd, hdc);
  }
  return dpi;
}

UINT DpiHelper::GetDpiForMonitor(HMONITOR monitor) {
  if (dpi_for_monitor_supported_) {
    if (monitor == nullptr) {
      const POINT target_point = {0, 0};
      monitor = ::MonitorFromPoint(target_point, MONITOR_DEFAULTTOPRIMARY);
    }
    UINT dpi_x = 0;
    UINT dpi_y = 0;
    HRESULT result =
        get_dpi_for_monitor_(monitor, kEffectiveDpiMonitorType, &dpi_x, &dpi_y);
    if (SUCCEEDED(result)) {
      return dpi_x;
    }
  }
  return kDefaultDpi;
}

DpiHelper* GetHelper() {
  static DpiHelper* dpi_helper = new DpiHelper();
  return dpi_helper;
}

}  // namespace

UINT GetDpiForHWND(HWND hwnd) {
  return GetHelper()->GetDpiForWindow(hwnd);
}

UINT GetDpiForMonitor(HMONITOR monitor) {
  return GetHelper()->GetDpiForMonitor(monitor);
}

}  // namespace windows_embedder
}  // namespace flutter
