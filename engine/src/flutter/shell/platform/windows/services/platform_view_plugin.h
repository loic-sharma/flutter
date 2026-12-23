// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_PLUGIN_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_PLUGIN_H_

#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/encodable_value.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_channel.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/services/platform_view_manager.h"

namespace flutter {
namespace windows_embedder {

// Handles the `flutter/platform_views` StandardMethodCodec channel (`create`
// and `focus`) and delegates lifecycle/type tracking to PlatformViewManager.
class PlatformViewPlugin : public InternalPlugin, public PlatformViewManager {
 public:
  explicit PlatformViewPlugin(PlatformTaskRunner* task_runner = nullptr);
  PlatformViewPlugin(BinaryMessenger* messenger,
                     PlatformTaskRunner* task_runner);
  ~PlatformViewPlugin() override;

  // Attaches this plugin's `flutter/platform_views` method call handler to
  // |messenger|.
  void RegisterWithMessenger(BinaryMessenger* messenger);

 private:
  void HandleMethodCall(const MethodCall<EncodableValue>& call,
                        std::unique_ptr<MethodResult<EncodableValue>> result);

  void HandleCreate(const EncodableMap& args,
                    std::unique_ptr<MethodResult<EncodableValue>> result);

  void HandleFocus(const EncodableMap& args,
                   std::unique_ptr<MethodResult<EncodableValue>> result);

  std::unique_ptr<MethodChannel<EncodableValue>> channel_;

  FML_DISALLOW_COPY_AND_ASSIGN(PlatformViewPlugin);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_PLATFORM_VIEW_PLUGIN_H_
