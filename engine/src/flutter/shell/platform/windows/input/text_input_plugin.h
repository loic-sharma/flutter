// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_TEXT_INPUT_PLUGIN_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_TEXT_INPUT_PLUGIN_H_

#include <array>
#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_channel.h"
#include "flutter/shell/platform/common/json_method_codec.h"
#include "flutter/shell/platform/common/text_editing_delta.h"
#include "flutter/shell/platform/common/text_input_model.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
// Include plugin_host.h (which pulls in flutter_export.h) before embedder.h.
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {

class Engine;

// Implements the flutter/textinput internal plugin for Windows.
class TextInputPlugin : public InternalPlugin {
 public:
  // Narrow delegate for view-scoped IME updates triggered by
  // flutter/textinput method calls.
  class ViewDelegate {
   public:
    virtual ~ViewDelegate() = default;

    virtual bool HasView(FlutterViewId view_id) const = 0;
    virtual void OnCursorRectUpdated(FlutterViewId view_id,
                                     const Rect& rect) = 0;
    virtual void OnResetImeComposing(FlutterViewId view_id) = 0;
  };

  TextInputPlugin(flutter::BinaryMessenger* messenger,
                  Engine* engine,
                  ViewDelegate* view_delegate = nullptr);

  ~TextInputPlugin() override;

  // Called when the Flutter engine receives a raw keyboard message.
  virtual void KeyboardHook(int key,
                            int scancode,
                            int action,
                            char32_t character,
                            bool extended,
                            bool was_down);

  // Called when the Flutter engine receives a keyboard character.
  virtual void TextHook(const std::u16string& text);

  // Called on an IME compose begin event.
  virtual void ComposeBeginHook();

  // Called on an IME compose commit event.
  virtual void ComposeCommitHook();

  // Called on an IME compose end event.
  virtual void ComposeEndHook();

  // Called on an IME composing region change event.
  virtual void ComposeChangeHook(const std::u16string& text, int cursor_pos);

  // Called when a view is removed from the engine.
  // Resets the active model and view id if the removed non-implicit view is
  // currently active for text input.
  void OnViewRemoved(FlutterViewId view_id);

 private:
  friend class TextInputPluginModifier;

  bool HasView(FlutterViewId view_id) const;
  void NotifyCursorRectUpdated(FlutterViewId view_id, const Rect& rect);
  void NotifyResetImeComposing(FlutterViewId view_id);

  void SendStateUpdate(const TextInputModel& model);
  void SendStateUpdateWithDelta(const TextInputModel& model,
                                const TextEditingDelta* delta);
  void EnterPressed(TextInputModel* model);

  void HandleMethodCall(
      const flutter::MethodCall<rapidjson::Document>& method_call,
      std::unique_ptr<flutter::MethodResult<rapidjson::Document>> result);

  Rect GetCursorRect() const;

  std::unique_ptr<flutter::MethodChannel<rapidjson::Document>> channel_;
  Engine* engine_;
  ViewDelegate* view_delegate_;

  int client_id_ = 0;
  FlutterViewId view_id_ = 0;
  std::unique_ptr<TextInputModel> active_model_;
  bool enable_delta_model_ = false;
  std::string input_type_;
  std::string input_action_;
  Rect composing_rect_;
  std::array<std::array<double, 4>, 4> editabletext_transform_ = {{
      {0.0, 0.0, 0.0, 0.0},
      {0.0, 0.0, 0.0, 0.0},
      {0.0, 0.0, 0.0, 0.0},
      {0.0, 0.0, 0.0, 0.0},
  }};

  FML_DISALLOW_COPY_AND_ASSIGN(TextInputPlugin);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_TEXT_INPUT_PLUGIN_H_
