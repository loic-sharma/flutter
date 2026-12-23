// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/accessibility/accessibility_plugin.h"

#include <variant>

#include "flutter/fml/logging.h"
#include "flutter/fml/platform/win/wstring_conversion.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_message_codec.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kAccessibilityChannelName[] = "flutter/accessibility";
constexpr char kTypeKey[] = "type";
constexpr char kDataKey[] = "data";
constexpr char kMessageKey[] = "message";
constexpr char kViewIdKey[] = "viewId";

constexpr char kTypeAnnounce[] = "announce";
constexpr char kTypeTooltip[] = "tooltip";

}  // namespace

// static
void AccessibilityPlugin::SetUp(BinaryMessenger* messenger,
                                Delegate* delegate) {
  auto channel = std::make_unique<BasicMessageChannel<EncodableValue>>(
      messenger, kAccessibilityChannelName,
      &StandardMessageCodec::GetInstance());

  auto plugin = std::make_shared<AccessibilityPlugin>(delegate);
  channel->SetMessageHandler([plugin](const EncodableValue& message,
                                      MessageReply<EncodableValue> reply) {
    plugin->HandleMessage(message, std::move(reply));
  });
}

AccessibilityPlugin::AccessibilityPlugin(Delegate* delegate)
    : delegate_(delegate) {}

AccessibilityPlugin::~AccessibilityPlugin() = default;

void AccessibilityPlugin::RegisterWithMessenger(BinaryMessenger* messenger) {
  channel_ = std::make_unique<BasicMessageChannel<EncodableValue>>(
      messenger, kAccessibilityChannelName,
      &StandardMessageCodec::GetInstance());
  channel_->SetMessageHandler([this](const EncodableValue& message,
                                     MessageReply<EncodableValue> reply) {
    HandleMessage(message, std::move(reply));
  });
}

void AccessibilityPlugin::HandleMessage(const EncodableValue& message,
                                        MessageReply<EncodableValue> reply) {
  const auto* message_map = std::get_if<EncodableMap>(&message);
  if (message_map) {
    auto type_it = message_map->find(EncodableValue(kTypeKey));
    if (type_it != message_map->end()) {
      const auto* type = std::get_if<std::string>(&type_it->second);
      if (type) {
        auto data_it = message_map->find(EncodableValue(kDataKey));
        const EncodableMap* data_map =
            data_it != message_map->end()
                ? std::get_if<EncodableMap>(&data_it->second)
                : nullptr;
        if (*type == kTypeAnnounce && data_map) {
          HandleAnnounce(*data_map);
        } else if (*type == kTypeTooltip && data_map) {
          HandleTooltip(*data_map);
        }
      }
    }
  }

  // Always reply with an empty std::monostate EncodableValue, as expected by
  // the framework's BasicMessageChannel<dynamic>.
  reply(EncodableValue(std::monostate{}));
}

void AccessibilityPlugin::HandleAnnounce(const EncodableMap& data) {
  if (!delegate_ || !delegate_->IsSemanticsEnabled()) {
    return;
  }

  auto message_it = data.find(EncodableValue(kMessageKey));
  if (message_it == data.end()) {
    return;
  }
  const auto* message = std::get_if<std::string>(&message_it->second);
  if (!message) {
    return;
  }

  auto view_id_it = data.find(EncodableValue(kViewIdKey));
  if (view_id_it == data.end()) {
    return;
  }
  auto view_id = view_id_it->second.TryGetLongValue();
  if (!view_id.has_value()) {
    FML_LOG(WARNING) << "Invalid viewId in accessibility announce event";
    return;
  }

  delegate_->Announce(view_id.value(), fml::Utf8ToWideString(*message));
}

void AccessibilityPlugin::HandleTooltip(const EncodableMap& data) {
  // Windows UIA/MSAA handles widget tooltips directly through the semantics
  // tree; tooltip channel messages are acknowledged without extra action.
}

}  // namespace windows_embedder
}  // namespace flutter
