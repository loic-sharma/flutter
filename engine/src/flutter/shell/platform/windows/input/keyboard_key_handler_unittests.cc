// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_key_handler.h"

#include <list>
#include <map>
#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_result_functions.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"
#include "flutter/shell/platform/embedder/test_utils/key_codes.g.h"
#include "flutter/shell/platform/windows/input/keyboard_key_embedder_handler.h"
#include "flutter/shell/platform/windows/input/keyboard_utils.h"
#include "flutter/shell/platform/windows/testing/test_binary_messenger.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

constexpr char kChannelName[] = "flutter/keyboard";
constexpr char kGetKeyboardStateMethod[] = "getKeyboardState";

constexpr SHORT kStateMaskToggled = 0x01;
constexpr SHORT kStateMaskPressed = 0x80;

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

constexpr int kHandledScanCode = 20;
constexpr int kHandledScanCode2 = 22;

constexpr uint64_t kScanCodeKeyA = 0x1e;
constexpr uint64_t kVirtualKeyA = 0x41;

using Callback = std::function<void(bool)>;
using CallbackHandler = std::function<void(Callback&)>;

void DontRespond(Callback& /*callback*/) {}
void RespondTrue(Callback& callback) {
  callback(true);
}
void RespondFalse(Callback& callback) {
  callback(false);
}

class MockKeyHandlerDelegate
    : public KeyboardKeyHandler::KeyboardKeyHandlerDelegate {
 public:
  class KeyboardHookCall {
   public:
    int delegate_id;
    int key;
    int scancode;
    int action;
    char32_t character;
    bool extended;
    bool was_down;
    std::function<void(bool)> callback;
  };

  MockKeyHandlerDelegate(int delegate_id,
                         std::list<KeyboardHookCall>* hook_history)
      : callback_handler(DontRespond),
        delegate_id(delegate_id),
        hook_history(hook_history) {}
  ~MockKeyHandlerDelegate() override = default;

  void KeyboardHook(int key,
                    int scancode,
                    int action,
                    char32_t character,
                    bool extended,
                    bool was_down,
                    std::function<void(bool)> callback) override {
    hook_history->push_back(KeyboardHookCall{
        .delegate_id = delegate_id,
        .key = key,
        .scancode = scancode,
        .action = action,
        .character = character,
        .extended = extended,
        .was_down = was_down,
        .callback = std::move(callback),
    });
    callback_handler(hook_history->back().callback);
  }

  void SyncModifiersIfNeeded(int /*modifiers_state*/) override {}

  std::map<uint64_t, uint64_t> GetPressedState() override { return {}; }

  CallbackHandler callback_handler;
  int delegate_id;
  std::list<KeyboardHookCall>* hook_history;

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockKeyHandlerDelegate);
};

enum KeyEventResponse {
  kNoResponse,
  kHandled,
  kUnhandled,
};

KeyEventResponse g_key_event_response = kNoResponse;

void OnKeyEventResult(bool handled) {
  g_key_event_response = handled ? kHandled : kUnhandled;
}

void SimulateKeyboardMessage(flutter::TestBinaryMessenger* messenger,
                             const std::string& method_name,
                             std::unique_ptr<EncodableValue> arguments,
                             MethodResult<EncodableValue>* result_handler) {
  MethodCall<> call(method_name, std::move(arguments));
  auto message = StandardMethodCodec::GetInstance().EncodeMethodCall(call);

  EXPECT_TRUE(messenger->SimulateEngineMessage(
      kChannelName, message->data(), message->size(),
      [&result_handler](const uint8_t* reply, size_t reply_size) {
        StandardMethodCodec::GetInstance().DecodeAndProcessResponseEnvelope(
            reply, reply_size, result_handler);
      }));
}

}  // namespace

using namespace ::flutter::testing::keycodes;

TEST(KeyboardKeyHandlerTest, SingleDelegateWithAsyncResponds) {
  std::list<MockKeyHandlerDelegate::KeyboardHookCall> hook_history;

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  KeyboardKeyHandler handler(&messenger);

  auto delegate = std::make_unique<MockKeyHandlerDelegate>(1, &hook_history);
  handler.AddDelegate(std::move(delegate));

  g_key_event_response = kNoResponse;
  handler.KeyboardHook(64, kHandledScanCode, WM_KEYDOWN, L'a', false, true,
                       OnKeyEventResult);
  EXPECT_EQ(g_key_event_response, kNoResponse);
  EXPECT_EQ(hook_history.size(), 1u);
  EXPECT_EQ(hook_history.back().delegate_id, 1);
  EXPECT_EQ(hook_history.back().scancode, kHandledScanCode);
  EXPECT_EQ(hook_history.back().was_down, true);

  hook_history.back().callback(true);
  EXPECT_EQ(g_key_event_response, kHandled);

  g_key_event_response = kNoResponse;
  hook_history.clear();

  handler.KeyboardHook(64, kHandledScanCode, WM_KEYDOWN, L'a', false, false,
                       OnKeyEventResult);
  EXPECT_EQ(g_key_event_response, kNoResponse);
  EXPECT_EQ(hook_history.size(), 1u);
  EXPECT_EQ(hook_history.back().was_down, false);

  handler.KeyboardHook(65, kHandledScanCode2, WM_KEYUP, L'b', false, true,
                       OnKeyEventResult);
  EXPECT_EQ(g_key_event_response, kNoResponse);
  EXPECT_EQ(hook_history.size(), 2u);
  EXPECT_EQ(hook_history.back().scancode, kHandledScanCode2);
  EXPECT_EQ(hook_history.back().was_down, true);

  // Out-of-order response: resolve second event first.
  hook_history.back().callback(false);
  EXPECT_EQ(g_key_event_response, kUnhandled);
  g_key_event_response = kNoResponse;

  hook_history.front().callback(false);
  EXPECT_EQ(g_key_event_response, kUnhandled);

  hook_history.clear();
  g_key_event_response = kNoResponse;
}

TEST(KeyboardKeyHandlerTest, SingleDelegateWithSyncResponds) {
  std::list<MockKeyHandlerDelegate::KeyboardHookCall> hook_history;

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  KeyboardKeyHandler handler(&messenger);

  auto delegate = std::make_unique<MockKeyHandlerDelegate>(1, &hook_history);
  CallbackHandler& delegate_handler = delegate->callback_handler;
  handler.AddDelegate(std::move(delegate));

  g_key_event_response = kNoResponse;
  delegate_handler = RespondTrue;
  handler.KeyboardHook(64, kHandledScanCode, WM_KEYDOWN, L'a', false, false,
                       OnKeyEventResult);
  EXPECT_EQ(g_key_event_response, kHandled);
  EXPECT_EQ(hook_history.size(), 1u);

  hook_history.clear();

  delegate_handler = RespondFalse;
  handler.KeyboardHook(64, kHandledScanCode, WM_KEYDOWN, L'a', false, false,
                       OnKeyEventResult);
  EXPECT_EQ(g_key_event_response, kUnhandled);
  EXPECT_EQ(hook_history.size(), 1u);

  hook_history.clear();
  g_key_event_response = kNoResponse;
}

TEST(KeyboardKeyHandlerTest, FanOutOrderEmbedderFirstThenChannel) {
  std::list<MockKeyHandlerDelegate::KeyboardHookCall> hook_history;

  flutter::TestBinaryMessenger messenger;
  KeyboardKeyHandler handler(&messenger);

  auto embedder_delegate =
      std::make_unique<MockKeyHandlerDelegate>(1, &hook_history);
  auto channel_delegate =
      std::make_unique<MockKeyHandlerDelegate>(2, &hook_history);
  handler.AddDelegate(std::move(embedder_delegate));
  handler.AddDelegate(std::move(channel_delegate));

  bool result = false;
  handler.KeyboardHook(64, kHandledScanCode, WM_KEYDOWN, L'a', false, false,
                       [&result](bool handled) { result = handled; });

  ASSERT_EQ(hook_history.size(), 2u);
  EXPECT_EQ(hook_history.front().delegate_id, 1);
  EXPECT_EQ(hook_history.back().delegate_id, 2);

  hook_history.front().callback(false);
  hook_history.back().callback(true);
  EXPECT_TRUE(result);
}

TEST(KeyboardKeyHandlerTest, HandlerGetPressedState) {
  TestKeystate key_state;

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  KeyboardKeyHandler handler(&messenger);

  auto embedder_handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [](const FlutterKeyEvent& /*event*/, FlutterKeyEventCallback /*callback*/,
         void* /*user_data*/) {},
      key_state.Getter(), DefaultMapVkToScan);
  handler.AddDelegate(std::move(embedder_handler));

  handler.KeyboardHook(kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false,
                       false, OnKeyEventResult);

  std::map<uint64_t, uint64_t> pressed_state = handler.GetPressedState();
  EXPECT_EQ(pressed_state.size(), 1u);
  EXPECT_EQ(pressed_state.at(kPhysicalKeyA), kLogicalKeyA);
}

TEST(KeyboardKeyHandlerTest, KeyboardChannelGetPressedState) {
  TestKeystate key_state;
  flutter::TestBinaryMessenger messenger;
  KeyboardKeyHandler handler(&messenger);

  auto embedder_handler = std::make_unique<KeyboardKeyEmbedderHandler>(
      [](const FlutterKeyEvent& /*event*/, FlutterKeyEventCallback /*callback*/,
         void* /*user_data*/) {},
      key_state.Getter(), DefaultMapVkToScan);
  handler.AddDelegate(std::move(embedder_handler));
  handler.InitKeyboardChannel();

  handler.KeyboardHook(kVirtualKeyA, kScanCodeKeyA, WM_KEYDOWN, 'a', false,
                       false, OnKeyEventResult);

  bool success = false;

  MethodResultFunctions<> result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        const auto& map = std::get<EncodableMap>(*result);
        EXPECT_EQ(map.size(), 1u);
        EncodableValue physical_value(static_cast<long long>(kPhysicalKeyA));
        EncodableValue logical_value(static_cast<long long>(kLogicalKeyA));
        EXPECT_EQ(map.at(physical_value), logical_value);
      },
      nullptr, nullptr);

  SimulateKeyboardMessage(&messenger, kGetKeyboardStateMethod, nullptr,
                          &result_handler);
  EXPECT_TRUE(success);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
