// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DPI_UTILS_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DPI_UTILS_H_

#include <windows.h>

namespace flutter {
namespace windows_embedder {

constexpr UINT kDefaultDpi = 96;

// Returns the DPI for |hwnd|. Supports all DPI awareness modes, and is
// backward compatible down to Windows Vista. If |hwnd| is nullptr, returns the
// DPI for the primary monitor.
UINT GetDpiForHWND(HWND hwnd);

// Returns the DPI of a given monitor. Defaults to 96 if the API is not
// available.
UINT GetDpiForMonitor(HMONITOR monitor);

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_DPI_UTILS_H_
