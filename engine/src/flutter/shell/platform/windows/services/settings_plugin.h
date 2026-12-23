// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_SETTINGS_PLUGIN_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_SETTINGS_PLUGIN_H_

#include <windows.h>

#include <atomic>
#include <memory>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/basic_message_channel.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/binary_messenger.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/platform/event_watcher.h"
#include "rapidjson/document.h"

namespace flutter {
namespace windows_embedder {

// Used to look up and notify Flutter of user-configured system settings
// (alwaysUse24HourFormat, textScaleFactor, platformBrightness).
class SettingsPlugin : public InternalPlugin {
 public:
  enum struct PlatformBrightness { kDark, kLight };

  explicit SettingsPlugin(BinaryMessenger* messenger,
                          PlatformTaskRunner* task_runner);
  ~SettingsPlugin() override;

  // Sends settings (e.g., platform brightness) to the engine.
  void SendSettings();

  // Starts watching settings changes and notifies the engine of updates.
  virtual void StartWatching();

  // Stops watching settings changes. Called automatically on destruction.
  virtual void StopWatching();

  // Updates the high contrast status of the system.
  virtual void UpdateHighContrastMode(bool is_high_contrast);

 protected:
  virtual bool GetAlwaysUse24HourFormat();
  virtual float GetTextScaleFactor();
  virtual PlatformBrightness GetPreferredBrightness();

  virtual void WatchPreferredBrightnessChanged();
  virtual void WatchTextScaleFactorChanged();

  bool is_high_contrast_ = false;

 private:
  std::unique_ptr<BasicMessageChannel<rapidjson::Document>> channel_;

  HKEY preferred_brightness_reg_hkey_ = nullptr;
  HKEY text_scale_factor_reg_hkey_ = nullptr;

  std::unique_ptr<EventWatcher> preferred_brightness_changed_watcher_;
  std::unique_ptr<EventWatcher> text_scale_factor_changed_watcher_;

  PlatformTaskRunner* task_runner_ = nullptr;
  std::shared_ptr<std::atomic<bool>> alive_;

  FML_DISALLOW_COPY_AND_ASSIGN(SettingsPlugin);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_SERVICES_SETTINGS_PLUGIN_H_
