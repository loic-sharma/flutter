// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_RECT_HELPER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_RECT_HELPER_H_

#include <windows.h>

namespace flutter {
namespace windows_embedder {

inline LONG RectWidth(const RECT& r) {
  return r.right - r.left;
}

inline LONG RectHeight(const RECT& r) {
  return r.bottom - r.top;
}

inline bool AreRectsEqual(const RECT& a, const RECT& b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_RECT_HELPER_H_
