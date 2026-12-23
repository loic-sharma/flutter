// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/text_input_plugin.h"

#include <rapidjson/document.h>
#include <windows.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/json_method_codec.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/test_binary_messenger.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {

class TextInputPluginModifier {
 public:
  explicit TextInputPluginModifier(TextInputPlugin* text_input_plugin)
      : text_input_plugin_(text_input_plugin) {}

  void SetViewId(FlutterViewId view_id) {
    text_input_plugin_->view_id_ = view_id;
  }

  FlutterViewId GetViewId() const { return text_input_plugin_->view_id_; }

  bool HasActiveModel() const {
    return text_input_plugin_->active_model_ != nullptr;
  }

  const TextInputModel* GetActiveModel() const {
    return text_input_plugin_->active_model_.get();
  }

 private:
  TextInputPlugin* text_input_plugin_;

  FML_DISALLOW_COPY_AND_ASSIGN(TextInputPluginModifier);
};

namespace testing {

namespace {

using ::testing::NiceMock;

constexpr int kDefaultClientId = 42;
constexpr char kChannelName[] = "flutter/textinput";
constexpr char kEnableDeltaModel[] = "enableDeltaModel";
constexpr char kViewId[] = "viewId";
constexpr char kSetClientMethod[] = "TextInput.setClient";
constexpr char kSetEditingStateMethod[] = "TextInput.setEditingState";
constexpr char kAffinityDownstream[] = "TextAffinity.downstream";
constexpr char kTextKey[] = "text";
constexpr char kSelectionBaseKey[] = "selectionBase";
constexpr char kSelectionExtentKey[] = "selectionExtent";
constexpr char kSelectionAffinityKey[] = "selectionAffinity";
constexpr char kSelectionIsDirectionalKey[] = "selectionIsDirectional";
constexpr char kComposingBaseKey[] = "composingBase";
constexpr char kComposingExtentKey[] = "composingExtent";
constexpr char kUpdateEditingStateMethod[] =
    "TextInputClient.updateEditingState";

class MockTextInputViewDelegate : public TextInputPlugin::ViewDelegate {
 public:
  MockTextInputViewDelegate() = default;
  ~MockTextInputViewDelegate() override = default;

  MOCK_METHOD(bool, HasView, (FlutterViewId view_id), (const, override));
  MOCK_METHOD(void,
              OnCursorRectUpdated,
              (FlutterViewId view_id, const Rect& rect),
              (override));
  MOCK_METHOD(void, OnResetImeComposing, (FlutterViewId view_id), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockTextInputViewDelegate);
};

std::unique_ptr<rapidjson::Document> EncodedClientConfig(
    std::string type_name,
    std::string input_action) {
  auto arguments = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = arguments->GetAllocator();
  arguments->PushBack(kDefaultClientId, allocator);

  rapidjson::Value config(rapidjson::kObjectType);
  config.AddMember("inputAction", input_action, allocator);
  config.AddMember(kEnableDeltaModel, false, allocator);
  config.AddMember(kViewId, 456, allocator);
  rapidjson::Value type_info(rapidjson::kObjectType);
  type_info.AddMember("name", type_name, allocator);
  config.AddMember("inputType", type_info, allocator);
  arguments->PushBack(config, allocator);

  return arguments;
}

std::unique_ptr<rapidjson::Document> EncodedEditingState(std::string text,
                                                         TextRange selection) {
  auto model = std::make_unique<TextInputModel>();
  model->SetText(text);
  model->SetSelection(selection);

  auto arguments = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = arguments->GetAllocator();
  arguments->PushBack(kDefaultClientId, allocator);

  rapidjson::Value editing_state(rapidjson::kObjectType);
  editing_state.AddMember(kSelectionAffinityKey, kAffinityDownstream,
                          allocator);
  editing_state.AddMember(kSelectionBaseKey, selection.base(), allocator);
  editing_state.AddMember(kSelectionExtentKey, selection.extent(), allocator);
  editing_state.AddMember(kSelectionIsDirectionalKey, false, allocator);

  int composing_base =
      model->composing() ? model->composing_range().base() : -1;
  int composing_extent =
      model->composing() ? model->composing_range().extent() : -1;
  editing_state.AddMember(kComposingBaseKey, composing_base, allocator);
  editing_state.AddMember(kComposingExtentKey, composing_extent, allocator);
  editing_state.AddMember(kTextKey,
                          rapidjson::Value(model->GetText(), allocator).Move(),
                          allocator);
  arguments->PushBack(editing_state, allocator);

  return arguments;
}

flutter::TestBinaryMessenger::SendHandler RecordEditingState(
    std::string* text_out,
    int* selection_base_out) {
  return [text_out, selection_base_out](const std::string& /*channel*/,
                                        const uint8_t* message, size_t size,
                                        BinaryReply /*reply*/) {
    auto method = JsonMethodCodec::GetInstance().DecodeMethodCall(
        std::vector<uint8_t>(message, message + size));
    if (!method || method->method_name() != kUpdateEditingStateMethod) {
      return;
    }
    const auto* arguments = method->arguments();
    ASSERT_NE(arguments, nullptr);
    ASSERT_TRUE(arguments->IsArray());
    ASSERT_GE(arguments->Size(), 2u);
    const auto& editing_state = (*arguments)[1];
    auto text = editing_state.FindMember(kTextKey);
    auto base = editing_state.FindMember(kSelectionBaseKey);
    ASSERT_NE(text, editing_state.MemberEnd());
    ASSERT_TRUE(text->value.IsString());
    ASSERT_NE(base, editing_state.MemberEnd());
    ASSERT_TRUE(base->value.IsInt());
    *text_out = text->value.GetString();
    *selection_base_out = base->value.GetInt();
  };
}

class TextInputPluginTest : public flutter::testing::WindowsTest {
 public:
  TextInputPluginTest() = default;
  ~TextInputPluginTest() override = default;

 protected:
  Engine* engine() { return engine_.get(); }
  MockTextInputViewDelegate* view_delegate() { return &view_delegate_; }

  void UseHeadlessEngine() {
    FlutterWindowsEngineBuilder builder{GetContext()};
    builder.SetImpellerSwitch(DisabledImpeller);
    engine_ = builder.Build();
    EngineModifier modifier{engine_.get()};
    modifier.SetEGLManager(nullptr);
  }

  void UseEngineWithView() {
    UseHeadlessEngine();
    view_ = AddViewWithId(456);
    ON_CALL(view_delegate_, HasView).WillByDefault([this](FlutterViewId id) {
      return engine_->view(id) != nullptr;
    });
  }

  std::unique_ptr<FlutterView> AddViewWithId(FlutterViewId view_id) {
    auto window = std::make_unique<NiceMock<MockWindow>>();
    auto view = std::make_unique<FlutterView>(view_id, engine_.get(),
                                              std::move(window));
    EngineModifier modifier{engine_.get()};
    modifier.SetViewById(view.get(), view_id);
    return view;
  }

 private:
  std::unique_ptr<Engine> engine_;
  std::unique_ptr<FlutterView> view_;
  NiceMock<MockTextInputViewDelegate> view_delegate_;

  FML_DISALLOW_COPY_AND_ASSIGN(TextInputPluginTest);
};

}  // namespace

TEST_F(TextInputPluginTest, TextMethodsWorksWithEmptyModel) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  handler.KeyboardHook(VK_RETURN, 100, WM_KEYDOWN, '\n', false, false);
  handler.ComposeBeginHook();
  handler.ComposeChangeHook(u"\n", 1);
  handler.ComposeEndHook();
}

TEST_F(TextInputPluginTest, ClearClientResetsComposing) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);
  modifier.SetViewId(456);

  EXPECT_CALL(*view_delegate(), OnResetImeComposing(456)).Times(1);

  auto& codec = JsonMethodCodec::GetInstance();
  auto message = codec.EncodeMethodCall({"TextInput.clearClient", nullptr});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);
}

TEST_F(TextInputPluginTest, ClearClientRequiresView) {
  UseHeadlessEngine();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});

  std::string reply;
  BinaryReply reply_handler = [&reply](const uint8_t* reply_bytes,
                                       size_t reply_size) {
    reply = std::string(reinterpret_cast<const char*>(reply_bytes), reply_size);
  };

  TextInputPlugin handler(&messenger, engine());

  auto& codec = JsonMethodCodec::GetInstance();
  auto message = codec.EncodeMethodCall({"TextInput.clearClient", nullptr});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);

  EXPECT_EQ(
      reply,
      "[\"Internal Consistency Error\",\"Text input is not available because "
      "view with view_id=0 cannot be found\",null]");
}

TEST_F(TextInputPluginTest, VerifyComposingSendStateUpdate) {
  UseEngineWithView();

  bool sent_message = false;
  flutter::TestBinaryMessenger messenger(
      [&sent_message](const std::string& /*channel*/,
                      const uint8_t* /*message*/, size_t /*message_size*/,
                      BinaryReply /*reply*/) { sent_message = true; });
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto& codec = JsonMethodCodec::GetInstance();

  auto arguments = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = arguments->GetAllocator();
  arguments->PushBack(kDefaultClientId, allocator);
  rapidjson::Value config(rapidjson::kObjectType);
  config.AddMember("inputAction", "done", allocator);
  config.AddMember("inputType", "text", allocator);
  config.AddMember(kEnableDeltaModel, false, allocator);
  config.AddMember(kViewId, 456, allocator);
  arguments->PushBack(config, allocator);
  auto message =
      codec.EncodeMethodCall({"TextInput.setClient", std::move(arguments)});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);

  sent_message = false;
  handler.ComposeBeginHook();
  EXPECT_TRUE(sent_message);

  sent_message = false;
  handler.ComposeChangeHook(u"4", 1);
  EXPECT_TRUE(sent_message);

  sent_message = false;
  handler.ComposeCommitHook();
  EXPECT_FALSE(sent_message);

  sent_message = false;
  handler.ComposeEndHook();
  EXPECT_TRUE(sent_message);
}

TEST_F(TextInputPluginTest, VerifyInputActionNewlineInsertNewLine) {
  UseEngineWithView();

  std::vector<std::string> messages;
  flutter::TestBinaryMessenger messenger(
      [&messages](const std::string& /*channel*/, const uint8_t* message,
                  size_t message_size, BinaryReply /*reply*/) {
        messages.emplace_back(reinterpret_cast<const char*>(message),
                              message_size);
      });
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client_arguments =
      EncodedClientConfig("TextInputType.multiline", "TextInputAction.newline");
  auto message = codec.EncodeMethodCall(
      {"TextInput.setClient", std::move(set_client_arguments)});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);

  handler.KeyboardHook(VK_RETURN, 100, WM_KEYDOWN, '\n', false, false);

  ASSERT_EQ(messages.size(), 2u);

  auto encoded_arguments = EncodedEditingState("\n", TextRange(1));
  auto update_state_message = codec.EncodeMethodCall(
      {kUpdateEditingStateMethod, std::move(encoded_arguments)});
  EXPECT_TRUE(std::equal(update_state_message->begin(),
                         update_state_message->end(),
                         messages.front().begin()));

  auto arguments = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = arguments->GetAllocator();
  arguments->PushBack(kDefaultClientId, allocator);
  arguments->PushBack(
      rapidjson::Value("TextInputAction.newline", allocator).Move(), allocator);
  auto invoke_action_message = codec.EncodeMethodCall(
      {"TextInputClient.performAction", std::move(arguments)});
  EXPECT_TRUE(std::equal(invoke_action_message->begin(),
                         invoke_action_message->end(),
                         messages.back().begin()));
}

TEST_F(TextInputPluginTest, VerifyInputActionSendDoesNotInsertNewLine) {
  UseEngineWithView();

  std::vector<std::vector<uint8_t>> messages;
  flutter::TestBinaryMessenger messenger(
      [&messages](const std::string& /*channel*/, const uint8_t* message,
                  size_t message_size, BinaryReply /*reply*/) {
        messages.emplace_back(message, message + message_size);
      });
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client_arguments =
      EncodedClientConfig("TextInputType.multiline", "TextInputAction.send");
  auto message = codec.EncodeMethodCall(
      {"TextInput.setClient", std::move(set_client_arguments)});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);

  handler.KeyboardHook(VK_RETURN, 100, WM_KEYDOWN, '\n', false, false);

  ASSERT_EQ(messages.size(), 1u);

  auto arguments = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = arguments->GetAllocator();
  arguments->PushBack(kDefaultClientId, allocator);
  arguments->PushBack(
      rapidjson::Value("TextInputAction.send", allocator).Move(), allocator);
  auto invoke_action_message = codec.EncodeMethodCall(
      {"TextInputClient.performAction", std::move(arguments)});
  EXPECT_TRUE(std::equal(invoke_action_message->begin(),
                         invoke_action_message->end(),
                         messages.front().begin()));
}

TEST_F(TextInputPluginTest, SetClientRequiresViewId) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(123, allocator);
  args->PushBack(rapidjson::Value(rapidjson::kObjectType), allocator);
  auto encoded = JsonMethodCodec::GetInstance().EncodeMethodCall(
      MethodCall<rapidjson::Document>(kSetClientMethod, std::move(args)));

  std::string reply;
  BinaryReply reply_handler = [&reply](const uint8_t* reply_bytes,
                                       size_t reply_size) {
    reply = std::string(reinterpret_cast<const char*>(reply_bytes), reply_size);
  };

  EXPECT_TRUE(messenger.SimulateEngineMessage(kChannelName, encoded->data(),
                                              encoded->size(), reply_handler));
  EXPECT_EQ(
      reply,
      "[\"Bad Arguments\",\"Could not set client, view ID is null.\",null]");
}

TEST_F(TextInputPluginTest, SetClientRequiresViewIdToBeInteger) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(123, allocator);
  rapidjson::Value client_config(rapidjson::kObjectType);
  client_config.AddMember(kViewId, "Not an integer", allocator);
  args->PushBack(client_config, allocator);
  auto encoded = JsonMethodCodec::GetInstance().EncodeMethodCall(
      MethodCall<rapidjson::Document>(kSetClientMethod, std::move(args)));

  std::string reply;
  BinaryReply reply_handler = [&reply](const uint8_t* reply_bytes,
                                       size_t reply_size) {
    reply = std::string(reinterpret_cast<const char*>(reply_bytes), reply_size);
  };

  EXPECT_TRUE(messenger.SimulateEngineMessage(kChannelName, encoded->data(),
                                              encoded->size(), reply_handler));
  EXPECT_EQ(
      reply,
      "[\"Bad Arguments\",\"Could not set client, view ID is null.\",null]");
}

TEST_F(TextInputPluginTest, SetEditingStateNormalizesNegativeRanges) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string&, const uint8_t*, size_t, BinaryReply) {});
  BinaryReply reply_handler = [](const uint8_t*, size_t) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);
  auto& codec = JsonMethodCodec::GetInstance();

  auto set_client_message = codec.EncodeMethodCall(
      {kSetClientMethod,
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_client_message->data(), set_client_message->size(),
      reply_handler));

  auto editing_state =
      std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
  auto& allocator = editing_state->GetAllocator();
  editing_state->AddMember(kTextKey, "hello", allocator);
  editing_state->AddMember(kSelectionBaseKey, -1, allocator);
  editing_state->AddMember(kSelectionExtentKey, -1, allocator);
  editing_state->AddMember(kComposingBaseKey, -1, allocator);
  editing_state->AddMember(kComposingExtentKey, -1, allocator);
  auto set_editing_state_message = codec.EncodeMethodCall(
      {kSetEditingStateMethod, std::move(editing_state)});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_editing_state_message->data(),
      set_editing_state_message->size(), reply_handler));

  ASSERT_TRUE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetActiveModel()->selection(), TextRange(0, 0));
  EXPECT_FALSE(modifier.GetActiveModel()->composing());
}

TEST_F(TextInputPluginTest, SetEditingStatePreservesComposingRange) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string&, const uint8_t*, size_t, BinaryReply) {});
  BinaryReply reply_handler = [](const uint8_t*, size_t) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);
  auto& codec = JsonMethodCodec::GetInstance();

  auto set_client_message = codec.EncodeMethodCall(
      {kSetClientMethod,
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_client_message->data(), set_client_message->size(),
      reply_handler));
  ASSERT_TRUE(modifier.HasActiveModel());
  handler.ComposeBeginHook();

  auto editing_state =
      std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
  auto& allocator = editing_state->GetAllocator();
  editing_state->AddMember(kTextKey, "abcd", allocator);
  editing_state->AddMember(kSelectionBaseKey, 2, allocator);
  editing_state->AddMember(kSelectionExtentKey, 2, allocator);
  editing_state->AddMember(kComposingBaseKey, 1, allocator);
  editing_state->AddMember(kComposingExtentKey, 3, allocator);
  auto set_editing_state_message = codec.EncodeMethodCall(
      {kSetEditingStateMethod, std::move(editing_state)});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_editing_state_message->data(),
      set_editing_state_message->size(), reply_handler));

  EXPECT_TRUE(modifier.GetActiveModel()->composing());
  EXPECT_EQ(modifier.GetActiveModel()->composing_range(), TextRange(1, 3));
}

TEST_F(TextInputPluginTest, TextEditingWorksWithDeltaModel) {
  UseEngineWithView();

  std::vector<std::string> sent_methods;
  flutter::TestBinaryMessenger messenger(
      [&sent_methods](const std::string& /*channel*/, const uint8_t* message,
                      size_t message_size, BinaryReply /*reply*/) {
        auto call = JsonMethodCodec::GetInstance().DecodeMethodCall(
            std::vector<uint8_t>(message, message + message_size));
        if (call) {
          sent_methods.push_back(call->method_name());
        }
      });

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(123, allocator);
  rapidjson::Value client_config(rapidjson::kObjectType);
  client_config.AddMember(kEnableDeltaModel, true, allocator);
  client_config.AddMember(kViewId, 456, allocator);
  args->PushBack(client_config, allocator);
  auto encoded = JsonMethodCodec::GetInstance().EncodeMethodCall(
      MethodCall<rapidjson::Document>(kSetClientMethod, std::move(args)));

  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, encoded->data(), encoded->size(),
      [](const uint8_t* /*reply*/, size_t /*reply_size*/) {}));

  handler.TextHook(u"hi");
  handler.ComposeBeginHook();
  handler.ComposeChangeHook(u"n", 1);
  handler.ComposeChangeHook(u"ni", 2);
  handler.ComposeChangeHook(u"\u4F60", 1);
  handler.ComposeCommitHook();
  handler.ComposeEndHook();

  ASSERT_FALSE(sent_methods.empty());
  EXPECT_EQ(sent_methods.front(),
            "TextInputClient.updateEditingStateWithDeltas");
}

TEST_F(TextInputPluginTest, CompositionCursorPos) {
  UseEngineWithView();

  int selection_base = -1;
  flutter::TestBinaryMessenger messenger(
      [&](const std::string& /*channel*/, const uint8_t* message, size_t size,
          BinaryReply /*reply*/) {
        auto method = JsonMethodCodec::GetInstance().DecodeMethodCall(
            std::vector<uint8_t>(message, message + size));
        if (method && method->method_name() == kUpdateEditingStateMethod) {
          const auto& args = *method->arguments();
          const auto& editing_state = args[1];
          auto base = editing_state.FindMember(kSelectionBaseKey);
          auto extent = editing_state.FindMember(kSelectionExtentKey);
          ASSERT_NE(base, editing_state.MemberEnd());
          ASSERT_TRUE(base->value.IsInt());
          ASSERT_NE(extent, editing_state.MemberEnd());
          ASSERT_TRUE(extent->value.IsInt());
          selection_base = base->value.GetInt();
          EXPECT_EQ(extent->value.GetInt(), selection_base);
        }
      });

  TextInputPlugin plugin(&messenger, engine(), view_delegate());

  auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
  auto& allocator = args->GetAllocator();
  args->PushBack(123, allocator);
  rapidjson::Value client_config(rapidjson::kObjectType);
  client_config.AddMember(kViewId, 456, allocator);
  args->PushBack(client_config, allocator);
  auto encoded = JsonMethodCodec::GetInstance().EncodeMethodCall(
      MethodCall<rapidjson::Document>(kSetClientMethod, std::move(args)));
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, encoded->data(), encoded->size(),
      [](const uint8_t* /*reply*/, size_t /*reply_size*/) {}));

  plugin.ComposeBeginHook();
  EXPECT_EQ(selection_base, 0);
  plugin.ComposeChangeHook(u"abc", 3);
  EXPECT_EQ(selection_base, 3);

  plugin.ComposeCommitHook();
  plugin.ComposeEndHook();
  EXPECT_EQ(selection_base, 3);

  plugin.ComposeBeginHook();
  plugin.ComposeChangeHook(u"1", 1);
  EXPECT_EQ(selection_base, 4);

  plugin.ComposeChangeHook(u"12", 2);
  EXPECT_EQ(selection_base, 5);

  plugin.ComposeChangeHook(u"12", 1);
  EXPECT_EQ(selection_base, 4);

  plugin.ComposeChangeHook(u"12", 2);
  EXPECT_EQ(selection_base, 5);
}

TEST_F(TextInputPluginTest, ComposeChangeAfterClientSwapDoesNotDuplicateText) {
  UseEngineWithView();

  std::string last_text;
  int last_selection_base = -1;
  flutter::TestBinaryMessenger messenger(
      RecordEditingState(&last_text, &last_selection_base));
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin plugin(&messenger, engine(), view_delegate());
  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client = codec.EncodeMethodCall(
      {kSetClientMethod,
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_client->data(), set_client->size(), reply_handler));

  plugin.ComposeBeginHook();
  plugin.ComposeChangeHook(u"n", 1);
  EXPECT_EQ(last_text, "n");

  EXPECT_CALL(*view_delegate(), OnResetImeComposing(456));
  auto clear_client =
      codec.EncodeMethodCall({"TextInput.clearClient", nullptr});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, clear_client->data(), clear_client->size(), reply_handler));
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_client->data(), set_client->size(), reply_handler));

  plugin.ComposeChangeHook(u"ni", 2);

  EXPECT_EQ(last_text, "ni");
  EXPECT_EQ(last_selection_base, 2);
}

TEST_F(TextInputPluginTest, ComposeChangeAfterComposeEndRestartsComposing) {
  UseEngineWithView();

  std::string last_text;
  int last_selection_base = -1;
  flutter::TestBinaryMessenger messenger(
      RecordEditingState(&last_text, &last_selection_base));
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin plugin(&messenger, engine(), view_delegate());
  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client = codec.EncodeMethodCall(
      {kSetClientMethod,
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  EXPECT_TRUE(messenger.SimulateEngineMessage(
      kChannelName, set_client->data(), set_client->size(), reply_handler));

  plugin.ComposeBeginHook();
  plugin.ComposeChangeHook(u"n", 1);
  plugin.ComposeEndHook();
  EXPECT_EQ(last_text, "n");

  plugin.ComposeChangeHook(u"ni", 2);
  EXPECT_EQ(last_text, "nni");
  EXPECT_EQ(last_selection_base, 3);

  plugin.ComposeChangeHook(u"nihao", 5);
  EXPECT_EQ(last_text, "nnihao");
  EXPECT_EQ(last_selection_base, 6);
}

TEST_F(TextInputPluginTest, TransformCursorRect) {
  UseEngineWithView();

  const double view_x = 100;
  const double view_y = 200;
  const double ime_x = 3;
  const double ime_y = 4;
  const double ime_width = 50;
  const double ime_height = 60;

  std::array<std::array<double, 4>, 4> editabletext_transform = {{
      {1.0, 0.0, 0.0, view_x},
      {0.0, 1.0, 0.0, view_y},
      {0.0, 0.0, 0.0, 0.0},
      {0.0, 0.0, 0.0, 1.0},
  }};

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);
  modifier.SetViewId(456);

  auto& codec = JsonMethodCodec::GetInstance();

  EXPECT_CALL(*view_delegate(),
              OnCursorRectUpdated(456, Rect{{view_x, view_y}, {0, 0}}));

  {
    auto arguments =
        std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
    auto& allocator = arguments->GetAllocator();

    rapidjson::Value transform(rapidjson::kArrayType);
    for (int i = 0; i < 4 * 4; i++) {
      transform.PushBack(editabletext_transform[i % 4][i / 4], allocator);
    }
    arguments->AddMember("transform", transform, allocator);

    auto message = codec.EncodeMethodCall(
        {"TextInput.setEditableSizeAndTransform", std::move(arguments)});
    messenger.SimulateEngineMessage(kChannelName, message->data(),
                                    message->size(), reply_handler);
  }

  EXPECT_CALL(*view_delegate(),
              OnCursorRectUpdated(456, Rect{{view_x + ime_x, view_y + ime_y},
                                            {ime_width, ime_height}}));

  {
    auto arguments =
        std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
    auto& allocator = arguments->GetAllocator();

    arguments->AddMember("x", ime_x, allocator);
    arguments->AddMember("y", ime_y, allocator);
    arguments->AddMember("width", ime_width, allocator);
    arguments->AddMember("height", ime_height, allocator);

    auto message = codec.EncodeMethodCall(
        {"TextInput.setMarkedTextRect", std::move(arguments)});
    messenger.SimulateEngineMessage(kChannelName, message->data(),
                                    message->size(), reply_handler);
  }
}

TEST_F(TextInputPluginTest, SetMarkedTextRectRequiresView) {
  UseHeadlessEngine();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});

  std::string reply;
  BinaryReply reply_handler = [&reply](const uint8_t* reply_bytes,
                                       size_t reply_size) {
    reply = std::string(reinterpret_cast<const char*>(reply_bytes), reply_size);
  };

  TextInputPlugin handler(&messenger, engine());

  auto& codec = JsonMethodCodec::GetInstance();
  auto arguments =
      std::make_unique<rapidjson::Document>(rapidjson::kObjectType);
  auto& allocator = arguments->GetAllocator();
  arguments->AddMember("x", 0, allocator);
  arguments->AddMember("y", 0, allocator);
  arguments->AddMember("width", 0, allocator);
  arguments->AddMember("height", 0, allocator);

  auto message = codec.EncodeMethodCall(
      {"TextInput.setMarkedTextRect", std::move(arguments)});
  messenger.SimulateEngineMessage(kChannelName, message->data(),
                                  message->size(), reply_handler);

  EXPECT_EQ(
      reply,
      "[\"Internal Consistency Error\",\"Text input is not available because "
      "view with view_id=0 cannot be found\",null]");
}

TEST_F(TextInputPluginTest, SetAndUseMultipleClients) {
  UseEngineWithView();
  auto second_view = AddViewWithId(789);

  bool sent_message = false;
  flutter::TestBinaryMessenger messenger(
      [&sent_message](const std::string& /*channel*/,
                      const uint8_t* /*message*/, size_t /*message_size*/,
                      BinaryReply /*reply*/) { sent_message = true; });

  TextInputPlugin handler(&messenger, engine(), view_delegate());

  const auto set_client_and_send_message = [&](int client_id, int view_id) {
    auto args = std::make_unique<rapidjson::Document>(rapidjson::kArrayType);
    auto& allocator = args->GetAllocator();
    args->PushBack(client_id, allocator);
    rapidjson::Value client_config(rapidjson::kObjectType);
    client_config.AddMember(kViewId, view_id, allocator);
    args->PushBack(client_config, allocator);
    auto encoded = JsonMethodCodec::GetInstance().EncodeMethodCall(
        MethodCall<rapidjson::Document>(kSetClientMethod, std::move(args)));

    EXPECT_TRUE(messenger.SimulateEngineMessage(
        kChannelName, encoded->data(), encoded->size(),
        [](const uint8_t* /*reply*/, size_t /*reply_size*/) {}));

    sent_message = false;
    handler.ComposeBeginHook();
    EXPECT_TRUE(sent_message);
    sent_message = false;
    handler.ComposeChangeHook(u"4", 1);
    EXPECT_TRUE(sent_message);
    sent_message = false;
    handler.ComposeCommitHook();
    EXPECT_FALSE(sent_message);
    sent_message = false;
    handler.ComposeEndHook();
    EXPECT_TRUE(sent_message);
  };

  set_client_and_send_message(123, 456);
  set_client_and_send_message(123, 789);
}

TEST_F(TextInputPluginTest, OnViewRemovedResetsActiveView) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);

  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client_message = codec.EncodeMethodCall(
      {"TextInput.setClient",
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  messenger.SimulateEngineMessage(kChannelName, set_client_message->data(),
                                  set_client_message->size(), reply_handler);

  EXPECT_TRUE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetViewId(), 456);

  handler.OnViewRemoved(456);

  EXPECT_FALSE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetViewId(), 0);
}

TEST_F(TextInputPluginTest, OnViewRemovedIgnoresNonActiveView) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);

  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client_message = codec.EncodeMethodCall(
      {"TextInput.setClient",
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  messenger.SimulateEngineMessage(kChannelName, set_client_message->data(),
                                  set_client_message->size(), reply_handler);

  EXPECT_TRUE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetViewId(), 456);

  handler.OnViewRemoved(789);

  EXPECT_TRUE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetViewId(), 456);
}

TEST_F(TextInputPluginTest, OnViewRemovedIgnoresImplicitView) {
  UseEngineWithView();

  flutter::TestBinaryMessenger messenger(
      [](const std::string& /*channel*/, const uint8_t* /*message*/,
         size_t /*message_size*/, BinaryReply /*reply*/) {});
  BinaryReply reply_handler = [](const uint8_t* /*reply*/,
                                 size_t /*reply_size*/) {};

  TextInputPlugin handler(&messenger, engine(), view_delegate());
  TextInputPluginModifier modifier(&handler);

  auto& codec = JsonMethodCodec::GetInstance();
  auto set_client_message = codec.EncodeMethodCall(
      {"TextInput.setClient",
       EncodedClientConfig("TextInputType.text", "TextInputAction.done")});
  messenger.SimulateEngineMessage(kChannelName, set_client_message->data(),
                                  set_client_message->size(), reply_handler);

  EXPECT_TRUE(modifier.HasActiveModel());
  modifier.SetViewId(kImplicitViewId);

  handler.OnViewRemoved(kImplicitViewId);

  EXPECT_TRUE(modifier.HasActiveModel());
  EXPECT_EQ(modifier.GetViewId(), kImplicitViewId);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
