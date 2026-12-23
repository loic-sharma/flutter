// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_CHANNEL_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_CHANNEL_HANDLER_H_

#include <cstdint>
#include <functional>
#include <map>
#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/basic_message_channel.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/windows/input/keyboard_key_handler.h"
#include "rapidjson/document.h"

namespace flutter {
namespace windows_embedder {

// A delegate of |KeyboardKeyHandler| that handles events by sending the
// raw information through the flutter/keyevent message channel.
class KeyboardKeyChannelHandler
    : public KeyboardKeyHandler::KeyboardKeyHandlerDelegate {
 public:
  explicit KeyboardKeyChannelHandler(flutter::BinaryMessenger* messenger);
  ~KeyboardKeyChannelHandler() override;

  // |KeyboardKeyHandler::KeyboardKeyHandlerDelegate|
  void KeyboardHook(int key,
                    int scancode,
                    int action,
                    char32_t character,
                    bool extended,
                    bool was_down,
                    std::function<void(bool)> callback) override;

  void SyncModifiersIfNeeded(int modifiers_state) override;

  std::map<uint64_t, uint64_t> GetPressedState() override;

 private:
  std::unique_ptr<flutter::BasicMessageChannel<rapidjson::Document>> channel_;

  FML_DISALLOW_COPY_AND_ASSIGN(KeyboardKeyChannelHandler);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_CHANNEL_HANDLER_H_
