// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_FLUTTER_WINDOWS_ENGINE_BUILDER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_FLUTTER_WINDOWS_ENGINE_BUILDER_H_

#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/core/engine.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/testing/windows_test_context.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

class FlutterWindowsEngineBuilder {
 public:
  explicit FlutterWindowsEngineBuilder(
      flutter::testing::WindowsTestContext& context);
  ~FlutterWindowsEngineBuilder();

  void SetDartEntrypoint(std::string entrypoint);
  void AddDartEntrypointArgument(std::string arg);
  void SetSwitches(std::vector<std::string> switches);
  void SetImpellerSwitch(FlutterDesktopImpellerSwitch impeller_switch);
  void SetEnableFlutterGpu(bool enable_flutter_gpu);
  void SetWindowsProcTable(
      std::shared_ptr<WindowsProcTable> windows_proc_table);

  std::unique_ptr<Engine> Build();

 private:
  flutter::testing::WindowsTestContext& context_;
  FlutterDesktopEngineProperties properties_ = {};
  std::string dart_entrypoint_;
  std::vector<std::string> dart_entrypoint_arguments_;
  std::vector<std::string> switches_;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterWindowsEngineBuilder);
};

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_TESTING_FLUTTER_WINDOWS_ENGINE_BUILDER_H_
