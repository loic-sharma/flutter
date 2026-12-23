// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWS_CURSOR_PROVIDER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWS_CURSOR_PROVIDER_H_

#include <windows.h>

#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/windows_proc_table.h"

namespace flutter {

// Maps Flutter cursor names to Windows HCURSORs and updates the active cursor.
class WindowsCursorProvider {
 public:
  explicit WindowsCursorProvider(
      std::shared_ptr<WindowsProcTable> windows_proc_table);
  ~WindowsCursorProvider() = default;

  // Maps a Flutter cursor name to an HCURSOR.
  //
  // Returns the arrow cursor for unknown constants, and nullptr for "none".
  //
  // This map must be kept in sync with Flutter framework's
  // services/mouse_cursor.dart.
  HCURSOR GetCursorByName(const std::string& cursor_name) const;

  // Sets the cursor that should be used when the mouse is over the Flutter
  // content. See mouse_cursor.dart for the values and meanings of cursor_name.
  void UpdateCursor(const std::string& cursor_name) const;

  // Sets the cursor directly from a cursor handle.
  void SetCursor(HCURSOR cursor) const;

 private:
  std::shared_ptr<WindowsProcTable> windows_proc_table_;

  FML_DISALLOW_COPY_AND_ASSIGN(WindowsCursorProvider);
};

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWS_CURSOR_PROVIDER_H_
