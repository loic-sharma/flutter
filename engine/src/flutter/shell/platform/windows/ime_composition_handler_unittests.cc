// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/ime_composition_handler.h"

#include <memory>
#include <optional>
#include <string>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/testing/mock_text_input_manager.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {

using ::testing::_;
using ::testing::InSequence;
using ::testing::Return;

namespace {

class MockImeCompositionDelegate : public ImeCompositionHandler::Delegate {
 public:
  MockImeCompositionDelegate() = default;
  ~MockImeCompositionDelegate() override = default;

  MOCK_METHOD(void, OnComposeBegin, (), (override));
  MOCK_METHOD(void, OnComposeCommit, (), (override));
  MOCK_METHOD(void, OnComposeEnd, (), (override));
  MOCK_METHOD(void, OnComposeChange, (const std::u16string&, int), (override));
  MOCK_METHOD(BOOL, Win32PeekMessage, (LPMSG, UINT, UINT, UINT), (override));
  MOCK_METHOD(TextInputManager*, GetTextInputManager, (), (override));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockImeCompositionDelegate);
};

}  // namespace

TEST(ImeCompositionHandlerTest, StartComposeCommitEndLifecycle) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));
  ON_CALL(delegate, Win32PeekMessage(_, _, _, _)).WillByDefault(Return(FALSE));

  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillRepeatedly(Return(std::make_optional(std::u16string(u"nihao"))));
  EXPECT_CALL(text_input_manager, GetResultString())
      .WillRepeatedly(Return(std::make_optional(std::u16string(u"你好"))));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"nihao"), 5))
        .Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"你好"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
}

TEST(ImeCompositionHandlerTest, ResultAndCompStrInSameMessage) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));
  ON_CALL(delegate, Win32PeekMessage(_, _, _, _)).WillByDefault(Return(FALSE));

  EXPECT_CALL(text_input_manager, GetResultString())
      .WillOnce(Return(std::make_optional(std::u16string(u"今日"))));
  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillOnce(Return(std::make_optional(std::u16string(u"は"))));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"今日"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"は"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_RESULTSTR | GCS_COMPSTR);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
}

TEST(ImeCompositionHandlerTest, ImplicitCompositionEndsWhenEmpty) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));

  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillOnce(Return(std::make_optional(std::u16string(u"ni"))))
      .WillOnce(Return(std::make_optional(std::u16string(u"ni"))))
      .WillOnce(Return(std::make_optional(std::u16string(u""))));
  EXPECT_CALL(text_input_manager, GetResultString())
      .WillOnce(Return(std::make_optional(std::u16string(u"你"))));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
    // GCS_CURSORPOS-only message keeps implicit composition alive.
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"你"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_CURSORPOS);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
}

TEST(ImeCompositionHandlerTest, StartAfterImplicitBeginDoesNotBeginAgain) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));

  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillOnce(Return(std::make_optional(std::u16string(u"n"))))
      .WillOnce(Return(std::make_optional(std::u16string(u"ni"))));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"n"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
}

TEST(ImeCompositionHandlerTest, DeferredEndCompositionWaitsForQueuedResult) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));

  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillOnce(Return(std::make_optional(std::u16string(u"겨"))));
  EXPECT_CALL(text_input_manager, GetResultString())
      .WillOnce(Return(std::make_optional(std::u16string(u"겨 "))));
  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG msg, UINT, UINT, UINT) {
        msg->message = WM_IME_COMPOSITION;
        msg->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨 "), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
}

TEST(ImeCompositionHandlerTest,
     DeferredEndCompositionWithoutPriorComposeStartsAndEnds) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));

  EXPECT_CALL(text_input_manager, GetResultString())
      .WillOnce(Return(std::make_optional(std::u16string(u" "))));
  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG msg, UINT, UINT, UINT) {
        msg->message = WM_IME_COMPOSITION;
        msg->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u" "), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_RESULTSTR);
}

TEST(ImeCompositionHandlerTest, CursorPositionHandling) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));
  EXPECT_CALL(text_input_manager, GetComposingString())
      .WillRepeatedly(Return(std::make_optional(std::u16string(u"abcd"))));

  // Valid cursor position (2), negative (-1 -> 4), out-of-range (99 -> 4),
  // missing GCS_CURSORPOS (-> 4).
  EXPECT_CALL(text_input_manager, GetComposingCursorPosition())
      .WillOnce(Return(2))
      .WillOnce(Return(-1))
      .WillOnce(Return(99));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"abcd"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"abcd"), 4)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"abcd"), 4)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"abcd"), 4)).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_CURSORPOS);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_CURSORPOS);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_CURSORPOS);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR);
}

TEST(ImeCompositionHandlerTest, ClearMessageCancelsActiveCompositionOnly) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));
  ON_CALL(delegate, Win32PeekMessage(_, _, _, _)).WillByDefault(Return(FALSE));

  ImeCompositionHandler handler(&delegate);

  // Outside composition: lparam == 0 is ignored.
  EXPECT_CALL(delegate, OnComposeChange(_, _)).Times(0);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, 0);

  // Inside composition: lparam == 0 clears and commits.
  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u""), 0)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, 0);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
}

TEST(ImeCompositionHandlerTest, ResetComposingEndsDeferredAndActiveState) {
  MockImeCompositionDelegate delegate;
  MockTextInputManager text_input_manager;
  ON_CALL(delegate, GetTextInputManager())
      .WillByDefault(Return(&text_input_manager));

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG msg, UINT, UINT, UINT) {
        msg->message = WM_IME_COMPOSITION;
        msg->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
  handler.ResetComposing();
  // Next start must begin a new composition cleanly.
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
}

TEST(ImeCompositionHandlerTest, NullTextInputManagerToleratedSafely) {
  MockImeCompositionDelegate delegate;
  ON_CALL(delegate, GetTextInputManager()).WillByDefault(Return(nullptr));
  ON_CALL(delegate, Win32PeekMessage(_, _, _, _)).WillByDefault(Return(FALSE));

  {
    InSequence seq;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u""), 0)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  ImeCompositionHandler handler(&delegate);
  handler.OnImeSetContext(WM_IME_SETCONTEXT, TRUE, 0);
  handler.UpdateCursorRect(Rect(Point(10, 20), Size(5, 10)));
  handler.OnImeStartComposition(WM_IME_STARTCOMPOSITION, 0, 0);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, GCS_COMPSTR | GCS_RESULTSTR);
  handler.OnImeComposition(WM_IME_COMPOSITION, 0, 0);
  handler.AbortImeComposing();
  handler.OnImeEndComposition(WM_IME_ENDCOMPOSITION, 0, 0);
  handler.ResetComposing();
}

}  // namespace testing
}  // namespace flutter
