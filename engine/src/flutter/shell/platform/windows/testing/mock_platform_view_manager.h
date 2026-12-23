// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_PLATFORM_VIEW_MANAGER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_PLATFORM_VIEW_MANAGER_H_

#include <optional>
#include <string_view>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/services/platform_view_plugin.h"
#include "gmock/gmock.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

class MockPlatformViewManager : public PlatformViewPlugin {
 public:
  explicit MockPlatformViewManager(BinaryMessenger* messenger = nullptr,
                                   PlatformTaskRunner* task_runner = nullptr)
      : PlatformViewPlugin(messenger, task_runner) {}

  ~MockPlatformViewManager() override = default;

  MOCK_METHOD(bool,
              AddPlatformView,
              (PlatformViewId id, std::string_view type_name),
              (override));

  MOCK_METHOD(bool,
              FocusPlatformView,
              (PlatformViewId id, FocusChangeDirection direction, bool focus),
              (override));

  MOCK_METHOD(std::optional<HWND>,
              GetNativeHandleForId,
              (PlatformViewId id),
              (const, override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockPlatformViewManager);
};

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_MOCK_PLATFORM_VIEW_MANAGER_H_
