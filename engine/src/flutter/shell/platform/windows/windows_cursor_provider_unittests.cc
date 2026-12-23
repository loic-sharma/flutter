// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/windows_cursor_provider.h"

#include <memory>

#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

using ::testing::IsNull;
using ::testing::Return;

TEST(WindowsCursorProviderTest, GetCursorByNameMapsKnownCursors) {
  auto proc_table = std::make_shared<MockWindowsProcTable>();
  WindowsCursorProvider provider(proc_table);

  HCURSOR arrow = reinterpret_cast<HCURSOR>(1);
  HCURSOR hand = reinterpret_cast<HCURSOR>(2);
  HCURSOR ibeam = reinterpret_cast<HCURSOR>(3);
  HCURSOR wait = reinterpret_cast<HCURSOR>(4);
  HCURSOR no_cursor = reinterpret_cast<HCURSOR>(5);

  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_ARROW))
      .WillOnce(Return(arrow));
  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_HAND))
      .WillOnce(Return(hand));
  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_IBEAM))
      .WillOnce(Return(ibeam));
  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_WAIT))
      .WillOnce(Return(wait));
  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_NO))
      .WillOnce(Return(no_cursor));

  EXPECT_EQ(provider.GetCursorByName("basic"), arrow);
  EXPECT_EQ(provider.GetCursorByName("click"), hand);
  EXPECT_EQ(provider.GetCursorByName("text"), ibeam);
  EXPECT_EQ(provider.GetCursorByName("wait"), wait);
  EXPECT_EQ(provider.GetCursorByName("forbidden"), no_cursor);
}

TEST(WindowsCursorProviderTest, UnknownCursorFallsBackToArrow) {
  auto proc_table = std::make_shared<MockWindowsProcTable>();
  WindowsCursorProvider provider(proc_table);

  HCURSOR arrow = reinterpret_cast<HCURSOR>(1);
  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_ARROW))
      .WillOnce(Return(arrow));

  EXPECT_EQ(provider.GetCursorByName("nonexistentCursor"), arrow);
}

TEST(WindowsCursorProviderTest, NoneCursorLoadsNull) {
  auto proc_table = std::make_shared<MockWindowsProcTable>();
  WindowsCursorProvider provider(proc_table);

  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IsNull()))
      .WillOnce(Return(nullptr));

  EXPECT_EQ(provider.GetCursorByName("none"), nullptr);
}

TEST(WindowsCursorProviderTest, UpdateAndSetCursorForwardToProcTable) {
  auto proc_table = std::make_shared<MockWindowsProcTable>();
  WindowsCursorProvider provider(proc_table);

  HCURSOR hand = reinterpret_cast<HCURSOR>(2);
  HCURSOR custom = reinterpret_cast<HCURSOR>(99);

  EXPECT_CALL(*proc_table, LoadCursor(IsNull(), IDC_HAND))
      .WillOnce(Return(hand));
  EXPECT_CALL(*proc_table, SetCursor(hand)).Times(1);
  provider.UpdateCursor("click");

  EXPECT_CALL(*proc_table, SetCursor(custom)).Times(1);
  provider.SetCursor(custom);
}

}  // namespace testing
}  // namespace flutter
