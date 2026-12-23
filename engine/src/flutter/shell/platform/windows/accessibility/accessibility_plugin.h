// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_PLUGIN_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_PLUGIN_H_

#include <memory>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/basic_message_channel.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"

// Include windows_embedder/core/plugin_host.h before embedder.h so
// FLUTTER_EXPORT matches common/public/flutter_export.h.
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {

// Handles messages on the `flutter/accessibility` channel.
//
// Legacy Flutter has a few different accessibility message types
// (announce, tooltip, focus, tap). Windows currently handles announcements
// and ignores tooltips cleanly while replying with an empty value.
class AccessibilityPlugin : public InternalPlugin {
 public:
  // Narrow interface for querying semantics state and announcing alerts.
  class Delegate {
   public:
    virtual ~Delegate() = default;

    // Returns whether semantics are currently enabled.
    virtual bool IsSemanticsEnabled() const = 0;

    // Announces |message| as an accessibility alert on the view identified by
    // |view_id|.
    virtual void Announce(FlutterViewId view_id,
                          const std::wstring& message) = 0;
  };

  // Registers the `flutter/accessibility` channel handler on |messenger|.
  static void SetUp(BinaryMessenger* messenger, Delegate* delegate);

  explicit AccessibilityPlugin(Delegate* delegate);
  ~AccessibilityPlugin() override;

  // Attaches this plugin's message handler to |messenger|.
  void RegisterWithMessenger(BinaryMessenger* messenger);

 private:
  void HandleMessage(const EncodableValue& message,
                     MessageReply<EncodableValue> reply);

  // Handles a request to announce a message to assistive technologies.
  void HandleAnnounce(const EncodableMap& data);

  // Handles a tooltip announcement request.
  void HandleTooltip(const EncodableMap& data);

  Delegate* delegate_;
  std::unique_ptr<BasicMessageChannel<EncodableValue>> channel_;

  FML_DISALLOW_COPY_AND_ASSIGN(AccessibilityPlugin);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_ACCESSIBILITY_ACCESSIBILITY_PLUGIN_H_
