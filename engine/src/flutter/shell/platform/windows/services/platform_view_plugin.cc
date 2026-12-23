// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/platform_view_plugin.h"

#include <variant>

#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kChannelName[] = "flutter/platform_views";
constexpr char kCreateMethod[] = "create";
constexpr char kFocusMethod[] = "focus";
constexpr char kViewTypeParameter[] = "viewType";
constexpr char kIdParameter[] = "id";
constexpr char kDirectionParameter[] = "direction";
constexpr char kFocusParameter[] = "focus";

}  // namespace

PlatformViewPlugin::PlatformViewPlugin(PlatformTaskRunner* task_runner)
    : PlatformViewManager(task_runner) {}

PlatformViewPlugin::PlatformViewPlugin(BinaryMessenger* messenger,
                                       PlatformTaskRunner* task_runner)
    : PlatformViewManager(task_runner) {
  if (messenger) {
    RegisterWithMessenger(messenger);
  }
}

PlatformViewPlugin::~PlatformViewPlugin() = default;

void PlatformViewPlugin::RegisterWithMessenger(BinaryMessenger* messenger) {
  channel_ = std::make_unique<MethodChannel<EncodableValue>>(
      messenger, kChannelName, &StandardMethodCodec::GetInstance());
  channel_->SetMethodCallHandler(
      [this](const MethodCall<EncodableValue>& call,
             std::unique_ptr<MethodResult<EncodableValue>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

void PlatformViewPlugin::HandleMethodCall(
    const MethodCall<EncodableValue>& call,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  const EncodableMap* args =
      call.arguments() ? std::get_if<EncodableMap>(call.arguments()) : nullptr;

  if (call.method_name() == kCreateMethod) {
    if (!args) {
      result->Error("AddPlatformView", "Expected map arguments");
      return;
    }
    HandleCreate(*args, std::move(result));
    return;
  }

  if (call.method_name() == kFocusMethod) {
    if (!args) {
      result->Error("FocusPlatformView", "Expected map arguments");
      return;
    }
    HandleFocus(*args, std::move(result));
    return;
  }

  result->NotImplemented();
}

void PlatformViewPlugin::HandleCreate(
    const EncodableMap& args,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  auto type_it = args.find(EncodableValue(kViewTypeParameter));
  if (type_it == args.end()) {
    result->Error("AddPlatformView", "Parameter viewType is required");
    return;
  }
  const auto* type = std::get_if<std::string>(&type_it->second);
  if (!type) {
    result->Error("AddPlatformView", "Parameter viewType must be a string");
    return;
  }

  auto id_it = args.find(EncodableValue(kIdParameter));
  if (id_it == args.end()) {
    result->Error("AddPlatformView", "Parameter id is required");
    return;
  }
  auto id = id_it->second.TryGetLongValue();
  if (!id.has_value()) {
    result->Error("AddPlatformView", "Parameter id must be an integer");
    return;
  }

  if (AddPlatformView(id.value(), *type)) {
    result->Success();
  } else {
    result->Error("AddPlatformView", "Failed to add platform view");
  }
}

void PlatformViewPlugin::HandleFocus(
    const EncodableMap& args,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  auto id_it = args.find(EncodableValue(kIdParameter));
  if (id_it == args.end()) {
    result->Error("FocusPlatformView", "Parameter id is required");
    return;
  }
  auto id = id_it->second.TryGetLongValue();
  if (!id.has_value()) {
    result->Error("FocusPlatformView", "Parameter id must be an integer");
    return;
  }

  auto direction_it = args.find(EncodableValue(kDirectionParameter));
  if (direction_it == args.end()) {
    result->Error("FocusPlatformView", "Parameter direction is required");
    return;
  }
  auto direction = direction_it->second.TryGetLongValue();
  if (!direction.has_value()) {
    result->Error("FocusPlatformView",
                  "Parameter direction must be an integer");
    return;
  }

  auto focus_it = args.find(EncodableValue(kFocusParameter));
  if (focus_it == args.end()) {
    result->Error("FocusPlatformView", "Parameter focus is required");
    return;
  }
  const auto* focus = std::get_if<bool>(&focus_it->second);
  if (!focus) {
    result->Error("FocusPlatformView", "Parameter focus must be a bool");
    return;
  }

  if (FocusPlatformView(id.value(),
                        static_cast<FocusChangeDirection>(direction.value()),
                        *focus)) {
    result->Success();
  } else {
    result->Error("FocusPlatformView", "Failed to focus platform view");
  }
}

}  // namespace windows_embedder
}  // namespace flutter
