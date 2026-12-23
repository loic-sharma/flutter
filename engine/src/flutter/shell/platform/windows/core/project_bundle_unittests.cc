// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/project_bundle.h"

#include <cstdlib>

#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

TEST(ProjectBundleTest, BasicPropertiesAbsolutePaths) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"C:\\foo\\flutter_assets";
  properties.icu_data_path = L"C:\\foo\\icudtl.dat";

  ProjectBundle project(properties);

  EXPECT_TRUE(project.HasValidPaths());
  EXPECT_EQ(project.assets_path().string(), "C:\\foo\\flutter_assets");
  EXPECT_EQ(project.icu_path().string(), "C:\\foo\\icudtl.dat");
}

TEST(ProjectBundleTest, BasicPropertiesRelativePaths) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  ProjectBundle project(properties);

  EXPECT_TRUE(project.HasValidPaths());
  EXPECT_TRUE(project.assets_path().is_absolute());
  EXPECT_EQ(project.assets_path().filename().string(), "flutter_assets");
  EXPECT_TRUE(project.icu_path().is_absolute());
  EXPECT_EQ(project.icu_path().filename().string(), "icudtl.dat");
}

TEST(ProjectBundleTest, NullPathsAreInvalid) {
  FlutterDesktopEngineProperties properties = {};
  ProjectBundle project(properties);
  EXPECT_FALSE(project.HasValidPaths());
}

TEST(ProjectBundleTest, EnableFlutterGpu) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  ProjectBundle default_project(properties);
  EXPECT_FALSE(default_project.enable_flutter_gpu());

  properties.enable_flutter_gpu = true;
  ProjectBundle project(properties);
  EXPECT_TRUE(project.enable_flutter_gpu());
}

TEST(ProjectBundleTest, SwitchesEmpty) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  _putenv_s("FLUTTER_ENGINE_SWITCHES", "");

  ProjectBundle project(properties);
  EXPECT_EQ(project.GetSwitches().size(), 0u);
}

TEST(ProjectBundleTest, DartEntrypointArguments) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  std::vector<const char*> test_arguments = {"arg1", "arg2"};
  properties.dart_entrypoint_argc = static_cast<int>(test_arguments.size());
  properties.dart_entrypoint_argv = test_arguments.data();

  ProjectBundle project(properties);

  const std::vector<std::string>& retrieved_arguments =
      project.dart_entrypoint_arguments();
  ASSERT_EQ(retrieved_arguments.size(), 2u);
  EXPECT_EQ(retrieved_arguments[0], "arg1");
  EXPECT_EQ(retrieved_arguments[1], "arg2");
}

#ifndef FLUTTER_RELEASE
TEST(ProjectBundleTest, Switches) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  _putenv_s("FLUTTER_ENGINE_SWITCHES", "2");
  _putenv_s("FLUTTER_ENGINE_SWITCH_1", "abc");
  _putenv_s("FLUTTER_ENGINE_SWITCH_2", "foo=\"bar, baz\"");

  ProjectBundle project(properties);

  std::vector<std::string> switches = project.GetSwitches();
  _putenv_s("FLUTTER_ENGINE_SWITCHES", "");

  ASSERT_EQ(switches.size(), 2u);
  EXPECT_EQ(switches[0], "--abc");
  EXPECT_EQ(switches[1], "--foo=\"bar, baz\"");
}

TEST(ProjectBundleTest, MaxD3DFeatureLevel) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"foo\\flutter_assets";
  properties.icu_data_path = L"foo\\icudtl.dat";

  _putenv_s("FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL", "10_0");
  ProjectBundle project_10_0(properties);

  _putenv_s("FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL", "invalid");
  ProjectBundle project_invalid(properties);

  _putenv_s("FLUTTER_WINDOWS_MAX_D3D_FEATURE_LEVEL", "");

  ASSERT_TRUE(project_10_0.max_d3d_feature_level().has_value());
  EXPECT_EQ(project_10_0.max_d3d_feature_level()->major, 10);
  EXPECT_EQ(project_10_0.max_d3d_feature_level()->minor, 0);
  EXPECT_EQ(project_invalid.max_d3d_feature_level(), std::nullopt);
}
#endif  // !FLUTTER_RELEASE

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
