// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/plugin_host.h"

#include <algorithm>
#include <utility>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

PluginHost::PluginHost(Engine* engine) {
  messenger_ =
      fml::RefPtr<FlutterDesktopMessenger>(new FlutterDesktopMessenger());
  messenger_->SetEngine(engine);

  plugin_registrar_ = std::make_unique<FlutterDesktopPluginRegistrar>();
  plugin_registrar_->engine = engine;

  messenger_wrapper_ =
      std::make_unique<BinaryMessengerImpl>(messenger_->ToRef());
  message_dispatcher_ =
      std::make_unique<IncomingMessageDispatcher>(messenger_->ToRef());
}

void PluginHost::InitializeInternalRegistrar() {
  if (!internal_plugin_registrar_) {
    internal_plugin_registrar_ =
        std::make_unique<PluginRegistrar>(plugin_registrar_.get());
  }
}

PluginHost::~PluginHost() {
  InvokeDestructionCallbacks();
  InvalidateMessenger();
  internal_plugins_.clear();
}

void PluginHost::AddDestructionCallback(
    FlutterDesktopOnPluginRegistrarDestroyed callback,
    FlutterDesktopPluginRegistrarRef registrar) {
  if (!callback) {
    return;
  }
  auto it = std::find_if(
      destruction_callbacks_.begin(), destruction_callbacks_.end(),
      [callback, registrar](const auto& entry) {
        return entry.first == callback && entry.second == registrar;
      });
  if (it == destruction_callbacks_.end()) {
    destruction_callbacks_.emplace_back(callback, registrar);
  }
}

void PluginHost::InvokeDestructionCallbacks() {
  auto callbacks = std::move(destruction_callbacks_);
  destruction_callbacks_.clear();
  for (const auto& [callback, registrar] : callbacks) {
    callback(registrar);
  }
}

void PluginHost::InvalidateMessenger() {
  if (messenger_) {
    messenger_->SetEngine(nullptr);
  }
}

void PluginHost::HandlePlatformMessage(
    const FlutterPlatformMessage* engine_message) {
  if (!engine_message) {
    return;
  }
  if (engine_message->struct_size != sizeof(FlutterPlatformMessage)) {
    FML_LOG(ERROR) << "Invalid message size received. Expected: "
                   << sizeof(FlutterPlatformMessage) << " but received "
                   << engine_message->struct_size;
    return;
  }

  FlutterDesktopMessage message = {};
  message.struct_size = sizeof(message);
  message.channel = engine_message->channel;
  message.message = engine_message->message;
  message.message_size = engine_message->message_size;
  message.response_handle = engine_message->response_handle;

  message_dispatcher_->HandleMessage(message, [] {}, [] {});
}

}  // namespace windows_embedder
}  // namespace flutter
