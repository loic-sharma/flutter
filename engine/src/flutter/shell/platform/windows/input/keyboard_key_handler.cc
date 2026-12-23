// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_key_handler.h"

#include <string>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/standard_method_codec.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr size_t kMaxPendingEvents = 1000;
constexpr char kChannelName[] = "flutter/keyboard";
constexpr char kGetKeyboardStateMethod[] = "getKeyboardState";

}  // namespace

KeyboardKeyHandler::KeyboardKeyHandlerDelegate::~KeyboardKeyHandlerDelegate() =
    default;

KeyboardKeyHandler::KeyboardKeyHandler(flutter::BinaryMessenger* messenger)
    : last_sequence_id_(1),
      channel_(std::make_unique<MethodChannel<EncodableValue>>(
          messenger,
          kChannelName,
          &StandardMethodCodec::GetInstance())),
      alive_flag_(std::make_shared<bool>(true)) {}

KeyboardKeyHandler::~KeyboardKeyHandler() {
  *alive_flag_ = false;
}

void KeyboardKeyHandler::InitKeyboardChannel() {
  channel_->SetMethodCallHandler(
      [this](const MethodCall<EncodableValue>& call,
             std::unique_ptr<MethodResult<EncodableValue>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

void KeyboardKeyHandler::HandleMethodCall(
    const MethodCall<EncodableValue>& method_call,
    std::unique_ptr<MethodResult<EncodableValue>> result) {
  const std::string& method = method_call.method_name();
  if (method.compare(kGetKeyboardStateMethod) == 0) {
    EncodableMap value;
    const auto pressed_state = GetPressedState();
    for (const auto& pressed_key : pressed_state) {
      EncodableValue physical_value(static_cast<long long>(pressed_key.first));
      EncodableValue logical_value(static_cast<long long>(pressed_key.second));
      value[physical_value] = logical_value;
    }
    result->Success(EncodableValue(value));
  } else {
    result->NotImplemented();
  }
}

void KeyboardKeyHandler::AddDelegate(
    std::unique_ptr<KeyboardKeyHandlerDelegate> delegate) {
  delegates_.push_back(std::move(delegate));
}

void KeyboardKeyHandler::SyncModifiersIfNeeded(int modifiers_state) {
  if (delegates_.empty()) {
    return;
  }
  // Only call SyncModifiersIfNeeded on the key embedder handler (first).
  delegates_.front()->SyncModifiersIfNeeded(modifiers_state);
}

std::map<uint64_t, uint64_t> KeyboardKeyHandler::GetPressedState() {
  if (delegates_.empty()) {
    return {};
  }
  // The embedder responder is the first element in delegates_.
  return delegates_.front()->GetPressedState();
}

void KeyboardKeyHandler::KeyboardHook(int key,
                                      int scancode,
                                      int action,
                                      char32_t character,
                                      bool extended,
                                      bool was_down,
                                      KeyEventCallback callback) {
  if (delegates_.empty()) {
    callback(false);
    return;
  }

  auto incoming = std::make_unique<PendingEvent>();
  const uint64_t sequence_id = ++last_sequence_id_;
  incoming->sequence_id = sequence_id;
  incoming->unreplied = delegates_.size();
  incoming->any_handled = false;
  incoming->callback = std::move(callback);

  if (pending_responds_.size() > kMaxPendingEvents) {
    FML_LOG(ERROR)
        << "There are " << pending_responds_.size()
        << " keyboard events that have not yet received a response from the "
        << "framework. Are responses being sent?";
  }
  pending_responds_.push_back(std::move(incoming));

  std::weak_ptr<bool> alive_weak = alive_flag_;
  for (const auto& delegate : delegates_) {
    delegate->KeyboardHook(key, scancode, action, character, extended, was_down,
                           [sequence_id, this, alive_weak](bool handled) {
                             if (alive_weak.expired() || !*alive_weak.lock()) {
                               return;
                             }
                             ResolvePendingEvent(sequence_id, handled);
                           });
  }
}

void KeyboardKeyHandler::ResolvePendingEvent(uint64_t sequence_id,
                                             bool handled) {
  for (auto iter = pending_responds_.begin(); iter != pending_responds_.end();
       ++iter) {
    if ((*iter)->sequence_id == sequence_id) {
      PendingEvent& event = **iter;
      event.any_handled = event.any_handled || handled;
      FML_DCHECK(event.unreplied > 0)
          << "Pending events must have unreplied count > 0";
      event.unreplied -= 1;
      if (event.unreplied == 0) {
        std::unique_ptr<PendingEvent> event_ptr = std::move(*iter);
        pending_responds_.erase(iter);
        event_ptr->callback(event_ptr->any_handled);
      }
      return;
    }
  }
  FML_LOG(FATAL) << "Could not find pending key event for sequence ID "
                 << sequence_id;
}

}  // namespace windows_embedder
}  // namespace flutter
