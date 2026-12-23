// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/text_input_plugin.h"

#include <windows.h>

#include <cstdint>
#include <sstream>

#include "flutter/fml/string_conversion.h"
#include "flutter/shell/platform/common/json_method_codec.h"
#include "flutter/shell/platform/common/text_editing_delta.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"
#include "flutter/shell/platform/windows/flutter_windows_view.h"

static constexpr char kSetEditingStateMethod[] = "TextInput.setEditingState";
static constexpr char kClearClientMethod[] = "TextInput.clearClient";
static constexpr char kSetClientMethod[] = "TextInput.setClient";
static constexpr char kShowMethod[] = "TextInput.show";
static constexpr char kHideMethod[] = "TextInput.hide";
static constexpr char kSetMarkedTextRect[] = "TextInput.setMarkedTextRect";
static constexpr char kSetEditableSizeAndTransform[] =
    "TextInput.setEditableSizeAndTransform";

static constexpr char kMultilineInputType[] = "TextInputType.multiline";

static constexpr char kUpdateEditingStateMethod[] =
    "TextInputClient.updateEditingState";
static constexpr char kUpdateEditingStateWithDeltasMethod[] =
    "TextInputClient.updateEditingStateWithDeltas";
static constexpr char kPerformActionMethod[] = "TextInputClient.performAction";

static constexpr char kDeltaOldTextKey[] = "oldText";
static constexpr char kDeltaTextKey[] = "deltaText";
static constexpr char kDeltaStartKey[] = "deltaStart";
static constexpr char kDeltaEndKey[] = "deltaEnd";
static constexpr char kDeltasKey[] = "deltas";
static constexpr char kEnableDeltaModel[] = "enableDeltaModel";
static constexpr char kTextInputAction[] = "inputAction";
static constexpr char kViewId[] = "viewId";
static constexpr char kTextInputType[] = "inputType";
static constexpr char kTextInputTypeName[] = "name";
static constexpr char kComposingBaseKey[] = "composingBase";
static constexpr char kComposingExtentKey[] = "composingExtent";
static constexpr char kSelectionAffinityKey[] = "selectionAffinity";
static constexpr char kAffinityDownstream[] = "TextAffinity.downstream";
static constexpr char kSelectionBaseKey[] = "selectionBase";
static constexpr char kSelectionExtentKey[] = "selectionExtent";
static constexpr char kSelectionIsDirectionalKey[] = "selectionIsDirectional";
static constexpr char kTextKey[] = "text";
static constexpr char kXKey[] = "x";
static constexpr char kYKey[] = "y";
static constexpr char kWidthKey[] = "width";
static constexpr char kHeightKey[] = "height";
static constexpr char kTransformKey[] = "transform";

static constexpr char kChannelName[] = "flutter/textinput";

static constexpr char kBadArgumentError[] = "Bad Arguments";
static constexpr char kInternalConsistencyError[] =
    "Internal Consistency Error";

static constexpr char kInputActionNewline[] = "TextInputAction.newline";

namespace flutter {

namespace {

bool GetIntMember(const rapidjson::Value& obj, const char* key, int* out) {
  auto itr = obj.FindMember(key);
  if (itr == obj.MemberEnd() || !itr->value.IsInt()) {
    return false;
  }
  *out = itr->value.GetInt();
  return true;
}

bool GetNumberMember(const rapidjson::Value& obj,
                     const char* key,
                     double* out) {
  auto itr = obj.FindMember(key);
  if (itr == obj.MemberEnd() || !itr->value.IsNumber()) {
    return false;
  }
  *out = itr->value.GetDouble();
  return true;
}

FlutterWindowsView* GetActiveViewOrError(
    FlutterWindowsEngine* engine,
    FlutterViewId view_id,
    flutter::MethodResult<rapidjson::Document>* result) {
  FlutterWindowsView* view = engine->view(view_id);
  if (view == nullptr) {
    std::stringstream ss;
    ss << "Text input is not available because view with view_id=" << view_id
       << " cannot be found";
    result->Error(kInternalConsistencyError, ss.str());
    return nullptr;
  }
  return view;
}

void PopulateSelectionAndComposingFields(
    const TextInputModel& model,
    rapidjson::Value* target,
    rapidjson::Document::AllocatorType& allocator) {
  TextRange selection = model.selection();
  target->AddMember(kSelectionAffinityKey, kAffinityDownstream, allocator);
  target->AddMember(kSelectionBaseKey, selection.base(), allocator);
  target->AddMember(kSelectionExtentKey, selection.extent(), allocator);
  target->AddMember(kSelectionIsDirectionalKey, false, allocator);

  int composing_base = model.composing() ? model.composing_range().base() : -1;
  int composing_extent =
      model.composing() ? model.composing_range().extent() : -1;
  target->AddMember(kComposingBaseKey, composing_base, allocator);
  target->AddMember(kComposingExtentKey, composing_extent, allocator);
}

}  // namespace

void TextInputPlugin::TextHook(const std::u16string& text) {
  if (active_model_ == nullptr) {
    return;
  }
  std::u16string text_before_change =
      fml::Utf8ToUtf16(active_model_->GetText());
  TextRange selection_before_change = active_model_->selection();
  active_model_->AddText(text);

  if (enable_delta_model) {
    TextEditingDelta delta =
        TextEditingDelta(text_before_change, selection_before_change, text);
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
    // Most editing keys (arrow keys, backspace, delete, etc.) are handled in
    // the framework, so don't need to be handled at this layer.
    switch (key) {
      case VK_RETURN:
        EnterPressed(active_model_.get());
        break;
      default:
        break;
    }
  }
}

TextInputPlugin::TextInputPlugin(flutter::BinaryMessenger* messenger,
                                 FlutterWindowsEngine* engine)
    : channel_(std::make_unique<flutter::MethodChannel<rapidjson::Document>>(
          messenger,
          kChannelName,
          &flutter::JsonMethodCodec::GetInstance())),
      engine_(engine),
      active_model_(nullptr) {
  channel_->SetMethodCallHandler(
      [this](
          const flutter::MethodCall<rapidjson::Document>& call,
          std::unique_ptr<flutter::MethodResult<rapidjson::Document>> result) {
        HandleMethodCall(call, std::move(result));
      });
}

TextInputPlugin::~TextInputPlugin() = default;

void TextInputPlugin::ComposeBeginHook() {
  if (active_model_ == nullptr) {
    return;
  }
  active_model_->BeginComposing();
  if (enable_delta_model) {
    std::string text = active_model_->GetText();
    TextEditingDelta delta = TextEditingDelta(text);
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

  // We do not trigger SendStateUpdate here.
  //
  // Until a WM_IME_ENDCOMPOSING event, the user is still composing from the OS
  // point of view. Commit events are always immediately followed by another
  // composing event or an end composing event. However, in the brief window
  // between the commit event and the following event, the composing region is
  // collapsed. Notifying the framework of this intermediate state will trigger
  // any framework code designed to execute at the end of composing, such as
  // input formatters, which may try to update the text and send a message back
  // to the engine with changes.
  //
  // This is a particular problem with Korean IMEs, which build up one
  // character at a time in their composing region until a keypress that makes
  // no sense for the in-progress character. At that point, the result
  // character is committed and a compose event is immedidately received with
  // the new composing region.
  //
  // In the case where this event is immediately followed by a composing event,
  // the state will be sent in ComposeChangeHook.
  //
  // In the case where this event is immediately followed by an end composing
  // event, the state will be sent in ComposeEndHook.
}

void TextInputPlugin::ComposeEndHook() {
  if (active_model_ == nullptr) {
    return;
  }
  active_model_->CommitComposing();
  active_model_->EndComposing();
  if (enable_delta_model) {
    std::string text = active_model_->GetText();
    TextEditingDelta delta = TextEditingDelta(text);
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
  // The IME can send composition updates while the model is not composing:
  // the text client may be swapped mid-composition, and the engine's request
  // to cancel the composition (ImmNotifyIME with CPS_CANCEL) is advisory, so
  // an IME is free to ignore it. Re-enter composing at the caret; otherwise
  // AddText and UpdateComposingText below both insert |text|, and the
  // composing range stays anchored at offset 0, so subsequent updates
  // overwrite the beginning of the text instead of the composing region.
  // See https://github.com/flutter/flutter/issues/191196.
  if (!active_model_->composing()) {
    active_model_->BeginComposing();
  }
  std::string text_before_change = active_model_->GetText();
  TextRange composing_before_change = active_model_->composing_range();
  active_model_->AddText(text);
  active_model_->UpdateComposingText(text, TextRange(cursor_pos, cursor_pos));
  if (enable_delta_model) {
    TextEditingDelta delta = TextEditingDelta(
        fml::Utf8ToUtf16(text_before_change), composing_before_change, text);
    SendStateUpdateWithDelta(*active_model_, &delta);
  } else {
    SendStateUpdate(*active_model_);
  }
}

void TextInputPlugin::HandleMethodCall(
    const flutter::MethodCall<rapidjson::Document>& method_call,
    std::unique_ptr<flutter::MethodResult<rapidjson::Document>> result) {
  const std::string& method = method_call.method_name();

  bool succeeded = true;
  if (method.compare(kShowMethod) == 0 || method.compare(kHideMethod) == 0) {
    // These methods are no-ops.
  } else if (method.compare(kClearClientMethod) == 0) {
    succeeded = HandleClearClient(result.get());
  } else if (method.compare(kSetClientMethod) == 0) {
    succeeded = HandleSetClient(method_call.arguments(), result.get());
  } else if (method.compare(kSetEditingStateMethod) == 0) {
    succeeded = HandleSetEditingState(method_call.arguments(), result.get());
  } else if (method.compare(kSetMarkedTextRect) == 0) {
    succeeded = HandleSetMarkedTextRect(method_call.arguments(), result.get());
  } else if (method.compare(kSetEditableSizeAndTransform) == 0) {
    succeeded = HandleSetEditableSizeAndTransform(method_call.arguments(),
                                                  result.get());
  } else {
    result->NotImplemented();
    return;
  }
  if (succeeded) {
    result->Success();
  }
}

bool TextInputPlugin::HandleClearClient(
    flutter::MethodResult<rapidjson::Document>* result) {
  FlutterWindowsView* view = GetActiveViewOrError(engine_, view_id_, result);
  if (view == nullptr) {
    return false;
  }
  if (active_model_ != nullptr && active_model_->composing()) {
    active_model_->CommitComposing();
    active_model_->EndComposing();
    SendStateUpdate(*active_model_);
  }
  view->OnResetImeComposing();
  active_model_ = nullptr;
  return true;
}

bool TextInputPlugin::HandleSetClient(
    const rapidjson::Document* arguments,
    flutter::MethodResult<rapidjson::Document>* result) {
  if (!arguments || arguments->IsNull()) {
    result->Error(kBadArgumentError, "Method invoked without args");
    return false;
  }
  if (!arguments->IsArray() || arguments->Size() < 2) {
    result->Error(kBadArgumentError,
                  "Could not set client, missing arguments.");
    return false;
  }

  const rapidjson::Value& client_id_json = (*arguments)[0];
  const rapidjson::Value& client_config = (*arguments)[1];
  if (client_id_json.IsNull()) {
    result->Error(kBadArgumentError, "Could not set client, ID is null.");
    return false;
  }
  if (!client_id_json.IsInt()) {
    result->Error(kBadArgumentError,
                  "Could not set client, ID is not an integer.");
    return false;
  }
  if (client_config.IsNull() || !client_config.IsObject()) {
    result->Error(kBadArgumentError,
                  "Could not set client, missing arguments.");
    return false;
  }

  int view_id = 0;
  if (!GetIntMember(client_config, kViewId, &view_id)) {
    result->Error(kBadArgumentError, "Could not set client, view ID is null.");
    return false;
  }
  view_id_ = view_id;
  client_id_ = client_id_json.GetInt();

  auto enable_delta_model_json = client_config.FindMember(kEnableDeltaModel);
  if (enable_delta_model_json != client_config.MemberEnd() &&
      enable_delta_model_json->value.IsBool()) {
    enable_delta_model = enable_delta_model_json->value.GetBool();
  }
  input_action_ = "";
  auto input_action_json = client_config.FindMember(kTextInputAction);
  if (input_action_json != client_config.MemberEnd() &&
      input_action_json->value.IsString()) {
    input_action_ = input_action_json->value.GetString();
  }
  input_type_ = "";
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
  return true;
}

bool TextInputPlugin::HandleSetEditingState(
    const rapidjson::Document* arguments,
    flutter::MethodResult<rapidjson::Document>* result) {
  if (!arguments || arguments->IsNull()) {
    result->Error(kBadArgumentError, "Method invoked without args");
    return false;
  }
  if (!arguments->IsObject()) {
    result->Error(kBadArgumentError, "Method invoked with invalid args");
    return false;
  }
  if (active_model_ == nullptr) {
    result->Error(kInternalConsistencyError,
                  "Set editing state has been invoked, but no client is set.");
    return false;
  }
  auto text = arguments->FindMember(kTextKey);
  if (text == arguments->MemberEnd() || !text->value.IsString()) {
    result->Error(kBadArgumentError,
                  "Set editing state has been invoked, but without text.");
    return false;
  }
  int selection_base = 0;
  int selection_extent = 0;
  if (!GetIntMember(*arguments, kSelectionBaseKey, &selection_base) ||
      !GetIntMember(*arguments, kSelectionExtentKey, &selection_extent)) {
    result->Error(kInternalConsistencyError,
                  "Selection base/extent values invalid.");
    return false;
  }
  // Flutter uses -1/-1 for invalid; translate that to 0/0 for the model.
  if (selection_base == -1 && selection_extent == -1) {
    selection_base = selection_extent = 0;
  }
  int composing_base = 0;
  int composing_extent = 0;
  if (!GetIntMember(*arguments, kComposingBaseKey, &composing_base) ||
      !GetIntMember(*arguments, kComposingExtentKey, &composing_extent)) {
    result->Error(kInternalConsistencyError,
                  "Composing base/extent values invalid.");
    return false;
  }
  if (composing_base == -1 && composing_extent == -1) {
    composing_base = composing_extent = 0;
  }

  active_model_->SetText(text->value.GetString(),
                         TextRange(selection_base, selection_extent),
                         TextRange(composing_base, composing_extent));
  return true;
}

bool TextInputPlugin::HandleSetMarkedTextRect(
    const rapidjson::Document* arguments,
    flutter::MethodResult<rapidjson::Document>* result) {
  FlutterWindowsView* view = GetActiveViewOrError(engine_, view_id_, result);
  if (view == nullptr) {
    return false;
  }
  if (!arguments || arguments->IsNull()) {
    result->Error(kBadArgumentError, "Method invoked without args");
    return false;
  }
  if (!arguments->IsObject()) {
    result->Error(kBadArgumentError, "Method invoked with invalid args");
    return false;
  }
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
  if (!GetNumberMember(*arguments, kXKey, &x) ||
      !GetNumberMember(*arguments, kYKey, &y) ||
      !GetNumberMember(*arguments, kWidthKey, &width) ||
      !GetNumberMember(*arguments, kHeightKey, &height)) {
    result->Error(kInternalConsistencyError, "Composing rect values invalid.");
    return false;
  }
  composing_rect_ = {{x, y}, {width, height}};

  Rect transformed_rect = GetCursorRect();
  view->OnCursorRectUpdated(transformed_rect);
  return true;
}

bool TextInputPlugin::HandleSetEditableSizeAndTransform(
    const rapidjson::Document* arguments,
    flutter::MethodResult<rapidjson::Document>* result) {
  FlutterWindowsView* view = GetActiveViewOrError(engine_, view_id_, result);
  if (view == nullptr) {
    return false;
  }
  if (!arguments || arguments->IsNull()) {
    result->Error(kBadArgumentError, "Method invoked without args");
    return false;
  }
  if (!arguments->IsObject()) {
    result->Error(kBadArgumentError, "Method invoked with invalid args");
    return false;
  }
  auto transform = arguments->FindMember(kTransformKey);
  if (transform == arguments->MemberEnd() || !transform->value.IsArray() ||
      transform->value.Size() != 16) {
    result->Error(kInternalConsistencyError, "EditableText transform invalid.");
    return false;
  }
  std::array<std::array<double, 4>, 4> next_transform;
  size_t i = 0;
  for (const auto& entry : transform->value.GetArray()) {
    if (entry.IsNull()) {
      result->Error(kInternalConsistencyError,
                    "EditableText transform contains null value.");
      return false;
    }
    if (!entry.IsNumber()) {
      result->Error(kInternalConsistencyError,
                    "EditableText transform contains non-numeric value.");
      return false;
    }
    next_transform[i / 4][i % 4] = entry.GetDouble();
    ++i;
  }
  editabletext_transform_ = next_transform;
  Rect transformed_rect = GetCursorRect();
  view->OnCursorRectUpdated(transformed_rect);
  return true;
}

Rect TextInputPlugin::GetCursorRect() const {
  Point transformed_point = {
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

  rapidjson::Value editing_state(rapidjson::kObjectType);
  PopulateSelectionAndComposingFields(model, &editing_state, allocator);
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
  rapidjson::Value deltaJson(rapidjson::kObjectType);

  deltaJson.AddMember(kDeltaOldTextKey, delta->old_text(), allocator);
  deltaJson.AddMember(kDeltaTextKey, delta->delta_text(), allocator);
  deltaJson.AddMember(kDeltaStartKey, delta->delta_start(), allocator);
  deltaJson.AddMember(kDeltaEndKey, delta->delta_end(), allocator);

  PopulateSelectionAndComposingFields(model, &deltaJson, allocator);

  deltas.PushBack(deltaJson, allocator);
  object.AddMember(kDeltasKey, deltas, allocator);
  args->PushBack(object, allocator);

  channel_->InvokeMethod(kUpdateEditingStateWithDeltasMethod, std::move(args));
}

void TextInputPlugin::EnterPressed(TextInputModel* model) {
  if (input_type_ == kMultilineInputType &&
      input_action_ == kInputActionNewline) {
    std::u16string text_before_change = fml::Utf8ToUtf16(model->GetText());
    TextRange selection_before_change = model->selection();
    model->AddText(u"\n");
    if (enable_delta_model) {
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

}  // namespace flutter
