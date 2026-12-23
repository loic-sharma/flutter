// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_RENDERER_CONFIG_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_RENDERER_CONFIG_H_

#include <string>
#include <vector>

#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/egl/manager.h"
#include "flutter/shell/platform/windows/flutter_project_bundle.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/system_utils.h"

namespace flutter {

// Resolves whether Impeller should be enabled based on the project bundle's
// Impeller switch and environment/command-line switches.
bool ResolveImpellerEnabled(FlutterProjectBundle& project);

// Builds the command-line switches to pass to the Flutter engine based on
// |project|, |egl_manager|, and |enable_impeller|.
std::vector<std::string> BuildEngineSwitches(FlutterProjectBundle& project,
                                             const egl::Manager* egl_manager,
                                             bool enable_impeller);

// Creates and returns a FlutterRendererConfig that renders to the view (if any)
// of a FlutterWindowsEngine, using OpenGL (via ANGLE).
// The user_data received by the render callbacks refers to the
// FlutterWindowsEngine.
FlutterRendererConfig CreateOpenGLRendererConfig();

// Creates and returns a FlutterRendererConfig that renders to the view (if any)
// of a FlutterWindowsEngine, using software rasterization.
FlutterRendererConfig CreateSoftwareRendererConfig();

// Converts a LanguageInfo struct to a FlutterLocale struct. |info| must outlive
// the returned value, since the returned FlutterLocale has pointers into it.
FlutterLocale ConvertToFlutterLocale(const LanguageInfo& info);

// Converts a FlutterPlatformMessage to an equivalent FlutterDesktopMessage.
FlutterDesktopMessage ConvertToDesktopMessage(
    const FlutterPlatformMessage& engine_message);

}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_RENDERER_CONFIG_H_
