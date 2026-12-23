// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WCHAR_UTIL_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WCHAR_UTIL_H_

#include <string>

namespace flutter {
namespace windows_embedder {

// Convert a null-terminated wchar_t buffer to a UTF-8 std::string using
// Windows utilities. Returns an empty string on null or invalid input.
std::string WCharBufferToString(const wchar_t* wstr);

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_WCHAR_UTIL_H_
