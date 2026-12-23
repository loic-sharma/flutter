// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/settings_plugin.h"

#include "flutter/shell/platform/common/json_message_codec.h"
#include "flutter/shell/platform/windows/platform/system_utils.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kChannelName[] = "flutter/settings";

constexpr char kAlwaysUse24HourFormat[] = "alwaysUse24HourFormat";
constexpr char kTextScaleFactor[] = "textScaleFactor";
constexpr char kPlatformBrightness[] = "platformBrightness";

constexpr char kPlatformBrightnessDark[] = "dark";
constexpr char kPlatformBrightnessLight[] = "light";

constexpr wchar_t kGetPreferredBrightnessRegKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t kGetPreferredBrightnessRegValue[] = L"AppsUseLightTheme";

constexpr wchar_t kGetTextScaleFactorRegKey[] =
    L"Software\\Microsoft\\Accessibility";
constexpr wchar_t kGetTextScaleFactorRegValue[] = L"TextScaleFactor";

int GetLuminance(DWORD color) {
  int r = GetRValue(color);
  int g = GetGValue(color);
  int b = GetBValue(color);
  return (r + r + r + b + (g << 2)) >> 3;
}

SettingsPlugin::PlatformBrightness GetThemeBrightness() {
  DWORD use_light_theme = 0;
  DWORD use_light_theme_size = sizeof(use_light_theme);
  LONG result =
      ::RegGetValueW(HKEY_CURRENT_USER, kGetPreferredBrightnessRegKey,
                     kGetPreferredBrightnessRegValue, RRF_RT_REG_DWORD, nullptr,
                     &use_light_theme, &use_light_theme_size);

  if (result == ERROR_SUCCESS) {
    return use_light_theme ? SettingsPlugin::PlatformBrightness::kLight
                           : SettingsPlugin::PlatformBrightness::kDark;
  }
  return SettingsPlugin::PlatformBrightness::kLight;
}

}  // namespace

SettingsPlugin::SettingsPlugin(BinaryMessenger* messenger,
                               PlatformTaskRunner* task_runner)
    : channel_(std::make_unique<BasicMessageChannel<rapidjson::Document>>(
          messenger,
          kChannelName,
          &JsonMessageCodec::GetInstance())),
      task_runner_(task_runner),
      alive_(std::make_shared<std::atomic<bool>>(true)) {}

SettingsPlugin::~SettingsPlugin() {
  StopWatching();
}

void SettingsPlugin::SendSettings() {
  rapidjson::Document settings(rapidjson::kObjectType);
  auto& allocator = settings.GetAllocator();
  settings.AddMember(kAlwaysUse24HourFormat, GetAlwaysUse24HourFormat(),
                     allocator);
  settings.AddMember(kTextScaleFactor, GetTextScaleFactor(), allocator);

  if (GetPreferredBrightness() == PlatformBrightness::kDark) {
    settings.AddMember(kPlatformBrightness, kPlatformBrightnessDark, allocator);
  } else {
    settings.AddMember(kPlatformBrightness, kPlatformBrightnessLight,
                       allocator);
  }
  channel_->Send(settings);
}

void SettingsPlugin::StartWatching() {
  if (!alive_->load()) {
    alive_ = std::make_shared<std::atomic<bool>>(true);
  }

  if (preferred_brightness_reg_hkey_ == nullptr) {
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kGetPreferredBrightnessRegKey, 0,
                        KEY_NOTIFY,
                        &preferred_brightness_reg_hkey_) != ERROR_SUCCESS) {
      preferred_brightness_reg_hkey_ = nullptr;
    }
  }
  if (text_scale_factor_reg_hkey_ == nullptr) {
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, kGetTextScaleFactorRegKey, 0,
                        KEY_NOTIFY,
                        &text_scale_factor_reg_hkey_) != ERROR_SUCCESS) {
      text_scale_factor_reg_hkey_ = nullptr;
    }
  }

  if (preferred_brightness_reg_hkey_ != nullptr) {
    WatchPreferredBrightnessChanged();
  }
  if (text_scale_factor_reg_hkey_ != nullptr) {
    WatchTextScaleFactorChanged();
  }
}

void SettingsPlugin::StopWatching() {
  alive_->store(false);
  preferred_brightness_changed_watcher_.reset();
  text_scale_factor_changed_watcher_.reset();

  if (preferred_brightness_reg_hkey_ != nullptr) {
    ::RegCloseKey(preferred_brightness_reg_hkey_);
    preferred_brightness_reg_hkey_ = nullptr;
  }
  if (text_scale_factor_reg_hkey_ != nullptr) {
    ::RegCloseKey(text_scale_factor_reg_hkey_);
    text_scale_factor_reg_hkey_ = nullptr;
  }
}

bool SettingsPlugin::GetAlwaysUse24HourFormat() {
  return Prefer24HourTime(GetUserTimeFormat());
}

float SettingsPlugin::GetTextScaleFactor() {
  DWORD text_scale_factor = 0;
  DWORD text_scale_factor_size = sizeof(text_scale_factor);
  LONG result = ::RegGetValueW(
      HKEY_CURRENT_USER, kGetTextScaleFactorRegKey, kGetTextScaleFactorRegValue,
      RRF_RT_REG_DWORD, nullptr, &text_scale_factor, &text_scale_factor_size);

  if (result == ERROR_SUCCESS) {
    return static_cast<float>(text_scale_factor) / 100.0f;
  }
  return 1.0f;
}

SettingsPlugin::PlatformBrightness SettingsPlugin::GetPreferredBrightness() {
  if (is_high_contrast_) {
    DWORD window_color = ::GetSysColor(COLOR_WINDOW);
    int luminance = GetLuminance(window_color);
    return luminance >= 127 ? PlatformBrightness::kLight
                            : PlatformBrightness::kDark;
  }
  return GetThemeBrightness();
}

void SettingsPlugin::WatchPreferredBrightnessChanged() {
  auto alive = alive_;
  preferred_brightness_changed_watcher_ =
      std::make_unique<EventWatcher>([this, alive]() {
        if (!alive->load() || !task_runner_) {
          return;
        }
        task_runner_->PostTask([this, alive]() {
          if (!alive->load()) {
            return;
          }
          SendSettings();
          WatchPreferredBrightnessChanged();
        });
      });

  ::RegNotifyChangeKeyValue(
      preferred_brightness_reg_hkey_, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
      preferred_brightness_changed_watcher_->GetHandle(), TRUE);
}

void SettingsPlugin::WatchTextScaleFactorChanged() {
  auto alive = alive_;
  text_scale_factor_changed_watcher_ =
      std::make_unique<EventWatcher>([this, alive]() {
        if (!alive->load() || !task_runner_) {
          return;
        }
        task_runner_->PostTask([this, alive]() {
          if (!alive->load()) {
            return;
          }
          SendSettings();
          WatchTextScaleFactorChanged();
        });
      });

  ::RegNotifyChangeKeyValue(
      text_scale_factor_reg_hkey_, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
      text_scale_factor_changed_watcher_->GetHandle(), TRUE);
}

void SettingsPlugin::UpdateHighContrastMode(bool is_high_contrast) {
  is_high_contrast_ = is_high_contrast;
  SendSettings();
}

}  // namespace windows_embedder
}  // namespace flutter
