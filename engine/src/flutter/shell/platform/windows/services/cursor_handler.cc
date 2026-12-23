// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/cursor_handler.h"

#include <cstring>
#include <map>
#include <utility>

#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kChannelName[] = "flutter/mousecursor";

constexpr char kActivateSystemCursorMethod[] = "activateSystemCursor";
constexpr char kKindKey[] = "kind";

constexpr char kCreateCustomCursorMethod[] = "createCustomCursor/windows";
constexpr char kCustomCursorNameKey[] = "name";
constexpr char kCustomCursorBufferKey[] = "buffer";
constexpr char kCustomCursorHotXKey[] = "hotX";
constexpr char kCustomCursorHotYKey[] = "hotY";
constexpr char kCustomCursorWidthKey[] = "width";
constexpr char kCustomCursorHeightKey[] = "height";

constexpr char kSetCustomCursorMethod[] = "setCustomCursor/windows";
constexpr char kDeleteCustomCursorMethod[] = "deleteCustomCursor/windows";

}  // namespace

CursorHandler::CursorHandler(
    BinaryMessenger* messenger,
    std::shared_ptr<WindowsProcTable> windows_proc_table)
    : channel_(std::make_unique<MethodChannel<EncodableValue>>(
          messenger,
          kChannelName,
          &StandardMethodCodec::GetInstance())),
      windows_proc_table_(std::move(windows_proc_table)) {
  if (!windows_proc_table_) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }
  channel_->SetMethodCallHandler(
      [this](const MethodCall<EncodableValue>& call,
             std::unique_ptr<MethodResult<EncodableValue>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

CursorHandler::~CursorHandler() {
  for (const auto& [name, cursor] : custom_cursors_) {
    if (cursor) {
      ::DestroyCursor(cursor);
    }
  }
  custom_cursors_.clear();
}

HCURSOR CursorHandler::GetCursorByName(const std::string& cursor_name) const {
  static auto* cursors = new std::map<std::string, const wchar_t*>{
      {"allScroll", IDC_SIZEALL},
      {"basic", IDC_ARROW},
      {"click", IDC_HAND},
      {"forbidden", IDC_NO},
      {"help", IDC_HELP},
      {"move", IDC_SIZEALL},
      {"none", nullptr},
      {"noDrop", IDC_NO},
      {"precise", IDC_CROSS},
      {"progress", IDC_APPSTARTING},
      {"text", IDC_IBEAM},
      {"resizeColumn", IDC_SIZEWE},
      {"resizeDown", IDC_SIZENS},
      {"resizeDownLeft", IDC_SIZENESW},
      {"resizeDownRight", IDC_SIZENWSE},
      {"resizeLeft", IDC_SIZEWE},
      {"resizeLeftRight", IDC_SIZEWE},
      {"resizeRight", IDC_SIZEWE},
      {"resizeRow", IDC_SIZENS},
      {"resizeUp", IDC_SIZENS},
      {"resizeUpDown", IDC_SIZENS},
      {"resizeUpLeft", IDC_SIZENWSE},
      {"resizeUpRight", IDC_SIZENESW},
      {"resizeUpLeftDownRight", IDC_SIZENWSE},
      {"resizeUpRightDownLeft", IDC_SIZENESW},
      {"wait", IDC_WAIT},
  };
  const wchar_t* idc_name = IDC_ARROW;
  auto it = cursors->find(cursor_name);
  if (it != cursors->end()) {
    idc_name = it->second;
  }
  return windows_proc_table_->LoadCursor(nullptr, idc_name);
}

void CursorHandler::UpdateFlutterCursor(const std::string& cursor_name) const {
  SetFlutterCursor(GetCursorByName(cursor_name));
}

void CursorHandler::SetFlutterCursor(HCURSOR cursor) const {
  windows_proc_table_->SetCursor(cursor);
}

void CursorHandler::RegisterMessageHandlers(WindowMessageRouter& router) {
  router.RegisterHandler(WM_SETCURSOR, this);
}

void CursorHandler::UnregisterMessageHandlers(WindowMessageRouter& router) {
  router.UnregisterHandler(this);
}

std::optional<LRESULT> CursorHandler::HandleWindowMessage(HWND hwnd,
                                                          UINT message,
                                                          WPARAM wparam,
                                                          LPARAM lparam) {
  if (message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT) {
    // Halt further processing to prevent DefWindowProc from setting the
    // cursor back to the registered class cursor.
    return TRUE;
  }
  return std::nullopt;
}

void CursorHandler::HandleMethodCall(
    const MethodCall<EncodableValue>& method_call,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  const std::string& method = method_call.method_name();
  if (method.compare(kActivateSystemCursorMethod) == 0) {
    if (!method_call.arguments() ||
        !std::holds_alternative<EncodableMap>(*method_call.arguments())) {
      result->Error(
          "Argument error",
          "Missing or invalid arguments map for activateSystemCursor");
      return;
    }
    const auto& arguments = std::get<EncodableMap>(*method_call.arguments());
    auto kind_iter = arguments.find(EncodableValue(std::string(kKindKey)));
    if (kind_iter == arguments.end()) {
      result->Error("Argument error",
                    "Missing argument while trying to activate system cursor");
      return;
    }
    const auto* kind = std::get_if<std::string>(&kind_iter->second);
    if (!kind) {
      result->Error(
          "Argument error",
          "Invalid argument kind while trying to activate system cursor");
      return;
    }
    UpdateFlutterCursor(*kind);
    result->Success();
  } else if (method.compare(kCreateCustomCursorMethod) == 0) {
    if (!method_call.arguments() ||
        !std::holds_alternative<EncodableMap>(*method_call.arguments())) {
      result->Error(
          "Argument error",
          "Missing or invalid arguments map for createCustomCursor/windows");
      return;
    }
    const auto& arguments = std::get<EncodableMap>(*method_call.arguments());
    auto name_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorNameKey)));
    if (name_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument name while trying to customize system cursor");
      return;
    }
    const auto* name = std::get_if<std::string>(&name_iter->second);
    if (!name) {
      result->Error(
          "Argument error",
          "Invalid argument name while trying to customize system cursor");
      return;
    }
    auto buffer_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorBufferKey)));
    if (buffer_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument buffer while trying to customize system cursor");
      return;
    }
    const auto* buffer =
        std::get_if<std::vector<uint8_t>>(&buffer_iter->second);
    if (!buffer) {
      result->Error(
          "Argument error",
          "Invalid argument buffer while trying to customize system cursor");
      return;
    }
    auto width_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorWidthKey)));
    if (width_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument width while trying to customize system cursor");
      return;
    }
    const auto* width = std::get_if<int>(&width_iter->second);
    if (!width) {
      result->Error(
          "Argument error",
          "Invalid argument width while trying to customize system cursor");
      return;
    }
    auto height_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorHeightKey)));
    if (height_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument height while trying to customize system cursor");
      return;
    }
    const auto* height = std::get_if<int>(&height_iter->second);
    if (!height) {
      result->Error(
          "Argument error",
          "Invalid argument height while trying to customize system cursor");
      return;
    }
    auto hot_x_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorHotXKey)));
    if (hot_x_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument hotX while trying to customize system cursor");
      return;
    }
    const auto* hot_x = std::get_if<double>(&hot_x_iter->second);
    if (!hot_x) {
      result->Error(
          "Argument error",
          "Invalid argument hotX while trying to customize system cursor");
      return;
    }
    auto hot_y_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorHotYKey)));
    if (hot_y_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument hotY while trying to customize system cursor");
      return;
    }
    const auto* hot_y = std::get_if<double>(&hot_y_iter->second);
    if (!hot_y) {
      result->Error(
          "Argument error",
          "Invalid argument hotY while trying to customize system cursor");
      return;
    }
    HCURSOR cursor =
        GetCursorFromBuffer(*buffer, *hot_x, *hot_y, *width, *height);
    if (cursor == nullptr) {
      result->Error("Argument error",
                    "Argument must contains a valid rawBGRA bitmap");
      return;
    }
    auto existing = custom_cursors_.find(*name);
    if (existing != custom_cursors_.end()) {
      if (existing->second) {
        ::DestroyCursor(existing->second);
      }
      existing->second = cursor;
    } else {
      custom_cursors_.emplace(*name, cursor);
    }
    result->Success(EncodableValue(*name));
  } else if (method.compare(kSetCustomCursorMethod) == 0) {
    if (!method_call.arguments() ||
        !std::holds_alternative<EncodableMap>(*method_call.arguments())) {
      result->Error(
          "Argument error",
          "Missing or invalid arguments map for setCustomCursor/windows");
      return;
    }
    const auto& arguments = std::get<EncodableMap>(*method_call.arguments());
    auto name_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorNameKey)));
    if (name_iter == arguments.end()) {
      result->Error("Argument error",
                    "Missing argument key while trying to set a custom cursor");
      return;
    }
    const auto* name = std::get_if<std::string>(&name_iter->second);
    if (!name) {
      result->Error("Argument error",
                    "Invalid argument key while trying to set a custom cursor");
      return;
    }
    auto it = custom_cursors_.find(*name);
    if (it == custom_cursors_.end()) {
      result->Error(
          "Argument error",
          "The custom cursor identified by the argument key cannot be found");
      return;
    }
    SetFlutterCursor(it->second);
    result->Success();
  } else if (method.compare(kDeleteCustomCursorMethod) == 0) {
    if (!method_call.arguments() ||
        !std::holds_alternative<EncodableMap>(*method_call.arguments())) {
      result->Error(
          "Argument error",
          "Missing or invalid arguments map for deleteCustomCursor/windows");
      return;
    }
    const auto& arguments = std::get<EncodableMap>(*method_call.arguments());
    auto name_iter =
        arguments.find(EncodableValue(std::string(kCustomCursorNameKey)));
    if (name_iter == arguments.end()) {
      result->Error(
          "Argument error",
          "Missing argument key while trying to delete a custom cursor");
      return;
    }
    const auto* name = std::get_if<std::string>(&name_iter->second);
    if (!name) {
      result->Error(
          "Argument error",
          "Invalid argument key while trying to delete a custom cursor");
      return;
    }
    auto it = custom_cursors_.find(*name);
    // If the specified cursor name is not found, the deletion is a noop and
    // returns success.
    if (it != custom_cursors_.end()) {
      if (it->second) {
        ::DestroyCursor(it->second);
      }
      custom_cursors_.erase(it);
    }
    result->Success();
  } else {
    result->NotImplemented();
  }
}

HCURSOR GetCursorFromBuffer(const std::vector<uint8_t>& buffer,
                            double hot_x,
                            double hot_y,
                            int width,
                            int height) {
  if (width <= 0 || height <= 0) {
    return nullptr;
  }
  const size_t expected_size =
      static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
  if (buffer.size() < expected_size) {
    return nullptr;
  }

  HCURSOR cursor = nullptr;
  HDC display_dc = ::GetDC(nullptr);
  // Flutter returns rawBGRA, which has 8 bits * 4 channels.
  BITMAPINFO bmi = {};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  bmi.bmiHeader.biSizeImage = static_cast<DWORD>(expected_size);
  // Create the pixmap DIB section.
  uint8_t* pixels = nullptr;
  HBITMAP bitmap =
      ::CreateDIBSection(display_dc, &bmi, DIB_RGB_COLORS,
                         reinterpret_cast<void**>(&pixels), nullptr, 0);
  ::ReleaseDC(nullptr, display_dc);
  if (!bitmap || !pixels) {
    if (bitmap) {
      ::DeleteObject(bitmap);
    }
    return nullptr;
  }
  const int bytes_per_line = width * 4;
  for (int y = 0; y < height; ++y) {
    std::memcpy(pixels + y * bytes_per_line, &buffer[bytes_per_line * y],
                bytes_per_line);
  }
  HBITMAP mask = nullptr;
  GetMaskBitmaps(bitmap, mask);
  ICONINFO icon_info = {};
  icon_info.fIcon = FALSE;
  icon_info.xHotspot = static_cast<DWORD>(hot_x);
  icon_info.yHotspot = static_cast<DWORD>(hot_y);
  icon_info.hbmMask = mask;
  icon_info.hbmColor = bitmap;
  cursor = ::CreateIconIndirect(&icon_info);
  ::DeleteObject(mask);
  ::DeleteObject(bitmap);
  return cursor;
}

void GetMaskBitmaps(HBITMAP bitmap, HBITMAP& mask_bitmap) {
  HDC h_dc = ::GetDC(nullptr);
  HDC h_main_dc = ::CreateCompatibleDC(h_dc);
  HDC h_and_mask_dc = ::CreateCompatibleDC(h_dc);

  // Get the dimensions of the source bitmap.
  BITMAP bm = {};
  ::GetObject(bitmap, sizeof(BITMAP), &bm);
  mask_bitmap = ::CreateCompatibleBitmap(h_dc, bm.bmWidth, bm.bmHeight);

  // Select the bitmaps to DC.
  HBITMAP h_old_main_bitmap =
      static_cast<HBITMAP>(::SelectObject(h_main_dc, bitmap));
  HBITMAP h_old_and_mask_bitmap =
      static_cast<HBITMAP>(::SelectObject(h_and_mask_dc, mask_bitmap));

  // Scan each pixel of the source bitmap and create the masks.
  for (int x = 0; x < bm.bmWidth; ++x) {
    for (int y = 0; y < bm.bmHeight; ++y) {
      COLORREF main_bit_pixel = ::GetPixel(h_main_dc, x, y);
      if (main_bit_pixel == RGB(0, 0, 0)) {
        ::SetPixel(h_and_mask_dc, x, y, RGB(255, 255, 255));
      } else {
        ::SetPixel(h_and_mask_dc, x, y, RGB(0, 0, 0));
      }
    }
  }
  ::SelectObject(h_main_dc, h_old_main_bitmap);
  ::SelectObject(h_and_mask_dc, h_old_and_mask_bitmap);

  ::DeleteDC(h_and_mask_dc);
  ::DeleteDC(h_main_dc);

  ::ReleaseDC(nullptr, h_dc);
}

}  // namespace windows_embedder
}  // namespace flutter
