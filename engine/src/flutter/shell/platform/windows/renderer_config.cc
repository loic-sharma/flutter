// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/renderer_config.h"

#include <EGL/egl.h>

#include <algorithm>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/flutter_windows_engine.h"

namespace flutter {

bool ResolveImpellerEnabled(FlutterProjectBundle& project) {
  auto switches = project.GetSwitches();
  bool enable_impeller = true;
  if (project.impeller_switch() == FlutterImpellerSwitch::Enabled) {
    enable_impeller = true;
  } else if (project.impeller_switch() == FlutterImpellerSwitch::Disabled) {
    enable_impeller = false;
  }
  for (const auto& env_switch : switches) {
    if (env_switch == "--enable-impeller" ||
        env_switch == "--enable-impeller=true") {
      enable_impeller = true;
    } else if (env_switch == "--enable-impeller=false") {
      enable_impeller = false;
    }
  }
  return enable_impeller;
}

std::vector<std::string> BuildEngineSwitches(FlutterProjectBundle& project,
                                             const egl::Manager* egl_manager,
                                             bool enable_impeller) {
  std::vector<std::string> switches = project.GetSwitches();
  if (enable_impeller) {
    if (std::find(switches.begin(), switches.end(),
                  "--impeller-use-sdfs=true") == switches.end() &&
        std::find(switches.begin(), switches.end(),
                  "--impeller-use-sdfs=false") == switches.end()) {
      switches.push_back("--impeller-use-sdfs=true");
    }
    if (std::find(switches.begin(), switches.end(), "--enable-impeller") ==
            switches.end() &&
        std::find(switches.begin(), switches.end(), "--enable-impeller=true") ==
            switches.end()) {
      // Impeller was enabled programmatically, so forward the switch to the
      // engine.
      switches.push_back("--enable-impeller");
    }
    if (egl_manager && egl_manager->surface_origin_is_top_left()) {
      // ANGLE gave us a window surface with an inverted Y axis, so the default
      // framebuffer is top-down. Tell Impeller so that it stores backing store
      // contents in the same orientation and the presenting blit stays a
      // straight copy.
      switches.push_back("--impeller-top-left-default-framebuffer-origin");
    }
  } else if (project.impeller_switch() == FlutterImpellerSwitch::Disabled) {
    if (std::find(switches.begin(), switches.end(),
                  "--enable-impeller=false") == switches.end()) {
      // Impeller was disabled programmatically, so forward the switch to the
      // engine.
      switches.push_back("--enable-impeller=false");
    }
  }
  if (project.enable_flutter_gpu()) {
    if (std::find(switches.begin(), switches.end(), "--enable-flutter-gpu") ==
            switches.end() &&
        std::find(switches.begin(), switches.end(),
                  "--enable-flutter-gpu=true") == switches.end()) {
      // Flutter GPU was enabled programmatically, so forward the switch to
      // the engine.
      switches.push_back("--enable-flutter-gpu");
    }
  }
  return switches;
}

FlutterRendererConfig CreateOpenGLRendererConfig() {
  FlutterRendererConfig config = {};
  config.type = kOpenGL;
  config.open_gl.struct_size = sizeof(config.open_gl);
  config.open_gl.make_current = [](void* user_data) -> bool {
    auto host = static_cast<FlutterWindowsEngine*>(user_data);
    if (!host->egl_manager()) {
      return false;
    }
    return host->egl_manager()->render_context()->MakeCurrent();
  };
  config.open_gl.clear_current = [](void* user_data) -> bool {
    auto host = static_cast<FlutterWindowsEngine*>(user_data);
    if (!host->egl_manager()) {
      return false;
    }
    return host->egl_manager()->render_context()->ClearCurrent();
  };
  config.open_gl.present = [](void* user_data) -> bool { FML_UNREACHABLE(); };
  config.open_gl.fbo_reset_after_present = true;
  config.open_gl.fbo_with_frame_info_callback =
      [](void* user_data, const FlutterFrameInfo* info) -> uint32_t {
    FML_UNREACHABLE();
  };
  config.open_gl.gl_proc_resolver = [](void* user_data,
                                       const char* what) -> void* {
    return reinterpret_cast<void*>(eglGetProcAddress(what));
  };
  config.open_gl.make_resource_current = [](void* user_data) -> bool {
    auto host = static_cast<FlutterWindowsEngine*>(user_data);
    if (!host->egl_manager()) {
      return false;
    }
    return host->egl_manager()->resource_context()->MakeCurrent();
  };
  config.open_gl.gl_external_texture_frame_callback =
      [](void* user_data, int64_t texture_id, size_t width, size_t height,
         FlutterOpenGLTexture* texture) -> bool {
    auto host = static_cast<FlutterWindowsEngine*>(user_data);
    if (!host->texture_registrar()) {
      return false;
    }
    return host->texture_registrar()->PopulateTexture(texture_id, width, height,
                                                      texture);
  };
  return config;
}

FlutterRendererConfig CreateSoftwareRendererConfig() {
  FlutterRendererConfig config = {};
  config.type = kSoftware;
  config.software.struct_size = sizeof(config.software);
  config.software.surface_present_callback =
      [](void* user_data, const void* allocation, size_t row_bytes,
         size_t height) {
        FML_UNREACHABLE();
        return false;
      };
  return config;
}

FlutterLocale ConvertToFlutterLocale(const LanguageInfo& info) {
  FlutterLocale locale = {};
  locale.struct_size = sizeof(FlutterLocale);
  locale.language_code = info.language.c_str();
  if (!info.region.empty()) {
    locale.country_code = info.region.c_str();
  }
  if (!info.script.empty()) {
    locale.script_code = info.script.c_str();
  }
  return locale;
}

FlutterDesktopMessage ConvertToDesktopMessage(
    const FlutterPlatformMessage& engine_message) {
  FlutterDesktopMessage message = {};
  message.struct_size = sizeof(message);
  message.channel = engine_message.channel;
  message.message = engine_message.message;
  message.message_size = engine_message.message_size;
  message.response_handle = engine_message.response_handle;
  return message;
}

}  // namespace flutter
