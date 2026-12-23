// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/platform_view_plugin.h"

#include <memory>
#include <string>

#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_call.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"
#include "flutter/shell/platform/windows/testing/mock_platform_view_manager.h"
#include "flutter/shell/platform/windows/testing/test_binary_messenger.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

constexpr char kPlatformViewsChannelName[] = "flutter/platform_views";

struct FactoryCapture {
  bool called = false;
  PlatformViewId id = -1;
  std::string type;
  HWND parent = nullptr;
  HWND result = reinterpret_cast<HWND>(0x1234);
};

HWND TestPlatformViewFactory(
    const FlutterPlatformViewCreationParameters* params) {
  auto* capture = static_cast<FactoryCapture*>(params->user_data);
  capture->called = true;
  capture->id = params->platform_view_id;
  capture->type = params->platform_view_type;
  capture->parent = params->parent_window;
  return capture->result;
}

}  // namespace

class PlatformViewPluginTest : public ::testing::Test {
 protected:
  void SetUp() override {
    plugin_ = std::make_unique<PlatformViewPlugin>(&messenger_, nullptr);
  }

  bool SendMethodCall(const std::string& method,
                      const EncodableValue& args,
                      bool* expect_success = nullptr) {
    MethodCall<EncodableValue> call(method,
                                    std::make_unique<EncodableValue>(args));
    auto encoded = StandardMethodCodec::GetInstance().EncodeMethodCall(call);
    bool replied = false;
    bool handled = messenger_.SimulateEngineMessage(
        kPlatformViewsChannelName, encoded->data(), encoded->size(),
        [&](const uint8_t* reply, size_t reply_size) {
          replied = true;
          if (expect_success) {
            // StandardMethodCodec envelope byte 0: 0 = Success, 1 = Error.
            *expect_success = reply_size > 0 && reply[0] == 0;
          }
        });
    EXPECT_TRUE(handled);
    return replied;
  }

  TestBinaryMessenger messenger_;
  std::unique_ptr<PlatformViewPlugin> plugin_;
};

TEST_F(PlatformViewPluginTest, RegisterAddInstantiateAndLookupView) {
  FactoryCapture capture;
  FlutterPlatformViewTypeEntry entry = {};
  entry.struct_size = sizeof(FlutterPlatformViewTypeEntry);
  entry.factory = TestPlatformViewFactory;
  entry.user_data = &capture;

  plugin_->RegisterPlatformViewType("native-widget", entry);
  EXPECT_TRUE(plugin_->HasPlatformViewType("native-widget"));

  EncodableMap args;
  args[EncodableValue{"viewType"}] = EncodableValue{"native-widget"};
  args[EncodableValue{"id"}] = EncodableValue{int32_t{7}};

  bool success = false;
  EXPECT_TRUE(SendMethodCall("create", EncodableValue{args}, &success));
  EXPECT_TRUE(success);
  EXPECT_TRUE(plugin_->HasPlatformView(7));
  EXPECT_FALSE(plugin_->GetNativeHandleForId(7).has_value());

  HWND parent = reinterpret_cast<HWND>(0x5678);
  plugin_->InstantiatePlatformView(7, parent);
  EXPECT_TRUE(capture.called);
  EXPECT_EQ(capture.id, 7);
  EXPECT_EQ(capture.type, "native-widget");
  EXPECT_EQ(capture.parent, parent);

  auto handle = plugin_->GetNativeHandleForId(7);
  ASSERT_TRUE(handle.has_value());
  EXPECT_EQ(*handle, capture.result);
}

TEST_F(PlatformViewPluginTest, CreateFailsForUnregisteredType) {
  EncodableMap args;
  args[EncodableValue{"viewType"}] = EncodableValue{"missing-type"};
  args[EncodableValue{"id"}] = EncodableValue{int32_t{1}};

  bool success = true;
  EXPECT_TRUE(SendMethodCall("create", EncodableValue{args}, &success));
  EXPECT_FALSE(success);
  EXPECT_FALSE(plugin_->HasPlatformView(1));
}

TEST_F(PlatformViewPluginTest, CreateFailsWhenMissingParameters) {
  EncodableMap args;
  args[EncodableValue{"id"}] = EncodableValue{int32_t{1}};

  bool success = true;
  EXPECT_TRUE(SendMethodCall("create", EncodableValue{args}, &success));
  EXPECT_FALSE(success);
}

TEST_F(PlatformViewPluginTest,
       FocusPlatformViewValidatesAndSucceedsForTrackedId) {
  FactoryCapture capture;
  FlutterPlatformViewTypeEntry entry = {};
  entry.struct_size = sizeof(FlutterPlatformViewTypeEntry);
  entry.factory = TestPlatformViewFactory;
  entry.user_data = &capture;
  plugin_->RegisterPlatformViewType("native-widget", entry);

  EncodableMap create_args;
  create_args[EncodableValue{"viewType"}] = EncodableValue{"native-widget"};
  create_args[EncodableValue{"id"}] = EncodableValue{int32_t{3}};
  bool create_success = false;
  ASSERT_TRUE(
      SendMethodCall("create", EncodableValue{create_args}, &create_success));
  ASSERT_TRUE(create_success);

  EncodableMap focus_args;
  focus_args[EncodableValue{"id"}] = EncodableValue{int32_t{3}};
  focus_args[EncodableValue{"direction"}] =
      EncodableValue{static_cast<int32_t>(FocusChangeDirection::kForward)};
  focus_args[EncodableValue{"focus"}] = EncodableValue{false};

  bool focus_success = false;
  EXPECT_TRUE(
      SendMethodCall("focus", EncodableValue{focus_args}, &focus_success));
  EXPECT_TRUE(focus_success);

  // Unknown platform view id fails.
  focus_args[EncodableValue{"id"}] = EncodableValue{int32_t{99}};
  EXPECT_TRUE(
      SendMethodCall("focus", EncodableValue{focus_args}, &focus_success));
  EXPECT_FALSE(focus_success);
}

TEST(MockPlatformViewManagerTest, DispatchesChannelCallsToMockMethods) {
  TestBinaryMessenger messenger;
  MockPlatformViewManager manager(&messenger, nullptr);

  EXPECT_CALL(manager, AddPlatformView(5, std::string_view("webview")))
      .WillOnce(::testing::Return(true));
  EXPECT_CALL(manager,
              FocusPlatformView(5, FocusChangeDirection::kBackward, true))
      .WillOnce(::testing::Return(true));

  EncodableMap create_args;
  create_args[EncodableValue{"viewType"}] = EncodableValue{"webview"};
  create_args[EncodableValue{"id"}] = EncodableValue{int32_t{5}};
  MethodCall<EncodableValue> create_call(
      "create", std::make_unique<EncodableValue>(create_args));
  auto create_bytes =
      StandardMethodCodec::GetInstance().EncodeMethodCall(create_call);
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kPlatformViewsChannelName, create_bytes->data(), create_bytes->size(),
      [](const uint8_t*, size_t) {}));

  EncodableMap focus_args;
  focus_args[EncodableValue{"id"}] = EncodableValue{int32_t{5}};
  focus_args[EncodableValue{"direction"}] =
      EncodableValue{static_cast<int32_t>(FocusChangeDirection::kBackward)};
  focus_args[EncodableValue{"focus"}] = EncodableValue{true};
  MethodCall<EncodableValue> focus_call(
      "focus", std::make_unique<EncodableValue>(focus_args));
  auto focus_bytes =
      StandardMethodCodec::GetInstance().EncodeMethodCall(focus_call);
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kPlatformViewsChannelName, focus_bytes->data(), focus_bytes->size(),
      [](const uint8_t*, size_t) {}));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
