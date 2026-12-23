// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_key_embedder_handler.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/embedder/test_utils/key_codes.g.h"
#include "flutter/shell/platform/windows/input/keyboard_utils.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

constexpr SHORT kStateMaskToggled = 0x01;
constexpr SHORT kStateMaskPressed = 0x80;

class TestFlutterKeyEvent : public FlutterKeyEvent {
 public:
  TestFlutterKeyEvent(const FlutterKeyEvent& src,
                      FlutterKeyEventCallback callback,
                      void* user_data)
      : callback(callback),
        user_data(user_data),
        character_str(src.character ? src.character : "") {
    struct_size = src.struct_size;
    timestamp = src.timestamp;
    type = src.type;
    physical = src.physical;
    logical = src.logical;
    character = character_str.c_str();
    synthesized = src.synthesized;
  }

  TestFlutterKeyEvent(TestFlutterKeyEvent&& source)
      : FlutterKeyEvent(source),
        callback(source.callback),
        user_data(source.user_data),
        character_str(std::move(source.character_str)) {
    character = character_str.c_str();
  }

  FlutterKeyEventCallback callback;
  void* user_data;

 private:
  std::string character_str;
};

class TestKeystate {
 public:
  void Set(int virtual_key, bool pressed, bool toggled_on = false) {
    state_[virtual_key] = (pressed ? kStateMaskPressed : 0) |
                          (toggled_on ? kStateMaskToggled : 0);
  }

  SHORT Get(int virtual_key) { return state_[virtual_key]; }

  KeyboardKeyEmbedderHandler::GetKeyStateHandler Getter() {
    return [this](int virtual_key) { return Get(virtual_key); };
  }

 private:
  std::map<int, SHORT> state_;
};

UINT DefaultMapVkToScan(UINT virtual_key, bool extended) {
  return ::MapVirtualKey(virtual_key,
                         extended ? MAPVK_VK_TO_VSC_EX : MAPVK_VK_TO_VSC);
}

constexpr uint64_t kScanCodeKeyA = 0x1e;
constexpr uint64_t kScanCodeAltLeft = 0x38;
constexpr uint64_t kScanCodeSpace = 0x39;
constexpr uint64_t kScanCodeNumpad1 = 0x4f;
constexpr uint64_t kScanCodeNumLock = 0x45;
constexpr uint64_t kScanCodeControl = 0x1d;
constexpr uint64_t kScanCodeShiftLeft = 0x2a;
constexpr uint64_t kScanCodeShiftRight = 0x36;

constexpr uint64_t kVirtualKeyA = 0x41;

}  // namespace

using namespace ::flutter::testing::keycodes;

TEST(KeyboardKeyEmbedderHandlerTest, ConvertChar32ToUtf8) {
  std::string result;

  result = ConvertChar32ToUtf8(0x0024);
  EXPECT_EQ(result.length(), 1u);
  EXPECT_EQ(result[0], '\x24');

  result = ConvertChar32ToUtf8(0x00A2);
  EXPECT_EQ(result.length(), 2u);
  EXPECT_EQ(result[0], '\xC2');
  EXPECT_EQ(result[1], '\xA2');

  result = ConvertChar32ToUtf8(0x0939);
  EXPECT_EQ(result.length(), 3u);
  EXPECT_EQ(result[0], '\xE0');
  EXPECT_EQ(result[1], '\xA4');
  EXPECT_EQ(result[2], '\xB9');

  result = ConvertChar32ToUtf8(0x10348);
  EXPECT_EQ(result.length(), 4u);
  EXPECT_EQ(result[0], '\xF0');
  EXPECT_EQ(result[1], '\x90');
  EXPECT_EQ(result[2], '\x8D');
  EXPECT_EQ(result[3], '\x88');
}

TEST(KeyboardKeyEmbedderHandlerTest, BasicKeyPressingAndHolding) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  TestFlutterKeyEvent* event;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, false);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalKeyA);
  EXPECT_EQ(event->logical, kLogicalKeyA);
  EXPECT_STREQ(event->character, "a");
  EXPECT_EQ(event->synthesized, false);

  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();
  key_state.Set(kVirtualKeyA, true);

  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, true);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeRepeat);
  EXPECT_EQ(event->physical, kPhysicalKeyA);
  EXPECT_EQ(event->logical, kLogicalKeyA);
  EXPECT_STREQ(event->character, "a");
  EXPECT_EQ(event->synthesized, false);

  event->callback(false, event->user_data);
  EXPECT_EQ(last_handled, false);
  results.clear();

  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalKeyA);
  EXPECT_EQ(event->logical, kLogicalKeyA);
  EXPECT_STREQ(event->character, "");
  EXPECT_EQ(event->synthesized, false);
  event->callback(false, event->user_data);
}

TEST(KeyboardKeyEmbedderHandlerTest, ToggleNumLockDuringNumpadPress) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  TestFlutterKeyEvent* event;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_NUMPAD1, true);
  handler->KeyboardHook(
      VK_NUMPAD1, kScanCodeNumpad1, WM_KEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalNumpad1);
  EXPECT_EQ(event->logical, kLogicalNumpad1);
  EXPECT_EQ(event->synthesized, false);
  results.clear();

  key_state.Set(VK_NUMLOCK, true, true);
  handler->KeyboardHook(
      VK_NUMLOCK, kScanCodeNumLock, WM_KEYDOWN, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalNumLock);
  EXPECT_EQ(event->logical, kLogicalNumLock);
  EXPECT_STREQ(event->character, "");
  EXPECT_EQ(event->synthesized, false);
  results.clear();

  key_state.Set(VK_NUMLOCK, false, true);
  handler->KeyboardHook(
      VK_NUMLOCK, kScanCodeNumLock, WM_KEYUP, 0, true, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalNumLock);
  EXPECT_EQ(event->logical, kLogicalNumLock);
  EXPECT_STREQ(event->character, "");
  EXPECT_EQ(event->synthesized, false);
  results.clear();

  handler->KeyboardHook(
      VK_END, kScanCodeNumpad1, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalNumpad1);
  EXPECT_EQ(event->logical, kLogicalNumpad1);
  EXPECT_STREQ(event->character, "");
  EXPECT_EQ(event->synthesized, false);
  results.clear();
}

TEST(KeyboardKeyEmbedderHandlerTest, ImeEventsAreIgnored) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  TestFlutterKeyEvent* event;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  last_handled = false;
  handler->KeyboardHook(
      VK_PROCESSKEY, kScanCodeKeyA, WM_KEYDOWN, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, true);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->physical, 0u);
  EXPECT_EQ(event->logical, 0u);
  EXPECT_EQ(event->callback, nullptr);
  results.clear();

  last_handled = false;
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 0, true, true,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, true);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->physical, 0u);
  EXPECT_EQ(event->logical, 0u);
  EXPECT_EQ(event->callback, nullptr);
  results.clear();

  key_state.Set(kVirtualKeyA, true);
  last_handled = false;
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, false);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  last_handled = false;
  key_state.Set(kVirtualKeyA, false);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, false);
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, FreshImeKeyDownReleasesStalePressedKey) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->KeyboardHook(VK_SPACE, kScanCodeSpace, WM_SYSKEYDOWN, 0, false,
                        false, [](bool) {});
  ASSERT_EQ(results.size(), 1u);
  results[0].callback(false, results[0].user_data);
  results.clear();

  handler->KeyboardHook(
      VK_PROCESSKEY, kScanCodeSpace, WM_KEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, true);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalSpace);
  EXPECT_EQ(results[0].logical, kLogicalSpace);
  EXPECT_EQ(results[0].synthesized, true);
  EXPECT_TRUE(handler->GetPressedState().empty());
  results.clear();

  handler->KeyboardHook(VK_SPACE, kScanCodeSpace, WM_KEYDOWN, ' ', false, false,
                        [](bool) {});
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalSpace);
  EXPECT_EQ(results[0].logical, kLogicalSpace);
  ASSERT_EQ(handler->GetPressedState().size(), 1u);
  EXPECT_EQ(handler->GetPressedState().at(kPhysicalSpace), kLogicalSpace);
  results[0].callback(false, results[0].user_data);
  results.clear();

  last_handled = false;
  handler->KeyboardHook(
      VK_PROCESSKEY, kScanCodeSpace, WM_KEYDOWN, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, false);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeRepeat);
  EXPECT_EQ(results[0].logical, kLogicalSpace);
  EXPECT_EQ(results[0].synthesized, false);
  ASSERT_EQ(handler->GetPressedState().size(), 1u);
  EXPECT_EQ(handler->GetPressedState().at(kPhysicalSpace), kLogicalSpace);
  results[0].callback(false, results[0].user_data);
  EXPECT_EQ(last_handled, false);
}

TEST(KeyboardKeyEmbedderHandlerTest, ModifierKeysByExtendedBit) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  TestFlutterKeyEvent* event;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  last_handled = false;
  key_state.Set(VK_LCONTROL, true);
  handler->KeyboardHook(
      VK_LCONTROL, kScanCodeControl, WM_KEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalControlLeft);
  EXPECT_EQ(event->logical, kLogicalControlLeft);
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  last_handled = false;
  key_state.Set(VK_RCONTROL, true);
  handler->KeyboardHook(
      VK_RCONTROL, kScanCodeControl, WM_KEYDOWN, 0, true, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalControlRight);
  EXPECT_EQ(event->logical, kLogicalControlRight);
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  last_handled = false;
  key_state.Set(VK_LCONTROL, false);
  handler->KeyboardHook(
      VK_LCONTROL, kScanCodeControl, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalControlLeft);
  EXPECT_EQ(event->logical, kLogicalControlLeft);
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  last_handled = false;
  key_state.Set(VK_RCONTROL, false);
  handler->KeyboardHook(
      VK_RCONTROL, kScanCodeControl, WM_KEYUP, 0, true, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalControlRight);
  EXPECT_EQ(event->logical, kLogicalControlRight);
  event->callback(true, event->user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();
}

TEST(KeyboardKeyEmbedderHandlerTest, ModifierKeysByVirtualKey) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  TestFlutterKeyEvent* event;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_LSHIFT, true);
  handler->KeyboardHook(
      VK_LSHIFT, kScanCodeShiftLeft, WM_KEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalShiftLeft);
  EXPECT_EQ(event->logical, kLogicalShiftLeft);
  event->callback(true, event->user_data);
  results.clear();

  key_state.Set(VK_RSHIFT, true);
  handler->KeyboardHook(
      VK_RSHIFT, kScanCodeShiftRight, WM_KEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(event->physical, kPhysicalShiftRight);
  EXPECT_EQ(event->logical, kLogicalShiftRight);
  event->callback(true, event->user_data);
  results.clear();

  key_state.Set(VK_LSHIFT, false);
  handler->KeyboardHook(
      VK_LSHIFT, kScanCodeShiftLeft, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalShiftLeft);
  EXPECT_EQ(event->logical, kLogicalShiftLeft);
  event->callback(true, event->user_data);
  results.clear();

  key_state.Set(VK_RSHIFT, false);
  handler->KeyboardHook(
      VK_RSHIFT, kScanCodeShiftRight, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  event = &results[0];
  EXPECT_EQ(event->type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(event->physical, kPhysicalShiftRight);
  EXPECT_EQ(event->logical, kLogicalShiftRight);
  event->callback(true, event->user_data);
  results.clear();
}

TEST(KeyboardKeyEmbedderHandlerTest,
     SynthesizeModifierLeftKeyDownWhenNotPressed) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->SyncModifiersIfNeeded(kShift);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalShiftLeft);
  EXPECT_EQ(results[0].logical, kLogicalShiftLeft);
  EXPECT_EQ(results[0].synthesized, true);
  results.clear();

  handler->SyncModifiersIfNeeded(0);
  results.clear();

  handler->SyncModifiersIfNeeded(kControl);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalControlLeft);
  EXPECT_EQ(results[0].logical, kLogicalControlLeft);
  EXPECT_EQ(results[0].synthesized, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, DoNotSynthesizeModifierDownWhenPressed) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->KeyboardHook(VK_LSHIFT, kScanCodeShiftLeft, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(kShift);
  EXPECT_EQ(results.size(), 0u);

  handler->KeyboardHook(VK_RSHIFT, kScanCodeShiftRight, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(kShift);
  EXPECT_EQ(results.size(), 0u);

  handler->KeyboardHook(VK_LCONTROL, kScanCodeControlLeft, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(kControl);
  EXPECT_EQ(results.size(), 0u);

  handler->KeyboardHook(VK_RCONTROL, kScanCodeControlRight, WM_KEYDOWN, 0, true,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(kControl);
  EXPECT_EQ(results.size(), 0u);
}

TEST(KeyboardKeyEmbedderHandlerTest, SynthesizeModifierUpWhenPressed) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->KeyboardHook(VK_LSHIFT, kScanCodeShiftLeft, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(0);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalShiftLeft);
  results.clear();

  handler->KeyboardHook(VK_RSHIFT, kScanCodeShiftRight, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(0);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalShiftRight);
  results.clear();

  handler->KeyboardHook(VK_LCONTROL, kScanCodeControlLeft, WM_KEYDOWN, 0, false,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(0);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalControlLeft);
  results.clear();

  handler->KeyboardHook(VK_RCONTROL, kScanCodeControlRight, WM_KEYDOWN, 0, true,
                        true, [](bool) {});
  results.clear();
  handler->SyncModifiersIfNeeded(0);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalControlRight);
  results.clear();
}

TEST(KeyboardKeyEmbedderHandlerTest, DoNotSynthesizeModifierUpWhenNotPressed) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->SyncModifiersIfNeeded(0);
  EXPECT_EQ(results.size(), 0u);
}

TEST(KeyboardKeyEmbedderHandlerTest, RepeatedDownIsIgnored) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  results[0].callback(true, results[0].user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  last_handled = false;
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 2u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalKeyA);
  EXPECT_EQ(results[0].synthesized, true);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[1].physical, kPhysicalKeyA);
  EXPECT_EQ(results[1].synthesized, false);
  results[1].callback(true, results[1].user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, AbruptRepeatIsConvertedToDown) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(kVirtualKeyA, true);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalKeyA);
  results[0].callback(true, results[0].user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  key_state.Set(kVirtualKeyA, false);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  results[0].callback(true, results[0].user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, AbruptUpIsIgnored) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(kVirtualKeyA, true);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  EXPECT_EQ(last_handled, true);
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].physical, 0u);
  EXPECT_EQ(results[0].logical, 0u);
}

TEST(KeyboardKeyEmbedderHandlerTest, SynthesizeForDesyncPressingState) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_LCONTROL, true);
  key_state.Set(kVirtualKeyA, true);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 2u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalControlLeft);
  EXPECT_EQ(results[0].synthesized, true);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[1].physical, kPhysicalKeyA);
  results[1].callback(false, results[1].user_data);
  results.clear();

  key_state.Set(VK_LCONTROL, false);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 2u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalControlLeft);
  EXPECT_EQ(results[0].synthesized, true);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeRepeat);
  results[1].callback(false, results[1].user_data);
  results.clear();

  key_state.Set(kVirtualKeyA, false);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  results[0].callback(false, results[0].user_data);
}

TEST(KeyboardKeyEmbedderHandlerTest, SynthesizeForDesyncToggledState) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_NUMLOCK, false, true);
  key_state.Set(kVirtualKeyA, true);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 3u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalNumLock);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[1].physical, kPhysicalNumLock);
  EXPECT_EQ(results[2].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[2].physical, kPhysicalKeyA);
  results[2].callback(true, results[2].user_data);
  results.clear();

  key_state.Set(VK_NUMLOCK, true, true);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 2u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalNumLock);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeRepeat);
  results[1].callback(false, results[1].user_data);
  results.clear();

  key_state.Set(VK_NUMLOCK, false, false);
  key_state.Set(kVirtualKeyA, false);
  handler->KeyboardHook(
      kVirtualKeyA, kScanCodeKeyA, WM_KEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 4u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[2].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[3].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[3].physical, kPhysicalKeyA);
  results[3].callback(false, results[3].user_data);
}

TEST(KeyboardKeyEmbedderHandlerTest,
     SynthesizeForDesyncToggledStateByItselfsUp) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_NUMLOCK, true, true);
  handler->KeyboardHook(VK_NUMLOCK, kScanCodeNumLock, WM_KEYDOWN, 0, true,
                        false, [](bool) {});
  results.back().callback(false, results.back().user_data);
  results.clear();

  key_state.Set(VK_NUMLOCK, false, false);
  handler->KeyboardHook(
      VK_NUMLOCK, kScanCodeNumLock, WM_KEYUP, 0, true, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 3u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[2].type, kFlutterKeyEventTypeUp);
  results[2].callback(true, results[2].user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest,
     SynthesizeForDesyncToggledStateByItselfsDown) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  key_state.Set(VK_NUMLOCK, false, false);
  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_NUMLOCK, true, false);
  handler->KeyboardHook(
      VK_NUMLOCK, kScanCodeNumLock, WM_KEYDOWN, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 4u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[1].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[2].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[2].synthesized, false);
  results[2].callback(true, results[2].user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, SynthesizeWithInitialTogglingState) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  key_state.Set(VK_NUMLOCK, false, true);
  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_NUMLOCK, true, false);
  handler->KeyboardHook(
      VK_NUMLOCK, kScanCodeNumLock, WM_KEYDOWN, 0, true, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  results[0].callback(true, results[0].user_data);
  EXPECT_EQ(last_handled, true);
}

TEST(KeyboardKeyEmbedderHandlerTest, SysKeyPress) {
  TestKeystate key_state;
  std::vector<TestFlutterKeyEvent> results;
  bool last_handled = false;

  auto handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [&results](const FlutterKeyEvent& ev, FlutterKeyEventCallback callback,
                 void* user_data) {
        results.emplace_back(ev, callback, user_data);
      },
      key_state.Getter(), DefaultMapVkToScan);

  key_state.Set(VK_LMENU, true);
  handler->KeyboardHook(
      VK_LMENU, kScanCodeAltLeft, WM_SYSKEYDOWN, 0, false, false,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeDown);
  EXPECT_EQ(results[0].physical, kPhysicalAltLeft);
  EXPECT_EQ(results[0].logical, kLogicalAltLeft);
  results[0].callback(true, results[0].user_data);
  EXPECT_EQ(last_handled, true);
  results.clear();

  key_state.Set(VK_LMENU, false);
  handler->KeyboardHook(
      VK_LMENU, kScanCodeAltLeft, WM_SYSKEYUP, 0, false, true,
      [&last_handled](bool handled) { last_handled = handled; });
  ASSERT_EQ(results.size(), 1u);
  EXPECT_EQ(results[0].type, kFlutterKeyEventTypeUp);
  EXPECT_EQ(results[0].physical, kPhysicalAltLeft);
  EXPECT_EQ(results[0].logical, kLogicalAltLeft);
  results[0].callback(false, results[0].user_data);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
