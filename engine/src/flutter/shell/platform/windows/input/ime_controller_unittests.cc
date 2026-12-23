// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/ime_controller.h"

#include <imm.h>

#include <optional>
#include <string>

#include "flutter/shell/platform/windows/testing/mock_text_input_manager.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::InSequence;
using ::testing::NiceMock;
using ::testing::Return;

const HWND kFakeHwnd = reinterpret_cast<HWND>(1);

}  // namespace

TEST(ImeControllerTest, WmImeSetContextStripsShowUiCompositionWindow) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(delegate,
              Win32DefWindowProc(kFakeHwnd, WM_IME_SETCONTEXT, TRUE,
                                 ISC_SHOWUIALL & ~ISC_SHOWUICOMPOSITIONWINDOW))
      .WillOnce(Return(0));
  EXPECT_CALL(controller, CreateSystemCaret(kFakeHwnd)).Times(1);

  auto result = controller.HandleWindowMessage(kFakeHwnd, WM_IME_SETCONTEXT,
                                               TRUE, ISC_SHOWUIALL);
  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, 0);
}

TEST(ImeControllerTest, OnImeCompositionDefaultsKoreanCursorToCompositionEnd) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetComposingString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"다")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).Times(0);

  EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"다"), 1)).Times(1);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  EXPECT_EQ(
      controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0),
      TRUE);
  EXPECT_EQ(controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                           GCS_COMPSTR),
            TRUE);
}

TEST(ImeControllerTest, OnImeCompositionResult) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetComposingString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"nihao")));
  EXPECT_CALL(controller, GetResultString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"你好")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).Times(0);

  EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"nihao"), 0)).Times(0);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"你好"), 2)).Times(1);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(1);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  EXPECT_EQ(controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                           GCS_RESULTSTR),
            TRUE);
}

TEST(ImeControllerTest, OnImeCompositionResultAndCompose) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  {
    InSequence dummy;
    EXPECT_CALL(controller, GetResultString())
        .WillRepeatedly(Return(std::optional<std::u16string>(u"今日")));
    EXPECT_CALL(controller, GetComposingString())
        .WillRepeatedly(Return(std::optional<std::u16string>(u"は")));
  }
  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"今日"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"は"), 1)).Times(1);
  }

  EXPECT_CALL(controller, GetComposingCursorPosition()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  EXPECT_EQ(controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                           GCS_COMPSTR | GCS_RESULTSTR),
            TRUE);
}

TEST(ImeControllerTest, OnImeEndCompositionWaitsForQueuedResult) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetComposingString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"겨")));
  EXPECT_CALL(controller, GetResultString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"겨 ")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).Times(0);

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG message, UINT, UINT, UINT) {
        message->message = WM_IME_COMPOSITION;
        message->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨 "), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  EXPECT_EQ(
      controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0),
      TRUE);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

TEST(ImeControllerTest, OnImeEndCompositionWithoutStartBeginsComposition) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetResultString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u" ")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).Times(0);

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG message, UINT, UINT, UINT) {
        message->message = WM_IME_COMPOSITION;
        message->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u" "), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

TEST(ImeControllerTest,
     OnImeCompositionResultAfterPreviousCompositionIsCommitted) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillRepeatedly(Return(std::optional<std::u16string>(u"가")));
  EXPECT_CALL(controller, ReadImmString(GCS_RESULTSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"가 ")))
      .WillOnce(Return(std::optional<std::u16string>(u" ")));

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .Times(2)
      .WillRepeatedly([](LPMSG message, UINT, UINT, UINT) {
        message->message = WM_IME_COMPOSITION;
        message->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"가"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"가 "), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u" "), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

TEST(ImeControllerTest, OnImeCompositionResultAfterEndCompositionIsIgnored) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillRepeatedly(Return(std::optional<std::u16string>(u"ㅂ")));
  EXPECT_CALL(controller, ReadImmString(GCS_RESULTSTR)).Times(0);

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce(Return(FALSE));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ㅂ"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

TEST(ImeControllerTest, OnResetImeComposingEndsDeferredComposition) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillRepeatedly(Return(std::optional<std::u16string>(u"겨")));
  EXPECT_CALL(controller, ReadImmString(GCS_RESULTSTR)).Times(0);

  EXPECT_CALL(delegate, Win32PeekMessage(_, WM_IME_COMPOSITION,
                                         WM_IME_COMPOSITION, PM_NOREMOVE))
      .WillOnce([](LPMSG message, UINT, UINT, UINT) {
        message->message = WM_IME_COMPOSITION;
        message->lParam = GCS_RESULTSTR;
        return TRUE;
      });

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"겨 "), _)).Times(0);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_ENDCOMPOSITION, 0, 0);
  controller.ResetComposing();
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

TEST(ImeControllerTest, OnResetImeComposingEndsComposition) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"ni")));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  }
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u""), _)).Times(0);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);
  EXPECT_CALL(delegate, OnComposeEnd()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.ResetComposing();
  // Cancellation without active composition falls through to DefWindowProc.
  EXPECT_FALSE(
      controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, 0)
          .has_value());
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
}

TEST(ImeControllerTest, OnResetImeComposingEndsImplicitComposition) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"ni")))
      .WillOnce(Return(std::optional<std::u16string>(u"a")));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"a"), 1)).Times(1);
  }
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);
  EXPECT_CALL(delegate, OnComposeEnd()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_SETCONTEXT, TRUE, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.ResetComposing();
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
}

TEST(ImeControllerTest, OnImeCompositionUsesCursorPositionWhenProvided) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetComposingString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"nihao")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).WillOnce(Return(2));

  EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"nihao"), 2)).Times(1);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_COMPSTR | GCS_CURSORPOS);
}

TEST(ImeControllerTest,
     OnImeCompositionFallsBackToTextEndForInvalidCursorPosition) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, GetComposingString())
      .WillRepeatedly(Return(std::optional<std::u16string>(u"nihao")));
  EXPECT_CALL(controller, GetComposingCursorPosition()).WillOnce(Return(-1));

  EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"nihao"), 5)).Times(1);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_COMPSTR | GCS_CURSORPOS);
}

TEST(ImeControllerTest, OnImeCompositionClearChange) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
  EXPECT_CALL(delegate, OnComposeChange(std::u16string(u""), 0)).Times(1);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(1);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  EXPECT_FALSE(
      controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, 0)
          .has_value());
}

TEST(ImeControllerTest, OnImeCompositionClearWithoutCompositionIsIgnored) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(delegate, OnComposeBegin()).Times(0);
  EXPECT_CALL(delegate, OnComposeChange(_, _)).Times(0);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);

  EXPECT_FALSE(
      controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, 0)
          .has_value());
}

TEST(ImeControllerTest, OnImeCompositionWhileImeInactiveIsIgnored) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(_)).Times(0);
  EXPECT_CALL(delegate, OnComposeBegin()).Times(0);
  EXPECT_CALL(delegate, OnComposeChange(_, _)).Times(0);
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);
  EXPECT_CALL(delegate, OnComposeEnd()).Times(0);

  EXPECT_EQ(controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                           GCS_COMPSTR),
            TRUE);
}

TEST(ImeControllerTest,
     OnImeCompositionImplicitBeginContinuesWithoutCompStrAndEndsOnResult) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"ni")))
      .WillOnce(Return(std::optional<std::u16string>(u"ni")))
      .WillOnce(Return(std::optional<std::u16string>(u"")));
  EXPECT_CALL(controller, ReadImmString(GCS_RESULTSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"你")));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"你"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_SETCONTEXT, TRUE, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  // Cursor-only update must not prematurely end the implicit composition.
  EXPECT_FALSE(
      controller
          .HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_CURSORPOS)
          .has_value());
  // Result leaving empty composing string ends the implicit composition.
  EXPECT_EQ(controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                           GCS_RESULTSTR),
            TRUE);
}

TEST(ImeControllerTest, OnImeStartCompositionAfterImplicitDoesNotBeginAgain) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"n")))
      .WillOnce(Return(std::optional<std::u16string>(u"ni")));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"n"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"ni"), 2)).Times(1);
  }
  EXPECT_CALL(delegate, OnComposeCommit()).Times(0);
  EXPECT_CALL(delegate, OnComposeEnd()).Times(0);

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_SETCONTEXT, TRUE, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_STARTCOMPOSITION, 0, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0, GCS_COMPSTR);
}

TEST(ImeControllerTest,
     OnImeCompositionResultAfterImplicitCompositionIsCommitted) {
  NiceMock<MockImeDelegate> delegate;
  NiceMock<MockImmImeController> controller(&delegate, kFakeHwnd);

  EXPECT_CALL(controller, ReadImmString(GCS_COMPSTR))
      .WillRepeatedly(Return(std::optional<std::u16string>(u"")));
  EXPECT_CALL(controller, ReadImmString(GCS_RESULTSTR))
      .WillOnce(Return(std::optional<std::u16string>(u"x")))
      .WillOnce(Return(std::optional<std::u16string>(u"y")));

  {
    InSequence dummy;
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"x"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
    EXPECT_CALL(delegate, OnComposeBegin()).Times(1);
    EXPECT_CALL(delegate, OnComposeChange(std::u16string(u"y"), 1)).Times(1);
    EXPECT_CALL(delegate, OnComposeCommit()).Times(1);
    EXPECT_CALL(delegate, OnComposeEnd()).Times(1);
  }

  controller.HandleWindowMessage(kFakeHwnd, WM_IME_SETCONTEXT, TRUE, 0);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
  controller.HandleWindowMessage(kFakeHwnd, WM_IME_COMPOSITION, 0,
                                 GCS_RESULTSTR);
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
