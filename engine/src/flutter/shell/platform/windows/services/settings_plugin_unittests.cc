// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/settings_plugin.h"

#include <functional>
#include <map>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "rapidjson/document.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

class LocalTestBinaryMessenger : public BinaryMessenger {
 public:
  using SendHandler = std::function<void(const std::string& channel,
                                         const uint8_t* message,
                                         size_t message_size,
                                         BinaryReply reply)>;

  explicit LocalTestBinaryMessenger(SendHandler send_handler = nullptr)
      : send_handler_(std::move(send_handler)) {}
  ~LocalTestBinaryMessenger() override = default;

  void Send(const std::string& channel,
            const uint8_t* message,
            size_t message_size,
            BinaryReply reply) const override {
    if (send_handler_) {
      send_handler_(channel, message, message_size, reply);
    }
  }

  void SetMessageHandler(const std::string& channel,
                         BinaryMessageHandler handler) override {}

 private:
  SendHandler send_handler_;

  FML_DISALLOW_COPY_AND_ASSIGN(LocalTestBinaryMessenger);
};

class MockSettingsPlugin : public SettingsPlugin {
 public:
  explicit MockSettingsPlugin(BinaryMessenger* messenger,
                              PlatformTaskRunner* task_runner)
      : SettingsPlugin(messenger, task_runner) {}

  ~MockSettingsPlugin() override = default;

  bool is_high_contrast() const { return is_high_contrast_; }

  MOCK_METHOD(bool, GetAlwaysUse24HourFormat, (), (override));
  MOCK_METHOD(float, GetTextScaleFactor, (), (override));
  MOCK_METHOD(PlatformBrightness, GetPreferredBrightness, (), (override));

  MOCK_METHOD(void, WatchPreferredBrightnessChanged, (), (override));
  MOCK_METHOD(void, WatchTextScaleFactorChanged, (), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockSettingsPlugin);
};

}  // namespace

TEST(SettingsPluginV2Test, SendSettingsSendsMessage) {
  bool message_is_sent = false;
  LocalTestBinaryMessenger messenger(
      [&message_is_sent](const std::string& channel, const uint8_t* message,
                         size_t message_size, BinaryReply reply) {
        EXPECT_EQ(channel, "flutter/settings");
        message_is_sent = true;
      });
  ::testing::NiceMock<MockSettingsPlugin> settings_plugin(&messenger, nullptr);

  settings_plugin.SendSettings();

  EXPECT_TRUE(message_is_sent);
}

TEST(SettingsPluginV2Test, SendSettingsGetsSettings) {
  LocalTestBinaryMessenger messenger;
  ::testing::NiceMock<MockSettingsPlugin> settings_plugin(&messenger, nullptr);

  EXPECT_CALL(settings_plugin, GetAlwaysUse24HourFormat).Times(1);
  EXPECT_CALL(settings_plugin, GetTextScaleFactor).Times(1);
  EXPECT_CALL(settings_plugin, GetPreferredBrightness).Times(1);

  settings_plugin.SendSettings();
}

TEST(SettingsPluginV2Test, StartWatchingStartsWatchingChanges) {
  LocalTestBinaryMessenger messenger;
  ::testing::NiceMock<MockSettingsPlugin> settings_plugin(&messenger, nullptr);

  EXPECT_CALL(settings_plugin, WatchPreferredBrightnessChanged).Times(1);
  EXPECT_CALL(settings_plugin, WatchTextScaleFactorChanged).Times(1);

  settings_plugin.StartWatching();
  settings_plugin.StopWatching();
  // Calling StopWatching twice must be safe (no double RegCloseKey).
  settings_plugin.StopWatching();
}

TEST(SettingsPluginV2Test, HighContrastModeHonored) {
  int times = 0;
  LocalTestBinaryMessenger messenger(
      [&times](const std::string& channel, const uint8_t* message,
               size_t message_size, BinaryReply reply) {
        ASSERT_EQ(channel, "flutter/settings");
        ++times;
      });
  ::testing::NiceMock<MockSettingsPlugin> settings_plugin(&messenger, nullptr);

  settings_plugin.UpdateHighContrastMode(true);
  EXPECT_TRUE(settings_plugin.is_high_contrast());

  settings_plugin.UpdateHighContrastMode(false);
  EXPECT_FALSE(settings_plugin.is_high_contrast());

  EXPECT_EQ(times, 2);
}

TEST(SettingsPluginV2Test, SendSettingsEncodesExpectedJsonFields) {
  std::string payload;
  LocalTestBinaryMessenger messenger(
      [&payload](const std::string& channel, const uint8_t* message,
                 size_t message_size, BinaryReply /*reply*/) {
        EXPECT_EQ(channel, "flutter/settings");
        payload.assign(reinterpret_cast<const char*>(message), message_size);
      });
  SettingsPlugin settings_plugin(&messenger, nullptr);
  settings_plugin.SendSettings();

  rapidjson::Document doc;
  doc.Parse(payload.c_str(), payload.size());
  ASSERT_FALSE(doc.HasParseError());
  ASSERT_TRUE(doc.IsObject());
  ASSERT_TRUE(doc.HasMember("alwaysUse24HourFormat"));
  EXPECT_TRUE(doc["alwaysUse24HourFormat"].IsBool());
  ASSERT_TRUE(doc.HasMember("textScaleFactor"));
  EXPECT_TRUE(doc["textScaleFactor"].IsNumber());
  ASSERT_TRUE(doc.HasMember("platformBrightness"));
  EXPECT_TRUE(doc["platformBrightness"].IsString());
  const std::string brightness = doc["platformBrightness"].GetString();
  EXPECT_TRUE(brightness == "light" || brightness == "dark");
}

TEST(SettingsPluginV2Test, RealWatcherStartStopAndShutdownSafety) {
  PlatformTaskRunner task_runner([]() -> uint64_t { return 0; },
                                 [](const FlutterTask*) {});
  LocalTestBinaryMessenger messenger;

  {
    SettingsPlugin plugin(&messenger, &task_runner);
    plugin.StartWatching();
    plugin.StartWatching();
    plugin.SendSettings();
    plugin.StopWatching();
    plugin.StopWatching();
    // Restarting after StopWatching must refresh alive_ cleanly.
    plugin.StartWatching();
    plugin.StopWatching();
  }

  // Destroy task_runner before SettingsPlugin to verify shutdown order safety.
  auto plugin2 = std::make_unique<SettingsPlugin>(&messenger, &task_runner);
  plugin2->StartWatching();
  task_runner.Shutdown();
  plugin2->StopWatching();
  plugin2.reset();
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
