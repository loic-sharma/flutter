// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/cursor_handler.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_result_functions.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::IsNull;
using ::testing::NiceMock;
using ::testing::NotNull;

constexpr char kChannelName[] = "flutter/mousecursor";
constexpr char kActivateSystemCursorMethod[] = "activateSystemCursor";
constexpr char kCreateCustomCursorMethod[] = "createCustomCursor/windows";
constexpr char kSetCustomCursorMethod[] = "setCustomCursor/windows";
constexpr char kDeleteCustomCursorMethod[] = "deleteCustomCursor/windows";

class LocalTestBinaryMessenger : public BinaryMessenger {
 public:
  LocalTestBinaryMessenger() = default;
  ~LocalTestBinaryMessenger() override = default;

  bool SimulateEngineMessage(const std::string& channel,
                             const uint8_t* message,
                             size_t message_size,
                             BinaryReply reply) {
    auto it = registered_handlers_.find(channel);
    if (it == registered_handlers_.end()) {
      return false;
    }
    (it->second)(message, message_size, reply);
    return true;
  }

  void Send(const std::string& channel,
            const uint8_t* message,
            size_t message_size,
            BinaryReply reply) const override {}

  void SetMessageHandler(const std::string& channel,
                         BinaryMessageHandler handler) override {
    if (handler) {
      registered_handlers_[channel] = std::move(handler);
    } else {
      registered_handlers_.erase(channel);
    }
  }

 private:
  std::map<std::string, BinaryMessageHandler> registered_handlers_;

  FML_DISALLOW_COPY_AND_ASSIGN(LocalTestBinaryMessenger);
};

void SimulateCursorMessage(LocalTestBinaryMessenger* messenger,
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

TEST(CursorHandlerV2Test, ActivateSystemCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_HAND)).Times(1);
  EXPECT_CALL(*proc_table, SetCursor).Times(1);

  bool success = false;
  MethodResultFunctions<> result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        EXPECT_EQ(result, nullptr);
      },
      nullptr, nullptr);

  SimulateCursorMessage(&messenger, kActivateSystemCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("device"), EncodableValue(0)},
                            {EncodableValue("kind"), EncodableValue("click")},
                        }),
                        &result_handler);

  EXPECT_TRUE(success);
}

TEST(CursorHandlerV2Test, CreateCustomCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  std::vector<uint8_t> buffer(4 * 4 * 4, 0);

  bool success = false;
  MethodResultFunctions<> result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        EXPECT_EQ(std::get<std::string>(*result), "hello");
      },
      nullptr, nullptr);

  SimulateCursorMessage(&messenger, kCreateCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                            {EncodableValue("buffer"), EncodableValue(buffer)},
                            {EncodableValue("width"), EncodableValue(4)},
                            {EncodableValue("height"), EncodableValue(4)},
                            {EncodableValue("hotX"), EncodableValue(0.0)},
                            {EncodableValue("hotY"), EncodableValue(0.0)},
                        }),
                        &result_handler);

  EXPECT_TRUE(success);
}

TEST(CursorHandlerV2Test, SetCustomCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  std::vector<uint8_t> buffer(4 * 4 * 4, 0);

  bool success = false;
  MethodResultFunctions<> create_result_handler(nullptr, nullptr, nullptr);
  MethodResultFunctions<> set_result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        EXPECT_EQ(result, nullptr);
      },
      nullptr, nullptr);

  EXPECT_CALL(*proc_table, LoadCursor).Times(0);
  EXPECT_CALL(*proc_table, SetCursor(NotNull())).Times(1);

  SimulateCursorMessage(&messenger, kCreateCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                            {EncodableValue("buffer"), EncodableValue(buffer)},
                            {EncodableValue("width"), EncodableValue(4)},
                            {EncodableValue("height"), EncodableValue(4)},
                            {EncodableValue("hotX"), EncodableValue(0.0)},
                            {EncodableValue("hotY"), EncodableValue(0.0)},
                        }),
                        &create_result_handler);

  SimulateCursorMessage(&messenger, kSetCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                        }),
                        &set_result_handler);

  EXPECT_TRUE(success);
}

TEST(CursorHandlerV2Test, SetNonexistentCustomCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  bool error = false;
  MethodResultFunctions<> result_handler(
      nullptr,
      [&error](const std::string& error_code, const std::string& error_message,
               const EncodableValue* value) {
        error = true;
        EXPECT_EQ(
            error_message,
            "The custom cursor identified by the argument key cannot be found");
      },
      nullptr);

  EXPECT_CALL(*proc_table, LoadCursor).Times(0);
  EXPECT_CALL(*proc_table, SetCursor).Times(0);

  SimulateCursorMessage(&messenger, kSetCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                        }),
                        &result_handler);

  EXPECT_TRUE(error);
}

TEST(CursorHandlerV2Test, DeleteCustomCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  std::vector<uint8_t> buffer(4 * 4 * 4, 0);

  bool success = false;
  MethodResultFunctions<> create_result_handler(nullptr, nullptr, nullptr);
  MethodResultFunctions<> delete_result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        EXPECT_EQ(result, nullptr);
      },
      nullptr, nullptr);

  SimulateCursorMessage(&messenger, kCreateCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                            {EncodableValue("buffer"), EncodableValue(buffer)},
                            {EncodableValue("width"), EncodableValue(4)},
                            {EncodableValue("height"), EncodableValue(4)},
                            {EncodableValue("hotX"), EncodableValue(0.0)},
                            {EncodableValue("hotY"), EncodableValue(0.0)},
                        }),
                        &create_result_handler);

  SimulateCursorMessage(&messenger, kDeleteCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("hello")},
                        }),
                        &delete_result_handler);

  EXPECT_TRUE(success);
}

TEST(CursorHandlerV2Test, DeleteNonexistentCustomCursor) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);

  bool success = false;
  MethodResultFunctions<> result_handler(
      [&success](const EncodableValue* result) {
        success = true;
        EXPECT_EQ(result, nullptr);
      },
      nullptr, nullptr);

  SimulateCursorMessage(&messenger, kDeleteCustomCursorMethod,
                        std::make_unique<EncodableValue>(EncodableMap{
                            {EncodableValue("name"), EncodableValue("fake")},
                        }),
                        &result_handler);

  EXPECT_TRUE(success);
}

TEST(CursorHandlerV2Test, WmSetCursorClientAreaReturnsTrue) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  LocalTestBinaryMessenger messenger;
  CursorHandler cursor_handler(&messenger, proc_table);
  MockWindow window(proc_table);
  cursor_handler.RegisterMessageHandlers(window.message_router());

  EXPECT_EQ(
      window.InjectWindowMessage(WM_SETCURSOR, 0, MAKELPARAM(HTCLIENT, 0)),
      TRUE);

  EXPECT_CALL(window, Win32DefWindowProc(_, WM_SETCURSOR, _, _))
      .WillOnce(::testing::Return(42));
  EXPECT_EQ(
      window.InjectWindowMessage(WM_SETCURSOR, 0, MAKELPARAM(HTCAPTION, 0)),
      42);

  cursor_handler.UnregisterMessageHandlers(window.message_router());
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
