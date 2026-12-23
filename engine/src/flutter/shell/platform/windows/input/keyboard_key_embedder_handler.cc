// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_key_embedder_handler.h"

#include <windows.h>

#include <chrono>
#include <cstring>
#include <string>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/input/keyboard_utils.h"

namespace flutter {

namespace {

constexpr size_t kCharacterCacheSize = 8;

constexpr SHORT kStateMaskToggled = 0x01;
constexpr SHORT kStateMaskPressed = 0x80;

const char* const kEmptyCharacter = "";

// Get some bits of the char, from the start'th bit from the right (excluded)
// to the end'th bit from the right (included).
//
// For example, GetBit(0x1234, 8, 4) => 0x3.
char GetBit(char32_t ch, size_t start, size_t end) {
  return static_cast<char>((ch >> end) & ((1 << (start - end)) - 1));
}

bool IsEasciiPrintable(int code_unit) {
  return (code_unit <= 0x7f && code_unit >= 0x20) ||
         (code_unit <= 0xff && code_unit >= 0x80);
}

// Converts upper letters to lower letters in ASCII and extended ASCII, and
// returns as-is otherwise.
//
// Independent of locale.
uint64_t ToLower(uint64_t n) {
  constexpr uint64_t lower_a = 0x61;
  constexpr uint64_t upper_a = 0x41;
  constexpr uint64_t upper_z = 0x5a;

  constexpr uint64_t lower_a_grave = 0xe0;
  constexpr uint64_t upper_a_grave = 0xc0;
  constexpr uint64_t upper_thorn = 0xde;
  constexpr uint64_t division = 0xf7;

  if (n >= upper_a && n <= upper_z) {
    return n - upper_a + lower_a;
  }

  if (n >= upper_a_grave && n <= upper_thorn && n != division) {
    return n - upper_a_grave + lower_a_grave;
  }

  return n;
}

// Transform scancodes sent by Windows to scancodes written in Chromium spec.
uint16_t NormalizeScancode(int windows_scan_code, bool extended) {
  return static_cast<uint16_t>((windows_scan_code & 0xff) |
                               (extended ? 0xe000 : 0));
}

}  // namespace

std::string ConvertChar32ToUtf8(char32_t ch) {
  std::string result;
  FML_DCHECK(ch <= 0x10FFFF) << "Character out of range";
  if (ch <= 0x007F) {
    result.push_back(static_cast<char>(ch));
  } else if (ch <= 0x07FF) {
    result.push_back(static_cast<char>(0b11000000 + GetBit(ch, 11, 6)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 6, 0)));
  } else if (ch <= 0xFFFF) {
    result.push_back(static_cast<char>(0b11100000 + GetBit(ch, 16, 12)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 12, 6)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 6, 0)));
  } else {
    result.push_back(static_cast<char>(0b11110000 + GetBit(ch, 21, 18)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 18, 12)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 12, 6)));
    result.push_back(static_cast<char>(0b10000000 + GetBit(ch, 6, 0)));
  }
  return result;
}

KeyboardKeyEmbedderHandler::KeyboardKeyEmbedderHandler(
    SendEventHandler send_event,
    GetKeyStateHandler get_key_state,
    MapVirtualKeyToScanCode map_virtual_key_to_scan_code)
    : perform_send_event_(std::move(send_event)),
      get_key_state_(std::move(get_key_state)),
      response_id_(1) {
  InitCriticalKeys(std::move(map_virtual_key_to_scan_code));
}

KeyboardKeyEmbedderHandler::~KeyboardKeyEmbedderHandler() = default;

uint64_t KeyboardKeyEmbedderHandler::ApplyPlaneToId(uint64_t id,
                                                    uint64_t plane) {
  return (id & valueMask) | plane;
}

uint64_t KeyboardKeyEmbedderHandler::GetPhysicalKey(int scancode,
                                                    bool extended) {
  const uint16_t chromium_scancode = NormalizeScancode(scancode, extended);
  auto result_it = windowsToPhysicalMap_.find(chromium_scancode);
  if (result_it != windowsToPhysicalMap_.end()) {
    return result_it->second;
  }
  return ApplyPlaneToId(scancode, windowsPlane);
}

uint64_t KeyboardKeyEmbedderHandler::GetLogicalKey(int key,
                                                   bool extended,
                                                   int scancode) {
  if (key == VK_PROCESSKEY) {
    return VK_PROCESSKEY;
  }

  // Normally logical keys should only be derived from key codes, but since some
  // key codes are either 0 or ambiguous (multiple keys using the same key
  // code), these keys are resolved by scan codes.
  auto numpad_iter =
      scanCodeToLogicalMap_.find(NormalizeScancode(scancode, extended));
  if (numpad_iter != scanCodeToLogicalMap_.cend()) {
    return numpad_iter->second;
  }

  // Check if the keyCode is one we know about and have a mapping for.
  auto logical_it = windowsToLogicalMap_.find(key);
  if (logical_it != windowsToLogicalMap_.cend()) {
    return logical_it->second;
  }

  // Upper case letters should be normalized into lower case letters.
  if (IsEasciiPrintable(key)) {
    return ApplyPlaneToId(ToLower(key), unicodePlane);
  }

  return ApplyPlaneToId(ToLower(key), windowsPlane);
}

void KeyboardKeyEmbedderHandler::KeyboardHookImpl(
    int key,
    int scancode,
    int action,
    char32_t character,
    bool extended,
    bool was_down,
    std::function<void(bool)> callback) {
  const uint64_t physical_key = GetPhysicalKey(scancode, extended);
  const uint64_t logical_key = GetLogicalKey(key, extended, scancode);
  FML_DCHECK(action == WM_KEYDOWN || action == WM_KEYUP ||
             action == WM_SYSKEYDOWN || action == WM_SYSKEYUP);

  auto last_logical_record_iter = pressingRecords_.find(physical_key);
  bool had_record = last_logical_record_iter != pressingRecords_.end();
  uint64_t last_logical_record =
      had_record ? last_logical_record_iter->second : 0;

  const bool is_event_down = action == WM_KEYDOWN || action == WM_SYSKEYDOWN;

  if (is_event_down && key == VK_PROCESSKEY && had_record && !was_down) {
    // A native modal loop can leave a key recorded as pressed. Release that
    // stale state before filtering the IME's fresh key-down.
    SendSynthesizeUpEvent(physical_key, last_logical_record);
    callback(true);
    return;
  }

  // Key events are formed in tap sequences: down, repeats, up. The logical key
  // stays consistent throughout a tap sequence.
  uint64_t sequence_logical_key =
      had_record ? last_logical_record : logical_key;

  if (sequence_logical_key == VK_PROCESSKEY) {
    // VK_PROCESSKEY means that the key press is used by an IME. These key
    // presses are considered handled and not sent to Flutter.
    callback(true);
    return;
  }

  bool event_key_can_be_repeat = true;
  UpdateLastSeenCriticalKey(key, physical_key, sequence_logical_key);
  SynchronizeCriticalToggledStates(key, is_event_down,
                                   &event_key_can_be_repeat);
  SynchronizeCriticalPressedStates(key, physical_key, is_event_down,
                                   event_key_can_be_repeat);

  // Reassess the last logical record in case pressingRecords_ was modified
  // by the above synchronization methods.
  last_logical_record_iter = pressingRecords_.find(physical_key);
  had_record = last_logical_record_iter != pressingRecords_.end();
  last_logical_record = had_record ? last_logical_record_iter->second : 0;

  FlutterKeyEventType type;
  character = windows_embedder::UndeadChar(character);
  char character_bytes[kCharacterCacheSize];
  uint64_t eventual_logical_record;
  uint64_t result_logical_key;

  if (is_event_down) {
    if (had_record && !was_down) {
      // Windows delivered a new down event without a matching up event (e.g.,
      // window lost focus before receiving key up). Synthesize an up event
      // before processing the incoming down.
      SendSynthesizeUpEvent(physical_key, last_logical_record);
      last_logical_record_iter = pressingRecords_.find(physical_key);
      had_record = last_logical_record_iter != pressingRecords_.end();
      last_logical_record = had_record ? last_logical_record_iter->second : 0;
    }

    if (had_record) {
      type = kFlutterKeyEventTypeRepeat;
      ConvertUtf32ToUtf8_(character_bytes, character);
      eventual_logical_record = last_logical_record;
      result_logical_key = last_logical_record;
    } else {
      type = kFlutterKeyEventTypeDown;
      ConvertUtf32ToUtf8_(character_bytes, character);
      eventual_logical_record = logical_key;
      result_logical_key = logical_key;
    }
  } else {
    if (last_logical_record == 0) {
      // The physical key has been released before. Ignore the abrupt up event.
      callback(true);
      return;
    } else {
      type = kFlutterKeyEventTypeUp;
      character_bytes[0] = '\0';
      eventual_logical_record = 0;
      result_logical_key = last_logical_record;
    }
  }

  if (eventual_logical_record != 0) {
    pressingRecords_[physical_key] = eventual_logical_record;
  } else {
    auto record_iter = pressingRecords_.find(physical_key);
    if (record_iter != pressingRecords_.end()) {
      pressingRecords_.erase(record_iter);
    } else {
      FML_DCHECK(false);
    }
  }

  FlutterKeyEvent key_data{
      .struct_size = sizeof(FlutterKeyEvent),
      .timestamp = static_cast<double>(
          std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::high_resolution_clock::now().time_since_epoch())
              .count()),
      .type = type,
      .physical = physical_key,
      .logical = result_logical_key,
      .character = character_bytes,
      .synthesized = false,
  };

  response_id_ += 1;
  uint64_t response_id = response_id_;
  PendingResponse pending{
      .callback =
          [this, callback = std::move(callback)](bool handled,
                                                 uint64_t pending_response_id) {
            auto found = pending_responses_.find(pending_response_id);
            if (found != pending_responses_.end()) {
              pending_responses_.erase(found);
            }
            callback(handled);
          },
      .response_id = response_id,
  };
  auto pending_ptr = std::make_unique<PendingResponse>(std::move(pending));
  pending_responses_[response_id] = std::move(pending_ptr);
  SendEvent(key_data, KeyboardKeyEmbedderHandler::HandleResponse,
            reinterpret_cast<void*>(pending_responses_[response_id].get()));

  // Post-event synchronization (e.g., if CapsLock down arrived while
  // GetKeyState says it is not pressed).
  SynchronizeCriticalPressedStates(key, physical_key, is_event_down,
                                   event_key_can_be_repeat);
}

void KeyboardKeyEmbedderHandler::KeyboardHook(
    int key,
    int scancode,
    int action,
    char32_t character,
    bool extended,
    bool was_down,
    std::function<void(bool)> callback) {
  sent_any_events_ = false;
  KeyboardHookImpl(key, scancode, action, character, extended, was_down,
                   std::move(callback));
  if (!sent_any_events_) {
    FlutterKeyEvent empty_event{
        .struct_size = sizeof(FlutterKeyEvent),
        .timestamp = static_cast<double>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now().time_since_epoch())
                .count()),
        .type = kFlutterKeyEventTypeDown,
        .physical = 0,
        .logical = 0,
        .character = kEmptyCharacter,
        .synthesized = false,
    };
    SendEvent(empty_event, nullptr, nullptr);
  }
}

std::map<uint64_t, uint64_t> KeyboardKeyEmbedderHandler::GetPressedState() {
  return pressingRecords_;
}

void KeyboardKeyEmbedderHandler::UpdateLastSeenCriticalKey(
    int virtual_key,
    uint64_t physical_key,
    uint64_t logical_key) {
  auto found = critical_keys_.find(virtual_key);
  if (found != critical_keys_.end()) {
    found->second.physical_key = physical_key;
    found->second.logical_key = logical_key;
  }
}

void KeyboardKeyEmbedderHandler::SynchronizeCriticalToggledStates(
    int event_virtual_key,
    bool is_event_down,
    bool* event_key_can_be_repeat) {
  if (!get_key_state_) {
    return;
  }
  for (auto& kv : critical_keys_) {
    UINT virtual_key = kv.first;
    CriticalKey& key_info = kv.second;
    if (key_info.physical_key == 0) {
      continue;
    }
    FML_DCHECK(key_info.logical_key != 0);

    if (key_info.check_toggled) {
      const bool target_is_pressed =
          pressingRecords_.find(key_info.physical_key) !=
          pressingRecords_.end();
      const bool true_toggled =
          (get_key_state_(virtual_key) & kStateMaskToggled) != 0;
      bool pre_event_toggled = true_toggled;
      if (static_cast<int>(virtual_key) == event_virtual_key &&
          !target_is_pressed && is_event_down) {
        pre_event_toggled = !pre_event_toggled;
      }
      if (key_info.toggled_on != pre_event_toggled) {
        if (target_is_pressed) {
          SendEvent(SynthesizeSimpleEvent(
                        kFlutterKeyEventTypeUp, key_info.physical_key,
                        key_info.logical_key, kEmptyCharacter),
                    nullptr, nullptr);
        }
        pressingRecords_[key_info.physical_key] = key_info.logical_key;
        SendEvent(SynthesizeSimpleEvent(kFlutterKeyEventTypeDown,
                                        key_info.physical_key,
                                        key_info.logical_key, kEmptyCharacter),
                  nullptr, nullptr);
        *event_key_can_be_repeat = false;
      }
      key_info.toggled_on = true_toggled;
    }
  }
}

void KeyboardKeyEmbedderHandler::SynchronizeCriticalPressedStates(
    int event_virtual_key,
    uint64_t event_physical_key,
    bool is_event_down,
    bool event_key_can_be_repeat) {
  if (!get_key_state_) {
    return;
  }
  for (auto& kv : critical_keys_) {
    UINT virtual_key = kv.first;
    CriticalKey& key_info = kv.second;
    if (key_info.physical_key == 0) {
      continue;
    }
    FML_DCHECK(key_info.logical_key != 0);
    if (key_info.check_pressed) {
      const bool true_pressed =
          (get_key_state_(virtual_key) & kStateMaskPressed) != 0;
      auto pressing_record_iter = pressingRecords_.find(key_info.physical_key);
      bool now_pressed = pressing_record_iter != pressingRecords_.end();
      bool pre_event_pressed = true_pressed;
      if (is_event_down) {
        if (static_cast<int>(virtual_key) == event_virtual_key) {
          if (event_key_can_be_repeat) {
            continue;
          } else {
            pre_event_pressed = false;
          }
        }
      } else {
        if (event_physical_key == key_info.physical_key) {
          continue;
        }
      }
      if (now_pressed != pre_event_pressed) {
        if (now_pressed) {
          pressingRecords_.erase(pressing_record_iter);
        } else {
          pressingRecords_[key_info.physical_key] = key_info.logical_key;
        }
        SendEvent(
            SynthesizeSimpleEvent(
                now_pressed ? kFlutterKeyEventTypeUp : kFlutterKeyEventTypeDown,
                key_info.physical_key, key_info.logical_key, kEmptyCharacter),
            nullptr, nullptr);
      }
    }
  }
}

void KeyboardKeyEmbedderHandler::SyncModifiersIfNeeded(int modifiers_state) {
  const uint64_t physical_shift_left =
      windowsToPhysicalMap_.at(windows_embedder::kScanCodeShiftLeft);
  const uint64_t physical_shift_right =
      windowsToPhysicalMap_.at(windows_embedder::kScanCodeShiftRight);
  const uint64_t logical_shift_left =
      windowsToLogicalMap_.at(windows_embedder::kKeyCodeShiftLeft);
  const uint64_t physical_control_left =
      windowsToPhysicalMap_.at(windows_embedder::kScanCodeControlLeft);
  const uint64_t physical_control_right =
      windowsToPhysicalMap_.at(windows_embedder::kScanCodeControlRight);
  const uint64_t logical_control_left =
      windowsToLogicalMap_.at(windows_embedder::kKeyCodeControlLeft);

  const bool shift_pressed = (modifiers_state & windows_embedder::kShift) != 0;
  SynthesizeIfNeeded(physical_shift_left, physical_shift_right,
                     logical_shift_left, shift_pressed);
  const bool control_pressed =
      (modifiers_state & windows_embedder::kControl) != 0;
  SynthesizeIfNeeded(physical_control_left, physical_control_right,
                     logical_control_left, control_pressed);
}

void KeyboardKeyEmbedderHandler::SynthesizeIfNeeded(uint64_t physical_left,
                                                    uint64_t physical_right,
                                                    uint64_t logical_left,
                                                    bool is_pressed) {
  auto pressing_record_iter_left = pressingRecords_.find(physical_left);
  bool left_pressed = pressing_record_iter_left != pressingRecords_.end();
  auto pressing_record_iter_right = pressingRecords_.find(physical_right);
  bool right_pressed = pressing_record_iter_right != pressingRecords_.end();
  bool already_pressed = left_pressed || right_pressed;
  bool synthesize_down = is_pressed && !already_pressed;
  bool synthesize_up = !is_pressed && already_pressed;

  if (synthesize_down) {
    SendSynthesizeDownEvent(physical_left, logical_left);
  }

  if (synthesize_up && left_pressed) {
    uint64_t known_logical = pressing_record_iter_left->second;
    SendSynthesizeUpEvent(physical_left, known_logical);
  }

  if (synthesize_up && right_pressed) {
    uint64_t known_logical = pressing_record_iter_right->second;
    SendSynthesizeUpEvent(physical_right, known_logical);
  }
}

void KeyboardKeyEmbedderHandler::SendSynthesizeDownEvent(uint64_t physical,
                                                         uint64_t logical) {
  SendEvent(
      SynthesizeSimpleEvent(kFlutterKeyEventTypeDown, physical, logical, ""),
      nullptr, nullptr);
  pressingRecords_[physical] = logical;
}

void KeyboardKeyEmbedderHandler::SendSynthesizeUpEvent(uint64_t physical,
                                                       uint64_t logical) {
  SendEvent(
      SynthesizeSimpleEvent(kFlutterKeyEventTypeUp, physical, logical, ""),
      nullptr, nullptr);
  pressingRecords_.erase(physical);
}

void KeyboardKeyEmbedderHandler::HandleResponse(bool handled, void* user_data) {
  PendingResponse* pending = reinterpret_cast<PendingResponse*>(user_data);
  auto callback = std::move(pending->callback);
  callback(handled, pending->response_id);
}

void KeyboardKeyEmbedderHandler::InitCriticalKeys(
    MapVirtualKeyToScanCode map_virtual_key_to_scan_code) {
  auto create_checked_key = [this, &map_virtual_key_to_scan_code](
                                UINT virtual_key, bool extended,
                                bool check_pressed,
                                bool check_toggled) -> CriticalKey {
    UINT scan_code = map_virtual_key_to_scan_code
                         ? map_virtual_key_to_scan_code(virtual_key, extended)
                         : 0;
    bool toggled_on = false;
    if (check_toggled && get_key_state_) {
      toggled_on = (get_key_state_(virtual_key) & kStateMaskToggled) != 0;
    }
    return CriticalKey{
        .physical_key = GetPhysicalKey(scan_code, extended),
        .logical_key = GetLogicalKey(virtual_key, extended, scan_code),
        .check_pressed = check_pressed || check_toggled,
        .check_toggled = check_toggled,
        .toggled_on = toggled_on,
    };
  };

  critical_keys_.emplace(VK_LSHIFT,
                         create_checked_key(VK_LSHIFT, false, true, false));
  critical_keys_.emplace(VK_RSHIFT,
                         create_checked_key(VK_RSHIFT, false, true, false));
  critical_keys_.emplace(VK_LCONTROL,
                         create_checked_key(VK_LCONTROL, false, true, false));
  critical_keys_.emplace(VK_RCONTROL,
                         create_checked_key(VK_RCONTROL, true, true, false));
  critical_keys_.emplace(VK_LMENU,
                         create_checked_key(VK_LMENU, false, true, false));
  critical_keys_.emplace(VK_RMENU,
                         create_checked_key(VK_RMENU, true, true, false));
  critical_keys_.emplace(VK_LWIN,
                         create_checked_key(VK_LWIN, true, true, false));
  critical_keys_.emplace(VK_RWIN,
                         create_checked_key(VK_RWIN, true, true, false));
  critical_keys_.emplace(VK_CAPITAL,
                         create_checked_key(VK_CAPITAL, false, true, true));
  critical_keys_.emplace(VK_SCROLL,
                         create_checked_key(VK_SCROLL, false, true, true));
  critical_keys_.emplace(VK_NUMLOCK,
                         create_checked_key(VK_NUMLOCK, true, true, true));
}

void KeyboardKeyEmbedderHandler::ConvertUtf32ToUtf8_(char* out, char32_t ch) {
  if (ch == 0) {
    out[0] = '\0';
    return;
  }
  std::string result = ConvertChar32ToUtf8(ch);
  strcpy_s(out, kCharacterCacheSize, result.c_str());
}

FlutterKeyEvent KeyboardKeyEmbedderHandler::SynthesizeSimpleEvent(
    FlutterKeyEventType type,
    uint64_t physical,
    uint64_t logical,
    const char* character) {
  return FlutterKeyEvent{
      .struct_size = sizeof(FlutterKeyEvent),
      .timestamp = static_cast<double>(
          std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::high_resolution_clock::now().time_since_epoch())
              .count()),
      .type = type,
      .physical = physical,
      .logical = logical,
      .character = character,
      .synthesized = true,
  };
}

void KeyboardKeyEmbedderHandler::SendEvent(const FlutterKeyEvent& event,
                                           FlutterKeyEventCallback callback,
                                           void* user_data) {
  sent_any_events_ = true;
  if (perform_send_event_) {
    perform_send_event_(event, callback, user_data);
  }
}

}  // namespace flutter
