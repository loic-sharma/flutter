// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PROJECT_BUNDLE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PROJECT_BUNDLE_H_

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"

namespace flutter {
namespace windows_embedder {

// Caps the D3D11 feature level requested from ANGLE in tests.
struct D3DFeatureLevel {
  int major = 0;
  int minor = 0;

  bool operator==(const D3DFeatureLevel&) const = default;
};

using UniqueAotDataPtr =
    std::unique_ptr<_FlutterEngineAOTData, FlutterEngineCollectAOTDataFnPtr>;

enum class FlutterGpuPreference {
  NoPreference,
  LowPowerPreference,
  HighPerformancePreference,
};

enum class FlutterUIThreadPolicy {
  Default,
  RunOnPlatformThread,
  RunOnSeparateThread,
};

enum class FlutterAccessibilityMode {
  Default,
  IAccessible,
  IAccessibleEx,
};

enum class FlutterImpellerSwitch {
  Default,
  Enabled,
  Disabled,
};

// The configuration data associated with a Flutter project needed to run it in
// an engine.
class ProjectBundle {
 public:
  explicit ProjectBundle(const FlutterDesktopEngineProperties& properties);
  ~ProjectBundle();

  bool HasValidPaths() const;

  const std::filesystem::path& assets_path() const { return assets_path_; }
  const std::filesystem::path& icu_path() const { return icu_path_; }

  std::vector<std::string> GetSwitches() const;
  void SetSwitches(const std::vector<std::string>& switches);

  UniqueAotDataPtr LoadAotData(
      const FlutterEngineProcTable& engine_procs) const;

  const std::string& dart_entrypoint() const { return dart_entrypoint_; }
  const std::vector<std::string>& dart_entrypoint_arguments() const {
    return dart_entrypoint_arguments_;
  }

  FlutterGpuPreference gpu_preference() const { return gpu_preference_; }
  FlutterUIThreadPolicy ui_thread_policy() const { return ui_thread_policy_; }
  FlutterAccessibilityMode accessibility_mode() const {
    return accessibility_mode_;
  }
  FlutterImpellerSwitch impeller_switch() const { return impeller_switch_; }
  bool enable_flutter_gpu() const { return enable_flutter_gpu_; }
  std::optional<D3DFeatureLevel> max_d3d_feature_level() const {
    return max_d3d_feature_level_;
  }

 private:
  std::filesystem::path assets_path_;
  std::filesystem::path icu_path_;
  std::filesystem::path aot_library_path_;
  std::string dart_entrypoint_;
  std::vector<std::string> dart_entrypoint_arguments_;
  std::vector<std::string> engine_switches_;

  FlutterGpuPreference gpu_preference_ = FlutterGpuPreference::NoPreference;
  FlutterUIThreadPolicy ui_thread_policy_ = FlutterUIThreadPolicy::Default;
  FlutterAccessibilityMode accessibility_mode_ =
      FlutterAccessibilityMode::Default;
  FlutterImpellerSwitch impeller_switch_ = FlutterImpellerSwitch::Default;
  bool enable_flutter_gpu_ = false;
  std::optional<D3DFeatureLevel> max_d3d_feature_level_;
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PROJECT_BUNDLE_H_
