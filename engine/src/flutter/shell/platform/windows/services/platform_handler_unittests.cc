// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/platform_handler.h"

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/json_method_codec.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "rapidjson/document.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::Return;

constexpr char kChannelName[] = "flutter/platform";

constexpr char kClipboardGetDataMessage[] =
    "{\"method\":\"Clipboard.getData\",\"args\":\"text/plain\"}";
constexpr char kClipboardGetDataFakeContentTypeMessage[] =
    "{\"method\":\"Clipboard.getData\",\"args\":\"text/madeupcontenttype\"}";
constexpr char kClipboardHasStringsMessage[] =
    "{\"method\":\"Clipboard.hasStrings\",\"args\":\"text/plain\"}";
constexpr char kClipboardHasStringsFakeContentTypeMessage[] =
    "{\"method\":\"Clipboard.hasStrings\",\"args\":\"text/madeupcontenttype\"}";
constexpr char kClipboardSetDataMessage[] =
    "{\"method\":\"Clipboard.setData\",\"args\":{\"text\":\"hello\"}}";
constexpr char kClipboardSetDataNullTerminatorMessage[] =
    "{\"method\":\"Clipboard.setData\",\"args\":{\"text\":"
    "\"hello\\u0000world\"}}";
constexpr char kClipboardSetDataNullTextMessage[] =
    "{\"method\":\"Clipboard.setData\",\"args\":{\"text\":null}}";
constexpr char kClipboardSetDataUnknownTypeMessage[] =
    "{\"method\":\"Clipboard.setData\",\"args\":{\"madeuptype\":\"hello\"}}";
constexpr char kSystemSoundTypeAlertMessage[] =
    "{\"method\":\"SystemSound.play\",\"args\":\"SystemSoundType.alert\"}";
constexpr char kSystemExitApplicationRequiredMessage[] =
    "{\"method\":\"System.exitApplication\",\"args\":{\"type\":\"required\","
    "\"exitCode\":1}}";
constexpr char kSystemExitApplicationCancelableMessage[] =
    "{\"method\":\"System.exitApplication\",\"args\":{\"type\":\"cancelable\","
    "\"exitCode\":2}}";
constexpr char kSystemInitializationCompleteMessage[] =
    "{\"method\":\"System.initializationComplete\",\"args\":null}";
constexpr char kExitResponseCancelMessage[] = "[{\"response\":\"cancel\"}]";
constexpr char kExitResponseExitMessage[] = "[{\"response\":\"exit\"}]";

constexpr int kAccessDeniedErrorCode = 5;
constexpr int kErrorSuccess = 0;
constexpr int kArbitraryErrorCode = 1;

class LocalTestBinaryMessenger : public BinaryMessenger {
 public:
  using SendHandler = std::function<void(const std::string& channel,
                                         const uint8_t* message,
                                         size_t message_size,
                                         BinaryReply reply)>;

  explicit LocalTestBinaryMessenger(SendHandler send_handler = nullptr)
      : send_handler_(std::move(send_handler)) {}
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
            BinaryReply reply) const override {
    if (send_handler_) {
      send_handler_(channel, message, message_size, reply);
    }
  }

  void SetMessageHandler(const std::string& channel,
                         BinaryMessageHandler handler) override {
    if (handler) {
      registered_handlers_[channel] = std::move(handler);
    } else {
      registered_handlers_.erase(channel);
    }
  }

 private:
  SendHandler send_handler_;
  std::map<std::string, BinaryMessageHandler> registered_handlers_;

  FML_DISALLOW_COPY_AND_ASSIGN(LocalTestBinaryMessenger);
};

class MockPlatformHandler : public PlatformHandler {
 public:
  explicit MockPlatformHandler(
      BinaryMessenger* messenger,
      QuitApplicationCallback on_quit = nullptr,
      std::optional<std::function<std::unique_ptr<ScopedClipboardInterface>()>>
          scoped_clipboard_provider = std::nullopt)
      : PlatformHandler(messenger,
                        std::move(on_quit),
                        scoped_clipboard_provider) {}

  ~MockPlatformHandler() override = default;

  MOCK_METHOD(void,
              GetPlainText,
              (std::unique_ptr<MethodResult<rapidjson::Document>>,
               std::string_view key),
              (override));
  MOCK_METHOD(void,
              GetHasStrings,
              (std::unique_ptr<MethodResult<rapidjson::Document>>),
              (override));
  MOCK_METHOD(void,
              SetPlainText,
              (std::string_view,
               std::unique_ptr<MethodResult<rapidjson::Document>>),
              (override));
  MOCK_METHOD(void,
              SystemSoundPlay,
              (const std::string&,
               std::unique_ptr<MethodResult<rapidjson::Document>>),
              (override));
  MOCK_METHOD(void,
              QuitApplication,
              (std::optional<HWND> hwnd,
               std::optional<WPARAM> wparam,
               std::optional<LPARAM> lparam,
               UINT exit_code),
              (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockPlatformHandler);
};

class MockScopedClipboard : public ScopedClipboardInterface {
 public:
  MockScopedClipboard() = default;
  ~MockScopedClipboard() override = default;

  MOCK_METHOD(int, Open, (HWND window), (override));
  MOCK_METHOD(bool, HasString, (), (override));
  MOCK_METHOD((std::variant<std::wstring, int>), GetString, (), (override));
  MOCK_METHOD(int, SetString, (const std::wstring string), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockScopedClipboard);
};

std::string SimulatePlatformMessage(LocalTestBinaryMessenger* messenger,
                                    const std::string& message) {
  std::string result;
  EXPECT_TRUE(messenger->SimulateEngineMessage(
      kChannelName, reinterpret_cast<const uint8_t*>(message.c_str()),
      message.size(),
      [result = &result](const uint8_t* reply, size_t reply_size) {
        *result = std::string(reinterpret_cast<const char*>(reply), reply_size);
      }));
  return result;
}

}  // namespace

TEST(PlatformHandlerV2Test, GetClipboardData) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, HasString).Times(1).WillOnce(Return(true));
    EXPECT_CALL(*clipboard, GetString)
        .Times(1)
        .WillOnce(Return(std::wstring(L"Hello world")));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardGetDataMessage);
  EXPECT_EQ(result, "[{\"text\":\"Hello world\"}]");
}

TEST(PlatformHandlerV2Test, GetClipboardDataRejectsUnknownContentType) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  std::string result = SimulatePlatformMessage(
      &messenger, kClipboardGetDataFakeContentTypeMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unknown clipboard format\",null]");
}

TEST(PlatformHandlerV2Test, GetClipboardDataReportsOpenFailure) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open)
        .Times(1)
        .WillOnce(Return(kArbitraryErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardGetDataMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unable to open clipboard\",1]");
}

TEST(PlatformHandlerV2Test, GetClipboardDataReportsGetDataFailure) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, HasString).Times(1).WillOnce(Return(true));
    EXPECT_CALL(*clipboard, GetString)
        .Times(1)
        .WillOnce(Return(kArbitraryErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardGetDataMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unable to get clipboard data\",1]");
}

TEST(PlatformHandlerV2Test, ClipboardHasStrings) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, HasString).Times(1).WillOnce(Return(true));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardHasStringsMessage);
  EXPECT_EQ(result, "[{\"value\":true}]");
}

TEST(PlatformHandlerV2Test, ClipboardHasStringsReturnsFalse) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, HasString).Times(1).WillOnce(Return(false));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardHasStringsMessage);
  EXPECT_EQ(result, "[{\"value\":false}]");
}

TEST(PlatformHandlerV2Test, ClipboardHasStringsRejectsUnknownContentType) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  std::string result = SimulatePlatformMessage(
      &messenger, kClipboardHasStringsFakeContentTypeMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unknown clipboard format\",null]");
}

TEST(PlatformHandlerV2Test, ClipboardHasStringsIgnoresPermissionErrors) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open)
        .Times(1)
        .WillOnce(Return(kAccessDeniedErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardHasStringsMessage);
  EXPECT_EQ(result, "[{\"value\":false}]");
}

TEST(PlatformHandlerV2Test, ClipboardHasStringsReportsErrors) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open)
        .Times(1)
        .WillOnce(Return(kArbitraryErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardHasStringsMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unable to open clipboard\",1]");
}

TEST(PlatformHandlerV2Test, ClipboardSetData) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, SetString)
        .Times(1)
        .WillOnce([](std::wstring string) {
          EXPECT_EQ(string, L"hello");
          return kErrorSuccess;
        });
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardSetDataMessage);
  EXPECT_EQ(result, "[null]");
}

TEST(PlatformHandlerV2Test, ClipboardSetDataReplacesNullTerminators) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, SetString)
        .Times(1)
        .WillOnce([](std::wstring string) {
          EXPECT_EQ(string, L"hello\uFFFDworld");
          return kErrorSuccess;
        });
    return clipboard;
  });

  std::string result = SimulatePlatformMessage(
      &messenger, kClipboardSetDataNullTerminatorMessage);
  EXPECT_EQ(result, "[null]");
}

TEST(PlatformHandlerV2Test, ClipboardSetDataTextMustBeString) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardSetDataNullTextMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unknown clipboard format\",null]");
}

TEST(PlatformHandlerV2Test, ClipboardSetDataUnknownType) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardSetDataUnknownTypeMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unknown clipboard format\",null]");
}

TEST(PlatformHandlerV2Test, ClipboardSetDataReportsOpenFailure) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open)
        .Times(1)
        .WillOnce(Return(kArbitraryErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardSetDataMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unable to open clipboard\",1]");
}

TEST(PlatformHandlerV2Test, ClipboardSetDataReportsSetDataFailure) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger, nullptr, []() {
    auto clipboard = std::make_unique<MockScopedClipboard>();
    EXPECT_CALL(*clipboard, Open).Times(1).WillOnce(Return(kErrorSuccess));
    EXPECT_CALL(*clipboard, SetString)
        .Times(1)
        .WillOnce(Return(kArbitraryErrorCode));
    return clipboard;
  });

  std::string result =
      SimulatePlatformMessage(&messenger, kClipboardSetDataMessage);
  EXPECT_EQ(result, "[\"Clipboard error\",\"Unable to set clipboard data\",1]");
}

TEST(PlatformHandlerV2Test, PlaySystemSound) {
  LocalTestBinaryMessenger messenger;
  MockPlatformHandler platform_handler(&messenger);

  EXPECT_CALL(platform_handler, SystemSoundPlay("SystemSoundType.alert", _))
      .WillOnce([](const std::string& sound,
                   std::unique_ptr<MethodResult<rapidjson::Document>> result) {
        result->Success();
      });

  std::string result =
      SimulatePlatformMessage(&messenger, kSystemSoundTypeAlertMessage);
  EXPECT_EQ(result, "[null]");
}

TEST(PlatformHandlerV2Test, InitializationComplete) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  std::string result =
      SimulatePlatformMessage(&messenger, kSystemInitializationCompleteMessage);
  EXPECT_EQ(result, "[null]");
}

TEST(PlatformHandlerV2Test, SystemExitApplicationRequired) {
  UINT exit_code = 0;

  LocalTestBinaryMessenger messenger([](const std::string& channel,
                                        const uint8_t* message, size_t size,
                                        BinaryReply reply) {});
  MockPlatformHandler platform_handler(&messenger);

  ON_CALL(platform_handler, QuitApplication)
      .WillByDefault([&exit_code](std::optional<HWND> hwnd,
                                  std::optional<WPARAM> wparam,
                                  std::optional<LPARAM> lparam,
                                  UINT ec) { exit_code = ec; });
  EXPECT_CALL(platform_handler, QuitApplication).Times(1);

  std::string result = SimulatePlatformMessage(
      &messenger, kSystemExitApplicationRequiredMessage);
  EXPECT_EQ(result, "[{\"response\":\"exit\"}]");
  EXPECT_EQ(exit_code, 1u);
}

TEST(PlatformHandlerV2Test, SystemExitApplicationCancelableCancel) {
  bool called_cancel = false;

  LocalTestBinaryMessenger messenger(
      [&called_cancel](const std::string& channel, const uint8_t* message,
                       size_t size, BinaryReply reply) {
        reply(reinterpret_cast<const uint8_t*>(kExitResponseCancelMessage),
              sizeof(kExitResponseCancelMessage) - 1);
        called_cancel = true;
      });
  MockPlatformHandler platform_handler(&messenger);

  EXPECT_CALL(platform_handler, QuitApplication).Times(0);

  std::string result = SimulatePlatformMessage(
      &messenger, kSystemExitApplicationCancelableMessage);
  EXPECT_EQ(result, "[{\"response\":\"cancel\"}]");
  EXPECT_TRUE(called_cancel);
}

TEST(PlatformHandlerV2Test, SystemExitApplicationCancelableExit) {
  bool called_cancel = false;
  UINT exit_code = 0;

  LocalTestBinaryMessenger messenger(
      [&called_cancel](const std::string& channel, const uint8_t* message,
                       size_t size, BinaryReply reply) {
        reply(reinterpret_cast<const uint8_t*>(kExitResponseExitMessage),
              sizeof(kExitResponseExitMessage) - 1);
        called_cancel = true;
      });
  MockPlatformHandler platform_handler(&messenger);

  ON_CALL(platform_handler, QuitApplication)
      .WillByDefault([&exit_code](std::optional<HWND> hwnd,
                                  std::optional<WPARAM> wparam,
                                  std::optional<LPARAM> lparam,
                                  UINT ec) { exit_code = ec; });
  EXPECT_CALL(platform_handler, QuitApplication).Times(1);

  std::string result = SimulatePlatformMessage(
      &messenger, kSystemExitApplicationCancelableMessage);
  EXPECT_EQ(result, "[{\"response\":\"cancel\"}]");
  EXPECT_TRUE(called_cancel);
  EXPECT_EQ(exit_code, 2u);
}

TEST(PlatformHandlerV2Test, RealScopedClipboardSetHasAndGetRoundTrip) {
  LocalTestBinaryMessenger messenger;
  PlatformHandler platform_handler(&messenger);

  // Use Unicode (including non-BMP surrogate pair) to verify unlocked HGLOBAL
  // SetClipboardData(CF_UNICODETEXT, ...) + GetClipboardData round-trip.
  constexpr char kSetUnicodeClipboardMessage[] =
      "{\"method\":\"Clipboard.setData\",\"args\":{\"text\":\"v2-"
      "\xF0\x90\x8D\x85\"}}";
  std::string set_result =
      SimulatePlatformMessage(&messenger, kSetUnicodeClipboardMessage);
  if (set_result == "[\"Clipboard error\",\"Unable to open clipboard\",5]") {
    GTEST_SKIP() << "Clipboard locked by another process (ERROR_ACCESS_DENIED)";
  }
  EXPECT_EQ(set_result, "[null]");

  std::string has_result =
      SimulatePlatformMessage(&messenger, kClipboardHasStringsMessage);
  EXPECT_EQ(has_result, "[{\"value\":true}]");

  std::string get_result =
      SimulatePlatformMessage(&messenger, kClipboardGetDataMessage);
  EXPECT_EQ(get_result, "[{\"text\":\"v2-\xF0\x90\x8D\x85\"}]");
}

TEST(PlatformHandlerV2Test, RequestAppExitIgnoresReplyAfterDestroy) {
  BinaryReply captured_reply;
  LocalTestBinaryMessenger messenger(
      [&captured_reply](const std::string& channel, const uint8_t* message,
                        size_t size, BinaryReply reply) {
        EXPECT_EQ(channel, kChannelName);
        captured_reply = std::move(reply);
      });

  bool quit_called = false;
  auto handler = std::make_unique<PlatformHandler>(
      &messenger,
      [&quit_called](std::optional<HWND>, std::optional<WPARAM>,
                     std::optional<LPARAM>, UINT) { quit_called = true; });

  handler->RequestAppExit(reinterpret_cast<HWND>(0x1234), 0, 0,
                          AppExitType::cancelable, 0);
  ASSERT_TRUE(captured_reply);

  // Destroy PlatformHandler before the framework reply arrives.
  handler.reset();
  captured_reply(reinterpret_cast<const uint8_t*>(kExitResponseExitMessage),
                 sizeof(kExitResponseExitMessage) - 1);
  EXPECT_FALSE(quit_called);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
