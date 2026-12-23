// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_HANDLER_H_

#include <windows.h>

#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_channel.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/input/keyboard_handler_base.h"

namespace flutter {
namespace windows_embedder {

// Handles key events by fanning them out to registered delegates
// (KeyboardKeyEmbedderHandler first, then KeyboardKeyChannelHandler) and
// answering flutter/keyboard getKeyboardState queries.
class KeyboardKeyHandler : public KeyboardHandlerBase, public InternalPlugin {
 public:
  class KeyboardKeyHandlerDelegate {
   public:
    virtual void KeyboardHook(int key,
                              int scancode,
                              int action,
                              char32_t character,
                              bool extended,
                              bool was_down,
                              KeyEventCallback callback) = 0;

    virtual void SyncModifiersIfNeeded(int modifiers_state) = 0;

    virtual std::map<uint64_t, uint64_t> GetPressedState() = 0;

    virtual ~KeyboardKeyHandlerDelegate();
  };

  explicit KeyboardKeyHandler(flutter::BinaryMessenger* messenger);
  ~KeyboardKeyHandler() override;

  // Initializes the flutter/keyboard channel used to answer pressed state
  // queries.
  void InitKeyboardChannel();

  // Adds a delegate that handles events received by KeyboardHook.
  void AddDelegate(std::unique_ptr<KeyboardKeyHandlerDelegate> delegate);

  // KeyboardHandlerBase:
  void SyncModifiersIfNeeded(int modifiers_state) override;
  void KeyboardHook(int key,
                    int scancode,
                    int action,
                    char32_t character,
                    bool extended,
                    bool was_down,
                    KeyEventCallback callback) override;
  std::map<uint64_t, uint64_t> GetPressedState() override;

 private:
  struct PendingEvent {
    uint64_t sequence_id;
    size_t unreplied;
    bool any_handled;
    KeyEventCallback callback;
  };

  void ResolvePendingEvent(uint64_t sequence_id, bool handled);

  void HandleMethodCall(
      const flutter::MethodCall<EncodableValue>& method_call,
      std::unique_ptr<flutter::MethodResult<EncodableValue>> result);

  std::vector<std::unique_ptr<KeyboardKeyHandlerDelegate>> delegates_;
  std::deque<std::unique_ptr<PendingEvent>> pending_responds_;
  uint64_t last_sequence_id_;
  std::unique_ptr<flutter::MethodChannel<EncodableValue>> channel_;
  std::shared_ptr<bool> alive_flag_;

  FML_DISALLOW_COPY_AND_ASSIGN(KeyboardKeyHandler);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_HANDLER_H_
