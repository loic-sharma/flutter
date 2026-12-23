// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/cursor_handler.h"

#include <windows.h>

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"

static constexpr char kChannelName[] = "flutter/mousecursor";

static constexpr char kActivateSystemCursorMethod[] = "activateSystemCursor";
static constexpr char kKindKey[] = "kind";

// This method allows creating a custom cursor with rawBGRA buffer, returns a
// string to identify the cursor.
static constexpr char kCreateCustomCursorMethod[] =
    "createCustomCursor/windows";
// A string, the custom cursor's name.
static constexpr char kCustomCursorNameKey[] = "name";
// A list of bytes, the custom cursor's rawBGRA buffer.
static constexpr char kCustomCursorBufferKey[] = "buffer";
// A double, the x coordinate of the custom cursor's hotspot, starting from
// left.
static constexpr char kCustomCursorHotXKey[] = "hotX";
// A double, the y coordinate of the custom cursor's hotspot, starting from top.
static constexpr char kCustomCursorHotYKey[] = "hotY";
// An int value for the width of the custom cursor.
static constexpr char kCustomCursorWidthKey[] = "width";
// An int value for the height of the custom cursor.
static constexpr char kCustomCursorHeightKey[] = "height";

// This method also has an argument `kCustomCursorNameKey` for the name
// of the cursor to activate.
static constexpr char kSetCustomCursorMethod[] = "setCustomCursor/windows";

// This method also has an argument `kCustomCursorNameKey` for the name
// of the cursor to delete.
static constexpr char kDeleteCustomCursorMethod[] =
    "deleteCustomCursor/windows";

// Error codes used for responses.
static constexpr char kCursorError[] = "Cursor error";

namespace flutter {

namespace {

template <typename T>
const T* GetMapValue(const EncodableMap& map, const char* key) {
  auto iter = map.find(EncodableValue(std::string(key)));
  if (iter == map.end()) {
    return nullptr;
  }
  return std::get_if<T>(&iter->second);
}

const EncodableMap* GetMapArguments(
    const MethodCall<EncodableValue>& method_call) {
  if (!method_call.arguments()) {
    return nullptr;
  }
  return std::get_if<EncodableMap>(method_call.arguments());
}

}  // namespace

CursorHandler::CursorHandler(BinaryMessenger* messenger,
                             FlutterWindowsEngine* engine)
    : channel_(std::make_unique<MethodChannel<EncodableValue>>(
          messenger,
          kChannelName,
          &StandardMethodCodec::GetInstance())),
      engine_(engine) {
  channel_->SetMethodCallHandler(
      [this](const MethodCall<EncodableValue>& call,
             std::unique_ptr<MethodResult<EncodableValue>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

CursorHandler::~CursorHandler() {
  for (const auto& [name, cursor] : custom_cursors_) {
    ::DestroyCursor(cursor);
  }
  custom_cursors_.clear();
}

void CursorHandler::HandleMethodCall(
    const MethodCall<EncodableValue>& method_call,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  const std::string& method = method_call.method_name();
  if (method.compare(kActivateSystemCursorMethod) == 0) {
    const auto* arguments = GetMapArguments(method_call);
    if (!arguments) {
      result->Error("Argument error",
                    "Missing argument while trying to activate system cursor");
      return;
    }
    const auto* kind = GetMapValue<std::string>(*arguments, kKindKey);
    if (!kind) {
      result->Error("Argument error",
                    "Missing argument while trying to activate system cursor");
      return;
    }
    engine_->UpdateFlutterCursor(*kind);
    result->Success();
  } else if (method.compare(kCreateCustomCursorMethod) == 0) {
    const auto* arguments = GetMapArguments(method_call);
    if (!arguments) {
      result->Error(
          "Argument error",
          "Missing arguments while trying to customize system cursor");
      return;
    }
    const auto* name =
        GetMapValue<std::string>(*arguments, kCustomCursorNameKey);
    if (!name) {
      result->Error(
          "Argument error",
          "Missing argument name while trying to customize system cursor");
      return;
    }
    const auto* buffer =
        GetMapValue<std::vector<uint8_t>>(*arguments, kCustomCursorBufferKey);
    if (!buffer) {
      result->Error(
          "Argument error",
          "Missing argument buffer while trying to customize system cursor");
      return;
    }
    const auto* width = GetMapValue<int32_t>(*arguments, kCustomCursorWidthKey);
    if (!width) {
      result->Error(
          "Argument error",
          "Missing argument width while trying to customize system cursor");
      return;
    }
    const auto* height =
        GetMapValue<int32_t>(*arguments, kCustomCursorHeightKey);
    if (!height) {
      result->Error(
          "Argument error",
          "Missing argument height while trying to customize system cursor");
      return;
    }
    const auto* hot_x = GetMapValue<double>(*arguments, kCustomCursorHotXKey);
    if (!hot_x) {
      result->Error(
          "Argument error",
          "Missing argument hotX while trying to customize system cursor");
      return;
    }
    const auto* hot_y = GetMapValue<double>(*arguments, kCustomCursorHotYKey);
    if (!hot_y) {
      result->Error(
          "Argument error",
          "Missing argument hotY while trying to customize system cursor");
      return;
    }
    HCURSOR cursor =
        GetCursorFromBuffer(*buffer, *hot_x, *hot_y, *width, *height);
    if (cursor == nullptr) {
      result->Error("Argument error",
                    "Argument must contains a valid rawBGRA bitmap");
      return;
    }
    // Replace any existing cursor under the same name without leaking it.
    auto existing = custom_cursors_.find(*name);
    if (existing != custom_cursors_.end()) {
      ::DestroyCursor(existing->second);
      existing->second = cursor;
    } else {
      custom_cursors_.emplace(*name, cursor);
    }
    result->Success(flutter::EncodableValue(*name));
  } else if (method.compare(kSetCustomCursorMethod) == 0) {
    const auto* arguments = GetMapArguments(method_call);
    if (!arguments) {
      result->Error("Argument error",
                    "Missing argument key while trying to set a custom cursor");
      return;
    }
    const auto* name =
        GetMapValue<std::string>(*arguments, kCustomCursorNameKey);
    if (!name) {
      result->Error("Argument error",
                    "Missing argument key while trying to set a custom cursor");
      return;
    }
    auto it = custom_cursors_.find(*name);
    if (it == custom_cursors_.end()) {
      result->Error(
          "Argument error",
          "The custom cursor identified by the argument key cannot be found");
      return;
    }
    engine_->SetFlutterCursor(it->second);
    result->Success();
  } else if (method.compare(kDeleteCustomCursorMethod) == 0) {
    const auto* arguments = GetMapArguments(method_call);
    if (!arguments) {
      result->Error(
          "Argument error",
          "Missing argument key while trying to delete a custom cursor");
      return;
    }
    const auto* name =
        GetMapValue<std::string>(*arguments, kCustomCursorNameKey);
    if (!name) {
      result->Error(
          "Argument error",
          "Missing argument key while trying to delete a custom cursor");
      return;
    }
    auto it = custom_cursors_.find(*name);
    // If the specified cursor name is not found, the deletion is a noop and
    // returns success.
    if (it != custom_cursors_.end()) {
      ::DestroyCursor(it->second);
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
  constexpr size_t kBytesPerPixel = 4;
  if (width <= 0 || height <= 0 || !std::isfinite(hot_x) ||
      !std::isfinite(hot_y)) {
    return nullptr;
  }
  const size_t width_sz = static_cast<size_t>(width);
  const size_t height_sz = static_cast<size_t>(height);
  if (width_sz > static_cast<size_t>(INT_MAX) / kBytesPerPixel) {
    return nullptr;
  }
  const size_t bytes_per_line = width_sz * kBytesPerPixel;
  if (height_sz > static_cast<size_t>(UINT32_MAX) / bytes_per_line) {
    return nullptr;
  }
  const size_t required_size = bytes_per_line * height_sz;
  if (buffer.size() < required_size) {
    return nullptr;
  }

  HDC display_dc = GetDC(NULL);
  if (!display_dc) {
    return nullptr;
  }
  // Flutter should returns rawBGRA, which has 8bits * 4channels.
  BITMAPINFO bmi;
  memset(&bmi, 0, sizeof(bmi));
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = width;
  bmi.bmiHeader.biHeight = -height;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  bmi.bmiHeader.biSizeImage = static_cast<DWORD>(required_size);
  // Create the pixmap DIB section
  uint8_t* pixels = nullptr;
  HBITMAP bitmap =
      CreateDIBSection(display_dc, &bmi, DIB_RGB_COLORS, (void**)&pixels, 0, 0);
  ReleaseDC(NULL, display_dc);
  if (!bitmap || !pixels) {
    if (bitmap) {
      DeleteObject(bitmap);
    }
    return nullptr;
  }
  for (size_t y = 0; y < height_sz; ++y) {
    memcpy(pixels + y * bytes_per_line, &buffer[bytes_per_line * y],
           bytes_per_line);
  }
  HBITMAP mask = nullptr;
  GetMaskBitmaps(bitmap, mask);
  if (!mask) {
    DeleteObject(bitmap);
    return nullptr;
  }
  ICONINFO icon_info;
  icon_info.fIcon = 0;
  icon_info.xHotspot = hot_x < 0.0 ? 0 : static_cast<DWORD>(hot_x);
  icon_info.yHotspot = hot_y < 0.0 ? 0 : static_cast<DWORD>(hot_y);
  icon_info.hbmMask = mask;
  icon_info.hbmColor = bitmap;
  HCURSOR cursor = CreateIconIndirect(&icon_info);
  DeleteObject(mask);
  DeleteObject(bitmap);
  return cursor;
}

void GetMaskBitmaps(HBITMAP bitmap, HBITMAP& mask_bitmap) {
  mask_bitmap = nullptr;
  HDC h_dc = ::GetDC(NULL);
  if (!h_dc) {
    return;
  }
  HDC h_main_dc = ::CreateCompatibleDC(h_dc);
  HDC h_and_mask_dc = ::CreateCompatibleDC(h_dc);
  if (!h_main_dc || !h_and_mask_dc) {
    if (h_and_mask_dc) {
      ::DeleteDC(h_and_mask_dc);
    }
    if (h_main_dc) {
      ::DeleteDC(h_main_dc);
    }
    ::ReleaseDC(NULL, h_dc);
    return;
  }

  // Get the dimensions of the source bitmap
  BITMAP bm{};
  if (::GetObject(bitmap, sizeof(BITMAP), &bm) == 0) {
    ::DeleteDC(h_and_mask_dc);
    ::DeleteDC(h_main_dc);
    ::ReleaseDC(NULL, h_dc);
    return;
  }
  mask_bitmap = ::CreateCompatibleBitmap(h_dc, bm.bmWidth, bm.bmHeight);
  if (!mask_bitmap) {
    ::DeleteDC(h_and_mask_dc);
    ::DeleteDC(h_main_dc);
    ::ReleaseDC(NULL, h_dc);
    return;
  }

  // Select the bitmaps to DC
  HBITMAP h_old_main_bitmap = (HBITMAP)::SelectObject(h_main_dc, bitmap);
  HBITMAP h_old_and_mask_bitmap =
      (HBITMAP)::SelectObject(h_and_mask_dc, mask_bitmap);

  // Scan each pixel of the souce bitmap and create the masks
  COLORREF main_bit_pixel;
  for (int x = 0; x < bm.bmWidth; ++x) {
    for (int y = 0; y < bm.bmHeight; ++y) {
      main_bit_pixel = ::GetPixel(h_main_dc, x, y);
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

  ::ReleaseDC(NULL, h_dc);
}

}  // namespace flutter
