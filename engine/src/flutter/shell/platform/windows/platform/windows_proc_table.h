// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WINDOWS_PROC_TABLE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WINDOWS_PROC_TABLE_H_

#include <dwmapi.h>

#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/fml/native_library.h"

namespace flutter {
namespace windows_embedder {

// Lookup table for Windows APIs that aren't available on all versions of
// Windows, or for mocking Windows API calls in unit tests.
class WindowsProcTable {
 public:
  enum WINDOWCOMPOSITIONATTRIB { WCA_ACCENT_POLICY = 19 };

  struct WINDOWCOMPOSITIONATTRIBDATA {
    WINDOWCOMPOSITIONATTRIB Attrib;
    PVOID pvData;
    SIZE_T cbData;
  };

  WindowsProcTable();
  virtual ~WindowsProcTable();

  virtual BOOL GetPointerType(UINT32 pointer_id,
                              POINTER_INPUT_TYPE* pointer_type) const;

  virtual BOOL GetPointerInfo(UINT32 pointer_id,
                              POINTER_INFO* pointer_info) const;

  virtual BOOL GetPointerPenInfo(UINT32 pointer_id,
                                 POINTER_PEN_INFO* pointer_pen_info) const;

  virtual LRESULT GetThreadPreferredUILanguages(DWORD flags,
                                                PULONG count,
                                                PZZWSTR languages,
                                                PULONG length) const;

  virtual bool GetHighContrastEnabled() const;

  virtual bool DwmIsCompositionEnabled() const;

  virtual HRESULT DwmFlush() const;

  virtual HRESULT DwmGetCompositionTimingInfo(
      HWND hwnd,
      DWM_TIMING_INFO* timing_info) const;

  virtual HCURSOR LoadCursor(HINSTANCE instance, LPCWSTR cursor_name) const;

  virtual HCURSOR SetCursor(HCURSOR cursor) const;

  virtual UINT_PTR SetTimer(HWND hwnd,
                            UINT_PTR timer_id,
                            UINT interval,
                            TIMERPROC callback) const;

  virtual BOOL KillTimer(HWND hwnd, UINT_PTR timer_id) const;

  virtual BOOL EnableNonClientDpiScaling(HWND hwnd) const;

  virtual BOOL SetWindowCompositionAttribute(
      HWND hwnd,
      WINDOWCOMPOSITIONATTRIBDATA* data) const;

  virtual HRESULT DwmExtendFrameIntoClientArea(HWND hwnd,
                                               const MARGINS* pMarInset) const;

  virtual HRESULT DwmSetWindowAttribute(HWND hwnd,
                                        DWORD dwAttribute,
                                        LPCVOID pvAttribute,
                                        DWORD cbAttribute) const;

  virtual BOOL AdjustWindowRectExForDpi(LPRECT lpRect,
                                        DWORD dwStyle,
                                        BOOL bMenu,
                                        DWORD dwExStyle,
                                        UINT dpi) const;

  virtual int GetSystemMetrics(int nIndex) const;

  virtual BOOL EnumDisplayDevices(LPCWSTR lpDevice,
                                  DWORD iDevNum,
                                  PDISPLAY_DEVICE lpDisplayDevice,
                                  DWORD dwFlags) const;

  virtual BOOL EnumDisplaySettings(LPCWSTR lpszDeviceName,
                                   DWORD iModeNum,
                                   DEVMODEW* lpDevMode) const;

  virtual BOOL GetMonitorInfo(HMONITOR hMonitor, LPMONITORINFO lpmi) const;

  virtual BOOL EnumDisplayMonitors(HDC hdc,
                                   LPCRECT lprcClip,
                                   MONITORENUMPROC lpfnEnum,
                                   LPARAM dwData) const;

 private:
  using GetPointerType_ = BOOL __stdcall(UINT32 pointerId,
                                         POINTER_INPUT_TYPE* pointerType);
  using GetPointerInfo_ = BOOL __stdcall(UINT32 pointerId,
                                         POINTER_INFO* pointerInfo);
  using GetPointerPenInfo_ = BOOL __stdcall(UINT32 pointerId,
                                            POINTER_PEN_INFO* penInfo);
  using EnableNonClientDpiScaling_ = BOOL __stdcall(HWND hwnd);
  using SetWindowCompositionAttribute_ =
      BOOL __stdcall(HWND, WINDOWCOMPOSITIONATTRIBDATA*);
  using AdjustWindowRectExForDpi_ = BOOL __stdcall(LPRECT lpRect,
                                                   DWORD dwStyle,
                                                   BOOL bMenu,
                                                   DWORD dwExStyle,
                                                   UINT dpi);

  fml::RefPtr<fml::NativeLibrary> user32_;

  std::optional<GetPointerType_*> get_pointer_type_;
  std::optional<GetPointerInfo_*> get_pointer_info_;
  std::optional<GetPointerPenInfo_*> get_pointer_pen_info_;
  std::optional<EnableNonClientDpiScaling_*> enable_non_client_dpi_scaling_;
  std::optional<SetWindowCompositionAttribute_*>
      set_window_composition_attribute_;
  std::optional<AdjustWindowRectExForDpi_*> adjust_window_rect_ext_for_dpi_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowsProcTable);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WINDOWS_PROC_TABLE_H_
