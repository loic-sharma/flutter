// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_CURSOR_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_CURSOR_HANDLER_H_

#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_channel.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

// Handler for the flutter/mousecursor system channel and WM_SETCURSOR.
class CursorHandler : public InternalPlugin, public WindowMessageHandler {
 public:
  explicit CursorHandler(
      BinaryMessenger* messenger,
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  ~CursorHandler() override;

  HCURSOR GetCursorByName(const std::string& cursor_name) const;
  void UpdateFlutterCursor(const std::string& cursor_name) const;
  void SetFlutterCursor(HCURSOR cursor) const;

  void RegisterMessageHandlers(WindowMessageRouter& router);
  void UnregisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

 private:
  void HandleMethodCall(const MethodCall<EncodableValue>& method_call,
                        std::unique_ptr<MethodResult<EncodableValue>> result);

  std::unique_ptr<MethodChannel<EncodableValue>> channel_;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  std::unordered_map<std::string, HCURSOR> custom_cursors_;

  FML_DISALLOW_COPY_AND_ASSIGN(CursorHandler);
};

// Creates a cursor from a rawBGRA buffer and hotspot/size info.
HCURSOR GetCursorFromBuffer(const std::vector<uint8_t>& buffer,
                            double hot_x,
                            double hot_y,
                            int width,
                            int height);

// Computes the AND mask bitmap from a color bitmap.
void GetMaskBitmaps(HBITMAP bitmap, HBITMAP& mask_bitmap);

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_CURSOR_HANDLER_H_
