// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_API_API_HANDLES_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_API_API_HANDLES_H_

#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"

namespace flutter {
namespace windows_embedder {

class Engine;
class FlutterDesktopMessenger;
class FlutterView;
class FlutterViewController;
class TextureRegistrar;

inline Engine* ToEngine(FlutterDesktopEngineRef ref) {
  return reinterpret_cast<Engine*>(ref);
}

inline FlutterDesktopEngineRef FromEngine(Engine* engine) {
  return reinterpret_cast<FlutterDesktopEngineRef>(engine);
}

inline FlutterView* ToView(FlutterDesktopViewRef ref) {
  return reinterpret_cast<FlutterView*>(ref);
}

inline FlutterDesktopViewRef FromView(FlutterView* view) {
  return reinterpret_cast<FlutterDesktopViewRef>(view);
}

inline FlutterViewController* ToViewController(
    FlutterDesktopViewControllerRef ref) {
  return reinterpret_cast<FlutterViewController*>(ref);
}

inline FlutterDesktopViewControllerRef FromViewController(
    FlutterViewController* controller) {
  return reinterpret_cast<FlutterDesktopViewControllerRef>(controller);
}

inline TextureRegistrar* ToTextureRegistrar(
    FlutterDesktopTextureRegistrarRef ref) {
  return reinterpret_cast<TextureRegistrar*>(ref);
}

inline FlutterDesktopTextureRegistrarRef FromTextureRegistrar(
    TextureRegistrar* registrar) {
  return reinterpret_cast<FlutterDesktopTextureRegistrarRef>(registrar);
}

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_API_API_HANDLES_H_
