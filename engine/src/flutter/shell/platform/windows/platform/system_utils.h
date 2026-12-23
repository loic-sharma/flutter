// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SYSTEM_UTILS_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SYSTEM_UTILS_H_

#include <string>
#include <vector>

#include "flutter/shell/platform/windows/platform/windows_proc_table.h"

namespace flutter {
namespace windows_embedder {

constexpr const wchar_t kGetPreferredLanguageRegKey[] =
    L"Control panel\\International\\User Profile";
constexpr const wchar_t kGetPreferredLanguageRegValue[] = L"Languages";

struct LanguageInfo {
  std::string language;
  std::string region;
  std::string script;
};

std::vector<LanguageInfo> GetPreferredLanguageInfo(
    const WindowsProcTable& windows_proc_table);

std::wstring GetPreferredLanguagesFromMUI(
    const WindowsProcTable& windows_proc_table);

std::vector<std::wstring> GetPreferredLanguages(
    const WindowsProcTable& windows_proc_table);

LanguageInfo ParseLanguageName(std::wstring language_name);

std::wstring GetUserTimeFormat();

bool Prefer24HourTime(std::wstring time_format);

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_PLATFORM_SYSTEM_UTILS_H_
