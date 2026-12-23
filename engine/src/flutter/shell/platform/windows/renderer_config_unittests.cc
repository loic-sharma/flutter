// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/renderer_config.h"

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "flutter/shell/platform/windows/flutter_windows_engine.h"
#include "flutter/shell/platform/windows/testing/egl/mock_context.h"
#include "flutter/shell/platform/windows/testing/egl/mock_manager.h"
#include "flutter/shell/platform/windows/testing/engine_modifier.h"
#include "flutter/shell/platform/windows/testing/flutter_windows_engine_builder.h"
#include "flutter/shell/platform/windows/testing/windows_test.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

namespace {

using ::testing::Contains;
using ::testing::NiceMock;
using ::testing::Not;
using ::testing::Return;

FlutterProjectBundle CreateProjectBundle(
    FlutterDesktopImpellerSwitch impeller_switch,
    bool enable_flutter_gpu = false,
    std::vector<std::string> switches = {}) {
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"C:\\foo\\flutter_assets";
  properties.icu_data_path = L"C:\\foo\\icudtl.dat";
  properties.impeller_switch = impeller_switch;
  properties.enable_flutter_gpu = enable_flutter_gpu;
  FlutterProjectBundle project(properties);
  if (!switches.empty()) {
    project.SetSwitches(switches);
  }
  return project;
}

}  // namespace

class RendererConfigTest : public WindowsTest {};

TEST(RendererConfigUnitTest, ResolveImpellerEnabledPrecedence) {
  {
    auto project = CreateProjectBundle(DefaultImpeller);
    EXPECT_TRUE(ResolveImpellerEnabled(project));
  }
  {
    auto project = CreateProjectBundle(EnabledImpeller);
    EXPECT_TRUE(ResolveImpellerEnabled(project));
  }
  {
    auto project = CreateProjectBundle(DisabledImpeller);
    EXPECT_FALSE(ResolveImpellerEnabled(project));
  }
  {
    auto project =
        CreateProjectBundle(DisabledImpeller, false, {"--enable-impeller"});
    EXPECT_TRUE(ResolveImpellerEnabled(project));
  }
  {
    auto project = CreateProjectBundle(DisabledImpeller, false,
                                       {"--enable-impeller=true"});
    EXPECT_TRUE(ResolveImpellerEnabled(project));
  }
  {
    auto project = CreateProjectBundle(EnabledImpeller, false,
                                       {"--enable-impeller=false"});
    EXPECT_FALSE(ResolveImpellerEnabled(project));
  }
}

TEST(RendererConfigUnitTest, BuildEngineSwitchesImpellerAndTopLeftOrigin) {
  auto project = CreateProjectBundle(EnabledImpeller);
  NiceMock<egl::MockManager> egl_manager;

  ON_CALL(egl_manager, surface_origin_is_top_left())
      .WillByDefault(Return(true));
  auto switches_top_left =
      BuildEngineSwitches(project, &egl_manager, /*enable_impeller=*/true);
  EXPECT_THAT(switches_top_left, Contains("--enable-impeller"));
  EXPECT_THAT(switches_top_left, Contains("--impeller-use-sdfs=true"));
  EXPECT_THAT(switches_top_left,
              Contains("--impeller-top-left-default-framebuffer-origin"));

  ON_CALL(egl_manager, surface_origin_is_top_left())
      .WillByDefault(Return(false));
  auto switches_bottom_left =
      BuildEngineSwitches(project, &egl_manager, /*enable_impeller=*/true);
  EXPECT_THAT(switches_bottom_left,
              Not(Contains("--impeller-top-left-default-framebuffer-origin")));
}

TEST(RendererConfigUnitTest, BuildEngineSwitchesRespectsExistingAndFlutterGpu) {
  auto project = CreateProjectBundle(
      EnabledImpeller, /*enable_flutter_gpu=*/true,
      {"--enable-impeller=true", "--impeller-use-sdfs=false"});

  auto switches =
      BuildEngineSwitches(project, nullptr, /*enable_impeller=*/true);
  EXPECT_THAT(switches, Contains("--enable-impeller=true"));
  EXPECT_THAT(switches, Not(Contains("--enable-impeller")));
  EXPECT_THAT(switches, Contains("--impeller-use-sdfs=false"));
  EXPECT_THAT(switches, Not(Contains("--impeller-use-sdfs=true")));
  EXPECT_THAT(switches, Contains("--enable-flutter-gpu"));

  auto disabled_project = CreateProjectBundle(DisabledImpeller);
  auto disabled_switches =
      BuildEngineSwitches(disabled_project, nullptr, /*enable_impeller=*/false);
  EXPECT_THAT(disabled_switches, Contains("--enable-impeller=false"));
}

TEST_F(RendererConfigTest, CreateOpenGLRendererConfigCallbacks) {
  FlutterRendererConfig config = CreateOpenGLRendererConfig();
  EXPECT_EQ(config.type, kOpenGL);
  EXPECT_EQ(config.open_gl.struct_size, sizeof(FlutterOpenGLRendererConfig));
  EXPECT_TRUE(config.open_gl.fbo_reset_after_present);
  EXPECT_NE(config.open_gl.make_current, nullptr);
  EXPECT_NE(config.open_gl.clear_current, nullptr);
  EXPECT_NE(config.open_gl.present, nullptr);
  EXPECT_NE(config.open_gl.fbo_with_frame_info_callback, nullptr);
  EXPECT_NE(config.open_gl.gl_proc_resolver, nullptr);
  EXPECT_NE(config.open_gl.make_resource_current, nullptr);
  EXPECT_NE(config.open_gl.gl_external_texture_frame_callback, nullptr);

  FlutterWindowsEngineBuilder builder{GetContext()};
  std::unique_ptr<FlutterWindowsEngine> engine = builder.Build();
  EngineModifier modifier(engine.get());

  modifier.SetEGLManager(nullptr);
  EXPECT_FALSE(config.open_gl.make_current(engine.get()));
  EXPECT_FALSE(config.open_gl.clear_current(engine.get()));
  EXPECT_FALSE(config.open_gl.make_resource_current(engine.get()));

  auto egl_manager = std::make_unique<NiceMock<egl::MockManager>>();
  NiceMock<egl::MockContext> render_context;
  NiceMock<egl::MockContext> resource_context;
  ON_CALL(*egl_manager, render_context())
      .WillByDefault(Return(&render_context));
  ON_CALL(*egl_manager, resource_context())
      .WillByDefault(Return(&resource_context));
  EXPECT_CALL(render_context, MakeCurrent()).WillOnce(Return(true));
  EXPECT_CALL(render_context, ClearCurrent()).WillOnce(Return(true));
  EXPECT_CALL(resource_context, MakeCurrent()).WillOnce(Return(true));
  modifier.SetEGLManager(std::move(egl_manager));

  EXPECT_TRUE(config.open_gl.make_current(engine.get()));
  EXPECT_TRUE(config.open_gl.clear_current(engine.get()));
  EXPECT_TRUE(config.open_gl.make_resource_current(engine.get()));
}

TEST(RendererConfigUnitTest, CreateSoftwareRendererConfig) {
  FlutterRendererConfig config = CreateSoftwareRendererConfig();
  EXPECT_EQ(config.type, kSoftware);
  EXPECT_EQ(config.software.struct_size, sizeof(FlutterSoftwareRendererConfig));
  EXPECT_NE(config.software.surface_present_callback, nullptr);
}

TEST(RendererConfigUnitTest, ConvertToFlutterLocale) {
  LanguageInfo full_info{"en", "US", "Latn"};
  FlutterLocale full_locale = ConvertToFlutterLocale(full_info);
  EXPECT_EQ(full_locale.struct_size, sizeof(FlutterLocale));
  EXPECT_STREQ(full_locale.language_code, "en");
  EXPECT_STREQ(full_locale.country_code, "US");
  EXPECT_STREQ(full_locale.script_code, "Latn");

  LanguageInfo minimal_info{"fr", "", ""};
  FlutterLocale minimal_locale = ConvertToFlutterLocale(minimal_info);
  EXPECT_STREQ(minimal_locale.language_code, "fr");
  EXPECT_EQ(minimal_locale.country_code, nullptr);
  EXPECT_EQ(minimal_locale.script_code, nullptr);
}

TEST(RendererConfigUnitTest, ConvertToDesktopMessage) {
  const uint8_t payload[] = {1, 2, 3};
  auto* response_handle =
      reinterpret_cast<const FlutterPlatformMessageResponseHandle*>(42);
  FlutterPlatformMessage engine_message = {};
  engine_message.struct_size = sizeof(FlutterPlatformMessage);
  engine_message.channel = "test/channel";
  engine_message.message = payload;
  engine_message.message_size = sizeof(payload);
  engine_message.response_handle = response_handle;

  FlutterDesktopMessage desktop_message =
      ConvertToDesktopMessage(engine_message);
  EXPECT_EQ(desktop_message.struct_size, sizeof(FlutterDesktopMessage));
  EXPECT_STREQ(desktop_message.channel, "test/channel");
  EXPECT_EQ(desktop_message.message, payload);
  EXPECT_EQ(desktop_message.message_size, sizeof(payload));
  EXPECT_EQ(desktop_message.response_handle, response_handle);
}

}  // namespace testing
}  // namespace flutter
