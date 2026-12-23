// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/project_bundle.h"

#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <string_view>

#include "flutter/fml/logging.h"
#include "flutter/fml/string_conversion.h"
#include "flutter/shell/platform/common/engine_switches.h"  // nogncheck
#include "flutter/shell/platform/common/path_utils.h"
#include "third_party/abseil-cpp/absl/status/statusor.h"

namespace flutter {
namespace windows_embedder {

namespace {

absl::StatusOr<D3DFeatureLevel> ParseD3DFeatureLevel(std::string_view value) {
  const absl::Status invalid_status =
      absl::InvalidArgumentError("expected a feature level such as 10_0");
  const size_t separator = value.find('_');
  if (separator == std::string_view::npos) {
    return invalid_status;
  }
  const char* major_begin = value.data();
  const char* major_end = major_begin + separator;
  const char* minor_begin = major_end + 1;
  const char* minor_end = value.data() + value.size();

  int major = 0;
  int minor = 0;
  auto major_result = std::from_chars(major_begin, major_end, major);
  auto minor_result = std::from_chars(minor_begin, minor_end, minor);
  if (major_result.ec != std::errc() || major_result.ptr != major_end ||
      minor_result.ec != std::errc() || minor_result.ptr != minor_end) {
    return invalid_status;
  }
  return D3DFeatureLevel{major, minor};
}

std::optional<D3DFeatureLevel> GetMaxD3DFeatureLevelFromEnvironment() {
#ifndef FLUTTER_RELEASE
  constexpr char kKey[] = "FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL";
  const char* value = std::getenv(kKey);
  if (value == nullptr || value[0] == '\0') {
    return std::nullopt;
  }
  absl::StatusOr<D3DFeatureLevel> level = ParseD3DFeatureLevel(value);
  if (!level.ok()) {
    FML_LOG(WARNING) << "Ignoring " << kKey << "=" << value << ": "
                     << level.status().message();
    return std::nullopt;
  }
  return level.value();
#else
  return std::nullopt;
#endif  // !FLUTTER_RELEASE
}

}  // namespace

ProjectBundle::ProjectBundle(const FlutterDesktopEngineProperties& properties) {
  if (properties.assets_path != nullptr) {
    assets_path_ = std::filesystem::path(properties.assets_path);
  }
  if (properties.icu_data_path != nullptr) {
    icu_path_ = std::filesystem::path(properties.icu_data_path);
  }
  if (properties.aot_library_path != nullptr) {
    aot_library_path_ = std::filesystem::path(properties.aot_library_path);
  }

  if (properties.dart_entrypoint != nullptr &&
      properties.dart_entrypoint[0] != '\0') {
    dart_entrypoint_ = properties.dart_entrypoint;
  }

  if (properties.dart_entrypoint_argv != nullptr) {
    for (int i = 0; i < properties.dart_entrypoint_argc; i++) {
      if (properties.dart_entrypoint_argv[i] != nullptr) {
        dart_entrypoint_arguments_.emplace_back(
            properties.dart_entrypoint_argv[i]);
      }
    }
  }

  gpu_preference_ =
      static_cast<FlutterGpuPreference>(properties.gpu_preference);
  ui_thread_policy_ =
      static_cast<FlutterUIThreadPolicy>(properties.ui_thread_policy);
  accessibility_mode_ =
      static_cast<FlutterAccessibilityMode>(properties.accessibility_mode);
  impeller_switch_ =
      static_cast<FlutterImpellerSwitch>(properties.impeller_switch);
  enable_flutter_gpu_ = properties.enable_flutter_gpu;
  max_d3d_feature_level_ = GetMaxD3DFeatureLevelFromEnvironment();

  if ((!assets_path_.empty() && assets_path_.is_relative()) ||
      (!icu_path_.empty() && icu_path_.is_relative()) ||
      (!aot_library_path_.empty() && aot_library_path_.is_relative())) {
    std::filesystem::path executable_location = GetExecutableDirectory();
    if (executable_location.empty()) {
      FML_LOG(ERROR)
          << "Unable to find executable location to resolve resource paths.";
      assets_path_.clear();
      icu_path_.clear();
    } else {
      if (!assets_path_.empty() && assets_path_.is_relative()) {
        assets_path_ = executable_location / assets_path_;
      }
      if (!icu_path_.empty() && icu_path_.is_relative()) {
        icu_path_ = executable_location / icu_path_;
      }
      if (!aot_library_path_.empty() && aot_library_path_.is_relative()) {
        aot_library_path_ = executable_location / aot_library_path_;
      }
    }
  }
}

ProjectBundle::~ProjectBundle() = default;

bool ProjectBundle::HasValidPaths() const {
  return !assets_path_.empty() && !icu_path_.empty();
}

UniqueAotDataPtr ProjectBundle::LoadAotData(
    const FlutterEngineProcTable& engine_procs) const {
  if (aot_library_path_.empty()) {
    FML_LOG(ERROR)
        << "Attempted to load AOT data, but no aot_library_path was provided.";
    return UniqueAotDataPtr(nullptr, nullptr);
  }
  if (!std::filesystem::exists(aot_library_path_)) {
    FML_LOG(ERROR) << "Can't load AOT data from " << aot_library_path_
                   << "; no such file.";
    return UniqueAotDataPtr(nullptr, nullptr);
  }
  std::string path_string = fml::PathToUtf8(aot_library_path_);
  FlutterEngineAOTDataSource source = {};
  source.type = kFlutterEngineAOTDataSourceTypeElfPath;
  source.elf_path = path_string.c_str();
  FlutterEngineAOTData data = nullptr;
  auto result = engine_procs.CreateAOTData(&source, &data);
  if (result != kSuccess) {
    FML_LOG(ERROR) << "Failed to load AOT data from: " << path_string;
    return UniqueAotDataPtr(nullptr, nullptr);
  }
  return UniqueAotDataPtr(data, engine_procs.CollectAOTData);
}

void ProjectBundle::SetSwitches(const std::vector<std::string>& switches) {
  engine_switches_ = switches;
}

std::vector<std::string> ProjectBundle::GetSwitches() const {
  if (engine_switches_.empty()) {
    return GetSwitchesFromEnvironment();
  }
  std::vector<std::string> switches;
  switches.insert(switches.end(), engine_switches_.begin(),
                  engine_switches_.end());
  auto env_switches = GetSwitchesFromEnvironment();
  switches.insert(switches.end(), env_switches.begin(), env_switches.end());
  return switches;
}

}  // namespace windows_embedder
}  // namespace flutter
