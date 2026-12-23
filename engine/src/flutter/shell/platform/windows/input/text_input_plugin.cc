// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/text_input_plugin.h"

#include <windows.h>

#include <cstdint>
#include <sstream>
#include <utility>

#include "flutter/fml/string_conversion.h"
#include "flutter/shell/platform/common/json_method_codec.h"
#include "flutter/shell/platform/common/text_editing_delta.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kSetEditingStateMethod[] = "TextInput.setEditingState";
constexpr char kClearClientMethod[] = "TextInput.clearClient";
constexpr char kSetClientMethod[] = "TextInput.setClient";
constexpr char kShowMethod[] = "TextInput.show";
constexpr char kHideMethod[] = "TextInput.hide";
constexpr char kSetMarkedTextRect[] = "TextInput.setMarkedTextRect";
constexpr char kSetEditableSizeAndTransform[] =
    "TextInput.setEditableSizeAndTransform";

constexpr char kMultilineInputType[] = "TextInputType.multiline";

constexpr char kUpdateEditingStateMethod[] =
    "TextInputClient.updateEditingState";
constexpr char kUpdateEditingStateWithDeltasMethod[] =
    "TextInputClient.updateEditingStateWithDeltas";
constexpr char kPerformActionMethod[] = "TextInputClient.performAction";

constexpr char kDeltaOldTextKey[] = "oldText";
constexpr char kDeltaTextKey[] = "deltaText";
constexpr char kDeltaStartKey[] = "deltaStart";
constexpr char kDeltaEndKey[] = "deltaEnd";
constexpr char kDeltasKey[] = "deltas";
constexpr char kEnableDeltaModel[] = "enableDeltaModel";
constexpr char kTextInputAction[] = "inputAction";
constexpr char kViewId[] = "viewId";
constexpr char kTextInputType[] = "inputType";
constexpr char kTextInputTypeName[] = "name";
constexpr char kComposingBaseKey[] = "composingBase";
constexpr char kComposingExtentKey[] = "composingExtent";
constexpr char kSelectionAffinityKey[] = "selectionAffinity";
constexpr char kAffinityDownstream[] = "TextAffinity.downstream";
constexpr char kSelectionBaseKey[] = "selectionBase";
constexpr char kSelectionExtentKey[] = "selectionExtent";
constexpr char kSelectionIsDirectionalKey[] = "selectionIsDirectional";
constexpr char kTextKey[] = "text";
constexpr char kXKey[] = "x";
constexpr char kYKey[] = "y";
constexpr char kWidthKey[] = "width";
constexpr char kHeightKey[] = "height";
constexpr char kTransformKey[] = "transform";

constexpr char kChannelName[] = "flutter/textinput";

constexpr char kBadArgumentError[] = "Bad Arguments";
constexpr char kInternalConsistencyError[] = "Internal Consistency Error";

constexpr char kInputActionNewline[] = "TextInputAction.newline";

}  // namespace

TextInputPlugin::TextInputPlugin(flutter::BinaryMessenger* messenger,
                                 Engine* engine,
                                 ViewDelegate* view_delegate)
    : channel_(std::make_unique<flutter::MethodChannel<rapidjson::Document>>(
          messenger,
          kChannelName,
          &flutter::JsonMethodCodec::GetInstance())),
      engine_(engine),
      view_delegate_(view_delegate) {
  channel_->SetMethodCallHandler(
      [this](
          const flutter::MethodCall<rapidjson::Document>& call,
          std::unique_ptr<flutter::MethodResult<rapidjson::Document>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

TextInputPlugin::~TextInputPlugin() = default;

void TextInputPlugin::TextHook(const std::u16string& text) {
  if (active_model_ == nullptr) {
    return;
  }
  const std::u16string text_before_change =
      fml::Utf8ToUtf16(active_model_->GetText());
  const TextRange selection_before_change = active_model_->selection();
  active_model_->AddText(text);

  if (enable_delta_model_) {
    TextEditingDelta delta(text_before_change, selection_before_change, text);
    SendStateUpdateWithDelta(*active_model_, &delta);
  } else {
    SendStateUpdate(*active_model_);
  }
}

void TextInputPlugin::KeyboardHook(int key,
                                   int scancode,
                                   int action,
                                   char32_t character,
                                   bool extended,
                                   bool was_down) {
  if (active_model_ == nullptr) {
    return;
  }
  if (action == WM_KEYDOWN || action == WM_SYSKEYDOWN) {
    switch (key) {
      case VK_RETURN:
        EnterPressed(active_model_.get());
        break;
      default:
        break;
    }
  }
}

void TextInputPlugin::ComposeBeginHook() {
  if (active_model_ == nullptr) {
    return;
  }
  active_model_->BeginComposing();
  if (enable_delta_model_) {
    const std::string text = active_model_->GetText();
    TextEditingDelta delta(text);
    SendStateUpdateWithDelta(*active_model_, &delta);
  } else {
    SendStateUpdate(*active_model_);
  }
}

void TextInputPlugin::ComposeCommitHook() {
  if (active_model_ == nullptr) {
    return;
  }
  active_model_->CommitComposing();
  // Do not trigger SendStateUpdate here: commit is immediately followed by
  // ComposeChangeHook or ComposeEndHook.
}

void TextInputPlugin::ComposeEndHook() {
  if (active_model_ == nullptr) {
    return;
  }
  active_model_->CommitComposing();
  active_model_->EndComposing();
  if (enable_delta_model_) {
    const std::string text = active_model_->GetText();
    TextEditingDelta delta(text);
    SendStateUpdateWithDelta(*active_model_, &delta);
  } else {
    SendStateUpdate(*active_model_);
  }
}

void TextInputPlugin::ComposeChangeHook(const std::u16string& text,
                                        int cursor_pos) {
  if (active_model_ == nullptr) {
    return;
  }
  // Re-enter composing if an IME continues updating after client swap or
  // compose end (https://github.com/flutter/flutter/issues/191196).
  if (!active_model_->composing()) {
    active_model_->BeginComposing();
  }
  const std::string text_before_change = active_model_->GetText();
  const TextRange composing_before_change = active_model_->composing_range();
  active_model_->AddText(text);
  active_model_->UpdateComposingText(text, TextRange(cursor_pos, cursor_pos));
  if (enable_delta_model_) {
    TextEditingDelta delta(fml::Utf8ToUtf16(text_before_change),
                           composing_before_change, text);
    SendStateUpdateWithDelta(*active_model_, &delta);
  } else {
    SendStateUpdate(*active_model_);
  }
}

bool TextInputPlugin::HasView(FlutterViewId view_id) const {
  if (view_delegate_ != nullptr) {
    return view_delegate_->HasView(view_id);
  }
  return engine_ != nullptr && engine_->view(view_id) != nullptr;
}

void TextInputPlugin::NotifyCursorRectUpdated(FlutterViewId view_id,
                                              const Rect& rect) {
  if (view_delegate_ != nullptr) {
    view_delegate_->OnCursorRectUpdated(view_id, rect);
  }
}

void TextInputPlugin::NotifyResetImeComposing(FlutterViewId view_id) {
  if (view_delegate_ != nullptr) {
    view_delegate_->OnResetImeComposing(view_id);
  }
}

void TextInputPlugin::HandleMethodCall(
    const flutter::MethodCall<rapidjson::Document>& method_call,
    std::unique_ptr<flutter::MethodResult<rapidjson::Document>> result) {
  const std::string& method = method_call.method_name();

  if (method.compare(kShowMethod) == 0 || method.compare(kHideMethod) == 0) {
    // These methods are no-ops.
  } else if (method.compare(kClearClientMethod) == 0) {
    if (!HasView(view_id_)) {
      std::stringstream ss;
      ss << "Text input is not available because view with view_id=" << view_id_
         << " cannot be found";
      result->Error(kInternalConsistencyError, ss.str());
      return;
    }
    if (active_model_ != nullptr && active_model_->composing()) {
      active_model_->CommitComposing();
      active_model_->EndComposing();
      SendStateUpdate(*active_model_);
    }
    NotifyResetImeComposing(view_id_);
    active_model_ = nullptr;
  } else if (method.compare(kSetClientMethod) == 0) {
    if (!method_call.arguments() || method_call.arguments()->IsNull()) {
      result->Error(kBadArgumentError, "Method invoked without args");
      return;
    }
    const rapidjson::Document& args = *method_call.arguments();
    if (!args.IsArray() || args.Size() < 2) {
      result->Error(kBadArgumentError, "Method invoked without args");
      return;
    }

    const rapidjson::Value& client_id_json = args[0];
    const rapidjson::Value& client_config = args[1];
    if (client_id_json.IsNull() || !client_id_json.IsInt()) {
      result->Error(kBadArgumentError, "Could not set client, ID is null.");
      return;
    }
    if (client_config.IsNull() || !client_config.IsObject()) {
      result->Error(kBadArgumentError,
                    "Could not set client, missing arguments.");
      return;
    }
    client_id_ = client_id_json.GetInt();
    enable_delta_model_ = false;
    auto enable_delta_model_json = client_config.FindMember(kEnableDeltaModel);
    if (enable_delta_model_json != client_config.MemberEnd() &&
        enable_delta_model_json->value.IsBool()) {
      enable_delta_model_ = enable_delta_model_json->value.GetBool();
    }
    auto view_id_json = client_config.FindMember(kViewId);
    if (view_id_json != client_config.MemberEnd() &&
        view_id_json->value.IsInt64()) {
      view_id_ = view_id_json->value.GetInt64();
    } else {
      result->Error(kBadArgumentError,
                    "Could not set client, view ID is null.");
      return;
    }
    input_action_.clear();
    auto input_action_json = client_config.FindMember(kTextInputAction);
    if (input_action_json != client_config.MemberEnd() &&
        input_action_json->value.IsString()) {
      input_action_ = input_action_json->value.GetString();
    }
    input_type_.clear();
    auto input_type_info_json = client_config.FindMember(kTextInputType);
    if (input_type_info_json != client_config.MemberEnd() &&
        input_type_info_json->value.IsObject()) {
      auto input_type_json =
          input_type_info_json->value.FindMember(kTextInputTypeName);
      if (input_type_json != input_type_info_json->value.MemberEnd() &&
          input_type_json->value.IsString()) {
        input_type_ = input_type_json->value.GetString();
      }
    }
    active_model_ = std::make_unique<TextInputModel>();
  } else if (method.compare(kSetEditingStateMethod) == 0) {
    if (!method_call.arguments() || method_call.arguments()->IsNull()) {
      result->Error(kBadArgumentError, "Method invoked without args");
      return;
    }
    const rapidjson::Document& args = *method_call.arguments();

    if (active_model_ == nullptr) {
      result->Error(
          kInternalConsistencyError,
          "Set editing state has been invoked, but no client is set.");
      return;
    }
    auto text = args.FindMember(kTextKey);
    if (text == args.MemberEnd() || text->value.IsNull() ||
        !text->value.IsString()) {
      result->Error(kBadArgumentError,
                    "Set editing state has been invoked, but without text.");
      return;
    }
    auto base = args.FindMember(kSelectionBaseKey);
    auto extent = args.FindMember(kSelectionExtentKey);
    if (base == args.MemberEnd() || base->value.IsNull() ||
        !base->value.IsInt() || extent == args.MemberEnd() ||
        extent->value.IsNull() || !extent->value.IsInt()) {
      result->Error(kInternalConsistencyError,
                    "Selection base/extent values invalid.");
      return;
    }
    // Flutter uses -1/-1 for invalid; translate that to 0/0 for the model.
    int selection_base = base->value.GetInt();
    int selection_extent = extent->value.GetInt();
    if (selection_base == -1 && selection_extent == -1) {
      selection_base = selection_extent = 0;
    }
    base = args.FindMember(kComposingBaseKey);
    extent = args.FindMember(kComposingExtentKey);
    if (base == args.MemberEnd() || base->value.IsNull() ||
        !base->value.IsInt() || extent == args.MemberEnd() ||
        extent->value.IsNull() || !extent->value.IsInt()) {
      result->Error(kInternalConsistencyError,
                    "Composing base/extent values invalid.");
      return;
    }
    int composing_base = base->value.GetInt();
    int composing_extent = extent->value.GetInt();
    if (composing_base == -1 && composing_extent == -1) {
      composing_base = composing_extent = 0;
    }

    active_model_->SetText(text->value.GetString(),
                           TextRange(selection_base, selection_extent),
                           TextRange(composing_base, composing_extent));
  } else if (method.compare(kSetMarkedTextRect) == 0) {
    if (!HasView(view_id_)) {
      std::stringstream ss;
      ss << "Text input is not available because view with view_id=" << view_id_
         << " cannot be found";
      result->Error(kInternalConsistencyError, ss.str());
      return;
    }
    if (!method_call.arguments() || method_call.arguments()->IsNull()) {
      result->Error(kBadArgumentError, "Method invoked without args");
      return;
    }
    const rapidjson::Document& args = *method_call.arguments();
    auto x = args.FindMember(kXKey);
    auto y = args.FindMember(kYKey);
    auto width = args.FindMember(kWidthKey);
    auto height = args.FindMember(kHeightKey);
    if (x == args.MemberEnd() || x->value.IsNull() || !x->value.IsNumber() ||
        y == args.MemberEnd() || y->value.IsNull() || !y->value.IsNumber() ||
        width == args.MemberEnd() || width->value.IsNull() ||
        !width->value.IsNumber() || height == args.MemberEnd() ||
        height->value.IsNull() || !height->value.IsNumber()) {
      result->Error(kInternalConsistencyError,
                    "Composing rect values invalid.");
      return;
    }
    composing_rect_ = {{x->value.GetDouble(), y->value.GetDouble()},
                       {width->value.GetDouble(), height->value.GetDouble()}};

    const Rect transformed_rect = GetCursorRect();
    NotifyCursorRectUpdated(view_id_, transformed_rect);
  } else if (method.compare(kSetEditableSizeAndTransform) == 0) {
    if (!HasView(view_id_)) {
      std::stringstream ss;
      ss << "Text input is not available because view with view_id=" << view_id_
         << " cannot be found";
      result->Error(kInternalConsistencyError, ss.str());
      return;
    }
    if (!method_call.arguments() || method_call.arguments()->IsNull()) {
      result->Error(kBadArgumentError, "Method invoked without args");
      return;
    }
    const rapidjson::Document& args = *method_call.arguments();
    auto transform = args.FindMember(kTransformKey);
    if (transform == args.MemberEnd() || transform->value.IsNull() ||
        !transform->value.IsArray() || transform->value.Size() != 16) {
      result->Error(kInternalConsistencyError,
                    "EditableText transform invalid.");
      return;
    }
    size_t i = 0;
    for (auto& entry : transform->value.GetArray()) {
      if (entry.IsNull() || !entry.IsNumber()) {
        result->Error(kInternalConsistencyError,
                      "EditableText transform contains null value.");
        return;
      }
      editabletext_transform_[i / 4][i % 4] = entry.GetDouble();
      ++i;
    }
    const Rect transformed_rect = GetCursorRect();
    NotifyCursorRectUpdated(view_id_, transformed_rect);
  } else {
    result->NotImplemented();
    return;
  }

  result->Success();
}

Rect TextInputPlugin::GetCursorRect() const {
  const Point transformed_point = {
      composing_rect_.left() * editabletext_transform_[0][0] +
          composing_rect_.top() * editabletext_transform_[1][0] +
          editabletext_transform_[3][0],
      composing_rect_.left() * editabletext_transform_[0][1] +
          composing_rect_.top() * editabletext_transform_[1][1] +
          editabletext_transform_[3][1]};
  return {transformed_point, composing_rect_.size()};
}

void TextInputPlugin::SendStateUpdate(const TextInputModel& model) {
  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(client_id_, allocator);

  const TextRange selection = model.selection();
  rapidjson::Value editing_state(rapidjson::kObjectType);
  editing_state.AddMember(kSelectionAffinityKey, kAffinityDownstream,
                          allocator);
  editing_state.AddMember(kSelectionBaseKey, selection.base(), allocator);
  editing_state.AddMember(kSelectionExtentKey, selection.extent(), allocator);
  editing_state.AddMember(kSelectionIsDirectionalKey, false, allocator);

  const int composing_base =
      model.composing() ? model.composing_range().base() : -1;
  const int composing_extent =
      model.composing() ? model.composing_range().extent() : -1;
  editing_state.AddMember(kComposingBaseKey, composing_base, allocator);
  editing_state.AddMember(kComposingExtentKey, composing_extent, allocator);
  editing_state.AddMember(
      kTextKey, rapidjson::Value(model.GetText(), allocator).Move(), allocator);
  args->PushBack(editing_state, allocator);

  channel_->InvokeMethod(kUpdateEditingStateMethod, std::move(args));
}

void TextInputPlugin::SendStateUpdateWithDelta(const TextInputModel& model,
                                               const TextEditingDelta* delta) {
  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(client_id_, allocator);

  rapidjson::Value object(rapidjson::kObjectType);
  rapidjson::Value deltas(rapidjson::kArrayType);
  rapidjson::Value delta_json(rapidjson::kObjectType);

  delta_json.AddMember(kDeltaOldTextKey, delta->old_text(), allocator);
  delta_json.AddMember(kDeltaTextKey, delta->delta_text(), allocator);
  delta_json.AddMember(kDeltaStartKey, delta->delta_start(), allocator);
  delta_json.AddMember(kDeltaEndKey, delta->delta_end(), allocator);

  const TextRange selection = model.selection();
  delta_json.AddMember(kSelectionAffinityKey, kAffinityDownstream, allocator);
  delta_json.AddMember(kSelectionBaseKey, selection.base(), allocator);
  delta_json.AddMember(kSelectionExtentKey, selection.extent(), allocator);
  delta_json.AddMember(kSelectionIsDirectionalKey, false, allocator);

  const int composing_base =
      model.composing() ? model.composing_range().base() : -1;
  const int composing_extent =
      model.composing() ? model.composing_range().extent() : -1;
  delta_json.AddMember(kComposingBaseKey, composing_base, allocator);
  delta_json.AddMember(kComposingExtentKey, composing_extent, allocator);

  deltas.PushBack(delta_json, allocator);
  object.AddMember(kDeltasKey, deltas, allocator);
  args->PushBack(object, allocator);

  channel_->InvokeMethod(kUpdateEditingStateWithDeltasMethod, std::move(args));
}

void TextInputPlugin::EnterPressed(TextInputModel* model) {
  if (input_type_ == kMultilineInputType &&
      input_action_ == kInputActionNewline) {
    const std::u16string text_before_change =
        fml::Utf8ToUtf16(model->GetText());
    const TextRange selection_before_change = model->selection();
    model->AddText(u"\n");
    if (enable_delta_model_) {
      TextEditingDelta delta(text_before_change, selection_before_change,
                             u"\n");
      SendStateUpdateWithDelta(*model, &delta);
    } else {
      SendStateUpdate(*model);
    }
  }
  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(client_id_, allocator);
  args->PushBack(rapidjson::Value(input_action_, allocator).Move(), allocator);

  channel_->InvokeMethod(kPerformActionMethod, std::move(args));
}

void TextInputPlugin::OnViewRemoved(FlutterViewId view_id) {
  if (view_id == kImplicitViewId || view_id_ != view_id) {
    return;
  }

  // If composing, commit and end composing. Skip sending state updates and
  // IME reset since the view is being removed.
  if (active_model_ != nullptr && active_model_->composing()) {
    active_model_->CommitComposing();
    active_model_->EndComposing();
  }

  active_model_ = nullptr;
  view_id_ = 0;
}

}  // namespace windows_embedder
}  // namespace flutter
