// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/system_utils.h"

#include <cstring>
#include <cwchar>

#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

TEST(SystemUtilsTest, GetPreferredLanguageInfo) {
  WindowsProcTable proc_table;
  std::vector<LanguageInfo> languages = GetPreferredLanguageInfo(proc_table);
  ASSERT_GE(languages.size(), 1u);
  EXPECT_GE(languages[0].language.size(), 2u);
}

TEST(SystemUtilsTest, GetPreferredLanguages) {
  MockWindowsProcTable proc_table;
  EXPECT_CALL(proc_table, GetThreadPreferredUILanguages)
      .WillRepeatedly(
          [](DWORD flags, PULONG count, PZZWSTR languages, PULONG size) {
            static const wchar_t lang[] = L"en-US\0";
            static const size_t lang_len = sizeof(lang) / sizeof(wchar_t);
            static const int cnt = 1;
            if (languages == nullptr) {
              *size = lang_len;
              *count = cnt;
            } else if (*size >= lang_len) {
              memcpy(languages, lang, lang_len * sizeof(wchar_t));
            }
            return TRUE;
          });
  std::vector<std::wstring> languages = GetPreferredLanguages(proc_table);
  ASSERT_GE(languages.size(), 1u);
  EXPECT_FALSE(languages[0].empty());
  EXPECT_EQ(languages[0].size(), wcslen(languages[0].c_str()));
  EXPECT_EQ(languages[0], L"en-US");
}

TEST(SystemUtilsTest, ParseLanguageNameGeneric) {
  LanguageInfo info = ParseLanguageName(L"en");
  EXPECT_EQ(info.language, "en");
  EXPECT_TRUE(info.region.empty());
  EXPECT_TRUE(info.script.empty());
}

TEST(SystemUtilsTest, ParseLanguageNameWithRegion) {
  LanguageInfo info = ParseLanguageName(L"hu-HU");
  EXPECT_EQ(info.language, "hu");
  EXPECT_EQ(info.region, "HU");
  EXPECT_TRUE(info.script.empty());
}

TEST(SystemUtilsTest, ParseLanguageNameWithScript) {
  LanguageInfo info = ParseLanguageName(L"us-Latn");
  EXPECT_EQ(info.language, "us");
  EXPECT_TRUE(info.region.empty());
  EXPECT_EQ(info.script, "Latn");
}

TEST(SystemUtilsTest, ParseLanguageNameWithRegionAndScript) {
  LanguageInfo info = ParseLanguageName(L"uz-Latn-UZ");
  EXPECT_EQ(info.language, "uz");
  EXPECT_EQ(info.region, "UZ");
  EXPECT_EQ(info.script, "Latn");
}

TEST(SystemUtilsTest, ParseLanguageNameWithSupplementalLanguage) {
  LanguageInfo info = ParseLanguageName(L"en-US-x-fabricam");
  EXPECT_EQ(info.language, "en");
  EXPECT_EQ(info.region, "US");
  EXPECT_TRUE(info.script.empty());
}

TEST(SystemUtilsTest, ParseLanguageNameEmptyIsSafe) {
  LanguageInfo info = ParseLanguageName(L"");
  EXPECT_TRUE(info.language.empty());
  EXPECT_TRUE(info.region.empty());
  EXPECT_TRUE(info.script.empty());
}

TEST(SystemUtilsTest, GetUserTimeFormat) {
  EXPECT_FALSE(GetUserTimeFormat().empty());
}

TEST(SystemUtilsTest, Prefer24HourTime) {
  EXPECT_FALSE(Prefer24HourTime(L""));
  EXPECT_FALSE(Prefer24HourTime(L"h:mm:ss tt"));
  EXPECT_TRUE(Prefer24HourTime(L"HH:mm:ss"));
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
