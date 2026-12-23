// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_WINDOW_CHROME_POLICY_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_WINDOW_CHROME_POLICY_H_

#include <windows.h>

#include <memory>
#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

// Policy handling Win32 window chrome behaviors:
// - DWMWA_USE_IMMERSIVE_DARK_MODE updates from AppsUseLightTheme registry key
// - DWMWA_EXTENDED_FRAME_BOUNDS visible-frame origin alignment
// - WM_NCLBUTTONDOWN(HTCAPTION) synthetic WM_MOUSEMOVE hang workaround
// - WM_DPICHANGED suggested-rect resizing
class WindowChromePolicy {
 public:
  explicit WindowChromePolicy(std::shared_ptr<WindowsProcTable> win32);
  ~WindowChromePolicy();

  // Reads HKCU Personalize\AppsUseLightTheme and updates
  // DWMWA_USE_IMMERSIVE_DARK_MODE on |hwnd|.
  void UpdateTheme(HWND hwnd) const;

  // Shifts |hwnd| so its visible DWMWA_EXTENDED_FRAME_BOUNDS origin matches
  // the originally requested window origin.
  void AlignOriginWithFrame(HWND hwnd) const;

  // Handles chrome-related messages (WM_NCLBUTTONDOWN, WM_DPICHANGED,
  // WM_DWMCOLORIZATIONCOLORCHANGED, WM_SETTINGCHANGE).
  std::optional<LRESULT> HandleMessage(HWND hwnd,
                                       UINT message,
                                       WPARAM wparam,
                                       LPARAM lparam);

  // Exposed for deterministic testing without touching HKCU.
  static bool ShouldUseDarkModeFromRegistry();

 private:
  std::shared_ptr<WindowsProcTable> win32_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowChromePolicy);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_POLICIES_WINDOW_CHROME_POLICY_H_
