// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_EMBEDDER_HANDLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_EMBEDDER_HANDLER_H_

#include <windows.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/input/keyboard_key_handler.h"
// Include keyboard_key_handler.h (which pulls in flutter_export.h) before
// embedder.h so FLUTTER_EXPORT is not redefined.
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {

// Encode a 32-bit unicode code point into a UTF-8 byte array.
//
// See https://en.wikipedia.org/wiki/UTF-8#Encoding for the algorithm.
std::string ConvertChar32ToUtf8(char32_t ch);

// A delegate of |KeyboardKeyHandler| that handles events by sending
// converted |FlutterKeyEvent|s through the embedder API.
//
// Lives in |namespace flutter| so generated ../windows/flutter_key_map.g.cc
// defines its static key maps directly without ODR issues.
class KeyboardKeyEmbedderHandler
    : public windows_embedder::KeyboardKeyHandler::KeyboardKeyHandlerDelegate {
 public:
  using SendEventHandler =
      std::function<void(const FlutterKeyEvent& /* event */,
                         FlutterKeyEventCallback /* callback */,
                         void* /* user_data */)>;
  using GetKeyStateHandler = std::function<SHORT(int /* nVirtKey */)>;
  using MapVirtualKeyToScanCode =
      std::function<SHORT(UINT /* nVirtKey */, bool /* extended */)>;

  explicit KeyboardKeyEmbedderHandler(SendEventHandler send_event,
                                      GetKeyStateHandler get_key_state,
                                      MapVirtualKeyToScanCode map_vk_to_scan);

  ~KeyboardKeyEmbedderHandler() override;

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
  struct PendingResponse {
    std::function<void(bool, uint64_t)> callback;
    uint64_t response_id;
  };

  struct CriticalKey {
    uint64_t physical_key;
    uint64_t logical_key;
    bool check_pressed;
    bool check_toggled;
    bool toggled_on;
  };

  void KeyboardHookImpl(int key,
                        int scancode,
                        int action,
                        char32_t character,
                        bool extended,
                        bool was_down,
                        std::function<void(bool)> callback);

  void InitCriticalKeys(MapVirtualKeyToScanCode map_virtual_key_to_scan_code);
  void UpdateLastSeenCriticalKey(int virtual_key,
                                 uint64_t physical_key,
                                 uint64_t logical_key);
  void SynchronizeCriticalToggledStates(int event_virtual_key,
                                        bool is_event_down,
                                        bool* event_key_can_be_repeat);
  void SynchronizeCriticalPressedStates(int event_virtual_key,
                                        uint64_t event_physical_key,
                                        bool is_event_down,
                                        bool event_key_can_be_repeat);

  void SendEvent(const FlutterKeyEvent& event,
                 FlutterKeyEventCallback callback,
                 void* user_data);

  void SendSynthesizeDownEvent(uint64_t physical, uint64_t logical);
  void SendSynthesizeUpEvent(uint64_t physical, uint64_t logical);
  void SynthesizeIfNeeded(uint64_t physical_left,
                          uint64_t physical_right,
                          uint64_t logical_left,
                          bool is_pressed);

  SendEventHandler perform_send_event_;
  GetKeyStateHandler get_key_state_;

  std::map<uint64_t, uint64_t> pressingRecords_;
  std::map<uint64_t, std::unique_ptr<PendingResponse>> pending_responses_;
  uint64_t response_id_;
  bool sent_any_events_ = false;

  std::map<UINT, CriticalKey> critical_keys_;

  static uint64_t GetPhysicalKey(int scancode, bool extended);
  static uint64_t GetLogicalKey(int key, bool extended, int scancode);
  static void HandleResponse(bool handled, void* user_data);
  static void ConvertUtf32ToUtf8_(char* out, char32_t ch);
  static FlutterKeyEvent SynthesizeSimpleEvent(FlutterKeyEventType type,
                                               uint64_t physical,
                                               uint64_t logical,
                                               const char* character);
  static uint64_t ApplyPlaneToId(uint64_t id, uint64_t plane);

  // Static key map tables populated by ../windows/flutter_key_map.g.cc.
  static std::map<uint64_t, uint64_t> windowsToPhysicalMap_;
  static std::map<uint64_t, uint64_t> windowsToLogicalMap_;
  static std::map<uint64_t, uint64_t> scanCodeToLogicalMap_;

  static const uint64_t valueMask;
  static const uint64_t unicodePlane;
  static const uint64_t windowsPlane;

  FML_DISALLOW_COPY_AND_ASSIGN(KeyboardKeyEmbedderHandler);
};

namespace windows_embedder {
using flutter::ConvertChar32ToUtf8;
using flutter::KeyboardKeyEmbedderHandler;
}  // namespace windows_embedder

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_KEYBOARD_KEY_EMBEDDER_HANDLER_H_
