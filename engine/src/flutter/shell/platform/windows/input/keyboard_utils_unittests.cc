// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/keyboard_utils.h"

#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

TEST(KeyboardWin32CommonTest, EncodeUtf16) {
  std::u16string result;

  result = EncodeUtf16(0x24);
  EXPECT_EQ(result.size(), 1u);
  EXPECT_EQ(result[0], 0x24);

  result = EncodeUtf16(0x20AC);
  EXPECT_EQ(result.size(), 1u);
  EXPECT_EQ(result[0], 0x20AC);

  result = EncodeUtf16(0x10437);
  EXPECT_EQ(result.size(), 2u);
  EXPECT_EQ(result[0], 0xD801);
  EXPECT_EQ(result[1], 0xDC37);

  result = EncodeUtf16(0x24B62);
  EXPECT_EQ(result.size(), 2u);
  EXPECT_EQ(result[0], 0xD852);
  EXPECT_EQ(result[1], 0xDF62);
}

TEST(KeyboardWin32CommonTest, UndeadChar) {
  EXPECT_EQ(UndeadChar(0x8000005E), static_cast<uint32_t>('^'));
  EXPECT_EQ(UndeadChar(0x5E), static_cast<uint32_t>('^'));
  EXPECT_EQ(UndeadChar(0), 0u);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
