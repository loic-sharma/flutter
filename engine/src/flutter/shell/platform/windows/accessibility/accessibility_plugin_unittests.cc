// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/accessibility/accessibility_plugin.h"

#include <memory>
#include <string>
#include <variant>

#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_message_codec.h"
#include "flutter/shell/platform/windows/testing/test_binary_messenger.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;

constexpr char kAccessibilityChannelName[] = "flutter/accessibility";

class MockAccessibilityDelegate : public AccessibilityPlugin::Delegate {
 public:
  MOCK_METHOD(bool, IsSemanticsEnabled, (), (const, override));
  MOCK_METHOD(void,
              Announce,
              (FlutterViewId view_id, const std::wstring& message),
              (override));
};

}  // namespace

class AccessibilityPluginTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ON_CALL(delegate_, IsSemanticsEnabled())
        .WillByDefault(::testing::Return(true));
    plugin_ = std::make_unique<AccessibilityPlugin>(&delegate_);
    plugin_->RegisterWithMessenger(&messenger_);
  }

  bool SendMessage(const EncodableValue& message,
                   EncodableValue* decoded_reply = nullptr) {
    auto encoded = StandardMessageCodec::GetInstance().EncodeMessage(message);
    bool replied = false;
    bool handled = messenger_.SimulateEngineMessage(
        kAccessibilityChannelName, encoded->data(), encoded->size(),
        [&](const uint8_t* reply, size_t reply_size) {
          replied = true;
          if (decoded_reply) {
            auto value = StandardMessageCodec::GetInstance().DecodeMessage(
                reply, reply_size);
            if (value) {
              *decoded_reply = *value;
            }
          }
        });
    EXPECT_TRUE(handled);
    return replied;
  }

  bool SendAnnounceMessage(const std::string& message,
                           EncodableValue view_id,
                           EncodableValue* decoded_reply = nullptr) {
    EncodableMap data;
    data[EncodableValue{"message"}] = EncodableValue{message};
    data[EncodableValue{"viewId"}] = std::move(view_id);

    EncodableMap msg;
    msg[EncodableValue{"type"}] = EncodableValue{"announce"};
    msg[EncodableValue{"data"}] = EncodableValue{data};

    return SendMessage(EncodableValue{msg}, decoded_reply);
  }

  ::testing::NiceMock<MockAccessibilityDelegate> delegate_;
  TestBinaryMessenger messenger_;
  std::unique_ptr<AccessibilityPlugin> plugin_;
};

TEST_F(AccessibilityPluginTest, AnnounceWithInt32ViewId) {
  EXPECT_CALL(delegate_, Announce(0, ::testing::Eq(L"Hello"))).Times(1);

  EncodableValue reply{false};
  EXPECT_TRUE(SendAnnounceMessage("Hello", EncodableValue{int32_t{0}}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

TEST_F(AccessibilityPluginTest, AnnounceWithInt64ViewId) {
  EXPECT_CALL(delegate_, Announce(42, ::testing::Eq(L"Hello World"))).Times(1);

  EncodableValue reply{false};
  EXPECT_TRUE(
      SendAnnounceMessage("Hello World", EncodableValue{int64_t{42}}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

TEST_F(AccessibilityPluginTest, AnnounceIgnoredWhenSemanticsDisabled) {
  EXPECT_CALL(delegate_, IsSemanticsEnabled())
      .WillOnce(::testing::Return(false));
  EXPECT_CALL(delegate_, Announce(_, _)).Times(0);

  EncodableValue reply{false};
  EXPECT_TRUE(
      SendAnnounceMessage("Hidden", EncodableValue{int32_t{0}}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

TEST_F(AccessibilityPluginTest, AnnounceWithInvalidViewIdType) {
  EXPECT_CALL(delegate_, Announce(_, _)).Times(0);

  EncodableValue reply{false};
  EXPECT_TRUE(SendAnnounceMessage("Hello", EncodableValue{"invalid"}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

TEST_F(AccessibilityPluginTest, AnnounceWithMissingMessage) {
  EXPECT_CALL(delegate_, Announce(_, _)).Times(0);

  EncodableMap data;
  data[EncodableValue{"viewId"}] = EncodableValue{int32_t{0}};

  EncodableMap msg;
  msg[EncodableValue{"type"}] = EncodableValue{"announce"};
  msg[EncodableValue{"data"}] = EncodableValue{data};

  EncodableValue reply{false};
  EXPECT_TRUE(SendMessage(EncodableValue{msg}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

TEST_F(AccessibilityPluginTest, TooltipRepliesWithEmptyValue) {
  EXPECT_CALL(delegate_, Announce(_, _)).Times(0);

  EncodableMap data;
  data[EncodableValue{"message"}] = EncodableValue{"Helpful tooltip"};

  EncodableMap msg;
  msg[EncodableValue{"type"}] = EncodableValue{"tooltip"};
  msg[EncodableValue{"data"}] = EncodableValue{data};

  EncodableValue reply{false};
  EXPECT_TRUE(SendMessage(EncodableValue{msg}, &reply));
  EXPECT_TRUE(std::holds_alternative<std::monostate>(reply));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
