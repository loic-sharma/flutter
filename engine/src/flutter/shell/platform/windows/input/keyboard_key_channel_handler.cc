// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_key_channel_handler.h"

#include <windows.h>

#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/common/json_message_codec.h"
#include "flutter/shell/platform/windows/input/keyboard_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kChannelName[] = "flutter/keyevent";

constexpr char kKeyCodeKey[] = "keyCode";
constexpr char kScanCodeKey[] = "scanCode";
constexpr char kCharacterCodePointKey[] = "characterCodePoint";
constexpr char kModifiersKey[] = "modifiers";
constexpr char kKeyMapKey[] = "keymap";
constexpr char kTypeKey[] = "type";
constexpr char kHandledKey[] = "handled";

constexpr char kWindowsKeyMap[] = "windows";
constexpr char kKeyUp[] = "keyup";
constexpr char kKeyDown[] = "keydown";

// Chromium extended-scancode bit.
constexpr int kScancodeExtended = 0xe000;

// Modifiers matching RawKeyEventDataWindows in the Flutter framework.
constexpr int kShift = 1 << 0;
constexpr int kShiftLeft = 1 << 1;
constexpr int kShiftRight = 1 << 2;
constexpr int kControl = 1 << 3;
constexpr int kControlLeft = 1 << 4;
constexpr int kControlRight = 1 << 5;
constexpr int kAlt = 1 << 6;
constexpr int kAltLeft = 1 << 7;
constexpr int kAltRight = 1 << 8;
constexpr int kWinLeft = 1 << 9;
constexpr int kWinRight = 1 << 10;
constexpr int kCapsLock = 1 << 11;
constexpr int kNumLock = 1 << 12;
constexpr int kScrollLock = 1 << 13;

int GetModsForKeyState() {
  int mods = 0;

  if (::GetKeyState(VK_SHIFT) < 0) {
    mods |= kShift;
  }
  if (::GetKeyState(VK_LSHIFT) < 0) {
    mods |= kShiftLeft;
  }
  if (::GetKeyState(VK_RSHIFT) < 0) {
    mods |= kShiftRight;
  }
  if (::GetKeyState(VK_CONTROL) < 0) {
    mods |= kControl;
  }
  if (::GetKeyState(VK_LCONTROL) < 0) {
    mods |= kControlLeft;
  }
  if (::GetKeyState(VK_RCONTROL) < 0) {
    mods |= kControlRight;
  }
  if (::GetKeyState(VK_MENU) < 0) {
    mods |= kAlt;
  }
  if (::GetKeyState(VK_LMENU) < 0) {
    mods |= kAltLeft;
  }
  if (::GetKeyState(VK_RMENU) < 0) {
    mods |= kAltRight;
  }
  if (::GetKeyState(VK_LWIN) < 0) {
    mods |= kWinLeft;
  }
  if (::GetKeyState(VK_RWIN) < 0) {
    mods |= kWinRight;
  }
  if (::GetKeyState(VK_CAPITAL) < 0) {
    mods |= kCapsLock;
  }
  if (::GetKeyState(VK_NUMLOCK) < 0) {
    mods |= kNumLock;
  }
  if (::GetKeyState(VK_SCROLL) < 0) {
    mods |= kScrollLock;
  }
  return mods;
}

}  // namespace

KeyboardKeyChannelHandler::KeyboardKeyChannelHandler(
    flutter::BinaryMessenger* messenger)
    : channel_(
          std::make_unique<flutter::BasicMessageChannel<rapidjson::Document>>(
              messenger,
              kChannelName,
              &flutter::JsonMessageCodec::GetInstance())) {}

KeyboardKeyChannelHandler::~KeyboardKeyChannelHandler() = default;

void KeyboardKeyChannelHandler::SyncModifiersIfNeeded(int modifiers_state) {
  // Handled exclusively by KeyboardKeyEmbedderHandler.
}

std::map<uint64_t, uint64_t> KeyboardKeyChannelHandler::GetPressedState() {
  // Handled exclusively by KeyboardKeyEmbedderHandler.
  return {};
}

void KeyboardKeyChannelHandler::KeyboardHook(
    int key,
    int scancode,
    int action,
    char32_t character,
    bool extended,
    bool was_down,
    std::function<void(bool)> callback) {
  rapidjson::Document event(rapidjson::kObjectType);
  auto& allocator = event.GetAllocator();
  event.AddMember(kKeyCodeKey, key, allocator);
  event.AddMember(kScanCodeKey, scancode | (extended ? kScancodeExtended : 0),
                  allocator);
  event.AddMember(kCharacterCodePointKey, UndeadChar(character), allocator);
  event.AddMember(kKeyMapKey, kWindowsKeyMap, allocator);
  event.AddMember(kModifiersKey, GetModsForKeyState(), allocator);

  switch (action) {
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN:
      event.AddMember(kTypeKey, kKeyDown, allocator);
      break;
    case WM_SYSKEYUP:
    case WM_KEYUP:
      event.AddMember(kTypeKey, kKeyUp, allocator);
      break;
    default:
      FML_LOG(WARNING) << "Unknown key event action: " << action;
      callback(false);
      return;
  }
  channel_->Send(event, [callback = std::move(callback)](const uint8_t* reply,
                                                         size_t reply_size) {
    auto decoded = flutter::JsonMessageCodec::GetInstance().DecodeMessage(
        reply, reply_size);
    bool handled = false;
    if (decoded && decoded->IsObject() && decoded->HasMember(kHandledKey) &&
        (*decoded)[kHandledKey].IsBool()) {
      handled = (*decoded)[kHandledKey].GetBool();
    }
    callback(handled);
  });
}

}  // namespace windows_embedder
}  // namespace flutter
