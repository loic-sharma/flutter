// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_HANDLER_BASE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_HANDLER_BASE_H_

#include <cstdint>
#include <functional>
#include <map>

namespace flutter {
namespace windows_embedder {

// Interface for classes that handle keyboard input events.
class KeyboardHandlerBase {
 public:
  using KeyEventCallback = std::function<void(bool)>;

  virtual ~KeyboardHandlerBase() = default;

  // Hook into keyboard input.
  virtual void KeyboardHook(int key,
                            int scancode,
                            int action,
                            char32_t character,
                            bool extended,
                            bool was_down,
                            KeyEventCallback callback) = 0;

  // If needed, synthesize modifier key events by comparing the given modifiers
  // state to the known pressing state.
  virtual void SyncModifiersIfNeeded(int modifiers_state) = 0;

  // Returns the keyboard pressed state mapping physical keys to logical keys.
  virtual std::map<uint64_t, uint64_t> GetPressedState() = 0;
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_HANDLER_BASE_H_
