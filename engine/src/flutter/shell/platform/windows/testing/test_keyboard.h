// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_TEST_KEYBOARD_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_TEST_KEYBOARD_H_

#include <windows.h>

#include <functional>
#include <list>
#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/wm_builders.h"
// Include engine_modifier.h (which pulls in flutter_export.h) before
// embedder.h.
#include "flutter/shell/platform/embedder/embedder.h"
#include "gtest/gtest.h"
#include "rapidjson/document.h"

struct _FlutterPlatformMessageResponseHandle {
  FlutterDesktopBinaryReply callback;
  void* user_data;
};

namespace flutter {
namespace windows_embedder {
namespace testing {

::testing::AssertionResult _EventEquals(const char* expr_event,
                                        const char* expr_expected,
                                        const FlutterKeyEvent& event,
                                        const FlutterKeyEvent& expected);

// Clone string onto the heap.
//
// If |string| is nullptr, returns nullptr. Otherwise, the returned pointer must
// be freed with delete[].
char* clone_string(const char* string);

// Creates a valid Windows LPARAM for WM_KEYDOWN and WM_CHAR from parameters.
LPARAM CreateKeyEventLparam(USHORT scancode,
                            bool extended,
                            bool was_down,
                            USHORT repeat_count = 1,
                            bool context_code = false,
                            bool transition_state = true);

class MockKeyResponseController {
 public:
  using ResponseCallback = std::function<void(bool)>;
  using EmbedderCallbackHandler =
      std::function<void(const FlutterKeyEvent*, ResponseCallback)>;
  using ChannelCallbackHandler = std::function<void(ResponseCallback)>;
  using TextInputCallbackHandler =
      std::function<void(std::unique_ptr<rapidjson::Document>)>;

  MockKeyResponseController()
      : embedder_response_(EmbedderRespondFalse),
        channel_response_(ChannelRespondFalse),
        text_input_response_(
            [](std::unique_ptr<rapidjson::Document> document) {}) {}

  void SetChannelResponse(ChannelCallbackHandler handler) {
    channel_response_ = std::move(handler);
  }

  void SetEmbedderResponse(EmbedderCallbackHandler handler) {
    embedder_response_ = std::move(handler);
  }

  void SetTextInputResponse(TextInputCallbackHandler handler) {
    text_input_response_ = std::move(handler);
  }

  void HandleChannelMessage(ResponseCallback callback) {
    channel_response_(std::move(callback));
  }

  void HandleEmbedderMessage(const FlutterKeyEvent* event,
                             ResponseCallback callback) {
    embedder_response_(event, std::move(callback));
  }

  void HandleTextInputMessage(std::unique_ptr<rapidjson::Document> document) {
    text_input_response_(std::move(document));
  }

 private:
  EmbedderCallbackHandler embedder_response_;
  ChannelCallbackHandler channel_response_;
  TextInputCallbackHandler text_input_response_;

  static void ChannelRespondFalse(ResponseCallback callback) {
    callback(false);
  }

  static void EmbedderRespondFalse(const FlutterKeyEvent* event,
                                   ResponseCallback callback) {
    callback(false);
  }

  FML_DISALLOW_COPY_AND_ASSIGN(MockKeyResponseController);
};

void MockEmbedderApiForKeyboard(
    EngineModifier& modifier,
    std::shared_ptr<MockKeyResponseController> response_controller);

// Simulate a message queue for WM messages.
class MockMessageQueue {
 protected:
  void PushBack(const flutter::testing::Win32Message* message);
  LRESULT DispatchFront();
  BOOL Win32PeekMessage(LPMSG lp_msg,
                        UINT w_msg_filter_min,
                        UINT w_msg_filter_max,
                        UINT w_remove_msg);

  virtual LRESULT Win32SendMessage(UINT message,
                                   WPARAM wparam,
                                   LPARAM lparam) = 0;

  std::list<flutter::testing::Win32Message> pending_messages_;
  std::list<flutter::testing::Win32Message> sent_messages_;
};

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

// Expect the |_target| FlutterKeyEvent has the required properties.
#define EXPECT_EVENT_EQUALS(_target, _type, _physical, _logical, _character, \
                            _synthesized)                                    \
  EXPECT_PRED_FORMAT2(                                                       \
      ::flutter::windows_embedder::testing::_EventEquals, _target,           \
      (FlutterKeyEvent{                                                      \
          /* struct_size = */ sizeof(FlutterKeyEvent),                       \
          /* timestamp = */ 0,                                               \
          /* type = */ _type,                                                \
          /* physical = */ _physical,                                        \
          /* logical = */ _logical,                                          \
          /* character = */ _character,                                      \
          /* synthesized = */ _synthesized,                                  \
          /* device_type = */ kFlutterKeyEventDeviceTypeKeyboard,            \
      }));

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_TEST_KEYBOARD_H_
