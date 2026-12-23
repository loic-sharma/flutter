// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/direct_manipulation_controller.h"

#include <objbase.h>

#include <memory>

#include "flutter/fml/logging.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/testing/mock_direct_manipulation.h"
#include "flutter/shell/platform/windows/testing/mock_window.h"
#include "flutter/shell/platform/windows/testing/mock_windows_proc_table.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"

namespace flutter {
namespace windows_embedder {
namespace testing {

namespace {

using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

class MockIDirectManipulationViewport : public IDirectManipulationViewport {
 public:
  MockIDirectManipulationViewport() = default;

  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, AddRef, ULONG());
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Release, ULONG());
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             QueryInterface,
                             HRESULT(REFIID, void**));
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Abandon, HRESULT());
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             ActivateConfiguration,
                             HRESULT(DIRECTMANIPULATION_CONFIGURATION));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             AddConfiguration,
                             HRESULT(DIRECTMANIPULATION_CONFIGURATION));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             AddContent,
                             HRESULT(IDirectManipulationContent*));
  MOCK_METHOD3_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             AddEventHandler,
                             HRESULT(HWND,
                                     IDirectManipulationViewportEventHandler*,
                                     DWORD*));
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Disable, HRESULT());
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Enable, HRESULT());
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetPrimaryContent,
                             HRESULT(REFIID, void**));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetStatus,
                             HRESULT(DIRECTMANIPULATION_STATUS*));
  MOCK_METHOD3_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetTag,
                             HRESULT(REFIID, void**, UINT32*));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetViewportRect,
                             HRESULT(RECT*));
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, ReleaseAllContacts, HRESULT());
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             ReleaseContact,
                             HRESULT(UINT32));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             RemoveConfiguration,
                             HRESULT(DIRECTMANIPULATION_CONFIGURATION));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             RemoveContent,
                             HRESULT(IDirectManipulationContent*));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             RemoveEventHandler,
                             HRESULT(DWORD));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetChaining,
                             HRESULT(DIRECTMANIPULATION_MOTION_TYPES));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE, SetContact, HRESULT(UINT32));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetInputMode,
                             HRESULT(DIRECTMANIPULATION_INPUT_MODE));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetManualGesture,
                             HRESULT(DIRECTMANIPULATION_GESTURE_CONFIGURATION));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetTag,
                             HRESULT(IUnknown*, UINT32));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetUpdateMode,
                             HRESULT(DIRECTMANIPULATION_INPUT_MODE));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetViewportOptions,
                             HRESULT(DIRECTMANIPULATION_VIEWPORT_OPTIONS));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetViewportRect,
                             HRESULT(const RECT*));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetViewportTransform,
                             HRESULT(const float*, DWORD));
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Stop, HRESULT());
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SyncDisplayTransform,
                             HRESULT(const float*, DWORD));
  MOCK_METHOD5_WITH_CALLTYPE(
      STDMETHODCALLTYPE,
      ZoomToRect,
      HRESULT(const float, const float, const float, const float, BOOL));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockIDirectManipulationViewport);
};

class MockIDirectManipulationContent : public IDirectManipulationContent {
 public:
  MockIDirectManipulationContent() = default;

  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, AddRef, ULONG());
  MOCK_METHOD0_WITH_CALLTYPE(STDMETHODCALLTYPE, Release, ULONG());
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             QueryInterface,
                             HRESULT(REFIID, void**));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE, GetContentRect, HRESULT(RECT*));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetContentTransform,
                             HRESULT(float*, DWORD));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetOutputTransform,
                             HRESULT(float*, DWORD));
  MOCK_METHOD3_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetTag,
                             HRESULT(REFIID, void**, UINT32*));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             GetViewport,
                             HRESULT(REFIID, void**));
  MOCK_METHOD1_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetContentRect,
                             HRESULT(const RECT*));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SetTag,
                             HRESULT(IUnknown*, UINT32));
  MOCK_METHOD2_WITH_CALLTYPE(STDMETHODCALLTYPE,
                             SyncContentTransform,
                             HRESULT(const float*, DWORD));

 private:
  FML_DISALLOW_COPY_AND_ASSIGN(MockIDirectManipulationContent);
};

int32_t HandlerDeviceId(const DirectManipulationEventHandler* handler) {
  return static_cast<int32_t>(reinterpret_cast<intptr_t>(handler));
}

}  // namespace

TEST(DirectManipulationV2Test, ComRefCountAndQueryInterface) {
  auto handler = DirectManipulationEventHandler::Create(nullptr);
  ASSERT_NE(handler, nullptr);

  EXPECT_EQ(handler->AddRef(), 2u);
  EXPECT_EQ(handler->Release(), 1u);

  Microsoft::WRL::ComPtr<IDirectManipulationInteractionEventHandler>
      interaction;
  EXPECT_EQ(handler->QueryInterface(IID_PPV_ARGS(&interaction)), S_OK);
  EXPECT_NE(interaction.Get(), nullptr);
}

TEST(DirectManipulationV2Test, HandlerWithoutControllerIgnoresCallbacks) {
  auto handler = DirectManipulationEventHandler::Create(nullptr);
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_EQ(handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_END),
            S_OK);
  EXPECT_EQ(handler->OnViewportStatusChanged(
                nullptr, DIRECTMANIPULATION_RUNNING, DIRECTMANIPULATION_READY),
            S_OK);
  EXPECT_EQ(handler->OnContentUpdated(nullptr, nullptr), S_OK);
}

TEST(DirectManipulationV2Test, TestGesture) {
  NiceMock<MockIDirectManipulationContent> content;
  MockDirectManipulationDelegate delegate;
  MockIDirectManipulationViewport viewport;
  const float scale = 1.5f;
  const float pan_x = 32.0f;
  const float pan_y = 16.0f;
  const int kDisplayWidth = 800;
  const int kDisplayHeight = 600;
  auto controller = std::make_unique<DirectManipulationController>(&delegate);
  auto handler = DirectManipulationEventHandler::Create(controller.get());
  int32_t device_id = HandlerDeviceId(handler.Get());

  EXPECT_CALL(viewport, GetPrimaryContent(_, _))
      .WillOnce([&content](REFIID in, void** out) {
        *out = &content;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 0.0f;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(delegate, OnPointerPanZoomStart(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_RUNNING,
                                   DIRECTMANIPULATION_READY);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([scale, pan_x, pan_y](float* transform, DWORD size) {
        transform[0] = scale;
        transform[4] = pan_x;
        transform[5] = pan_y;
        return S_OK;
      });
  EXPECT_CALL(delegate,
              OnPointerPanZoomUpdate(device_id, pan_x, pan_y, scale, 0));
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(delegate, OnPointerPanZoomEnd(device_id));
  EXPECT_CALL(viewport, GetViewportRect(_))
      .WillOnce([kDisplayWidth, kDisplayHeight](RECT* rect) {
        rect->left = 0;
        rect->top = 0;
        rect->right = kDisplayWidth;
        rect->bottom = kDisplayHeight;
        return S_OK;
      });
  EXPECT_CALL(viewport, ZoomToRect(0, 0, kDisplayWidth, kDisplayHeight, FALSE))
      .WillOnce(Return(S_OK));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_INERTIA,
                                   DIRECTMANIPULATION_RUNNING);
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_READY,
                                   DIRECTMANIPULATION_INERTIA);
}

TEST(DirectManipulationV2Test, TestRounding) {
  NiceMock<MockIDirectManipulationContent> content;
  MockDirectManipulationDelegate delegate;
  MockIDirectManipulationViewport viewport;
  const int kDisplayWidth = 800;
  const int kDisplayHeight = 600;
  auto controller = std::make_unique<DirectManipulationController>(&delegate);
  auto handler = DirectManipulationEventHandler::Create(controller.get());
  int32_t device_id = HandlerDeviceId(handler.Get());

  EXPECT_CALL(viewport, GetPrimaryContent(_, _))
      .WillOnce([&content](REFIID in, void** out) {
        *out = &content;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 0.0f;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(delegate, OnPointerPanZoomStart(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_RUNNING,
                                   DIRECTMANIPULATION_READY);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.5000001f;
        transform[4] = 4.0f;
        transform[5] = 0.0f;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(delegate,
              OnPointerPanZoomUpdate(device_id, 4.0, 0, 1.5000001f, 0))
      .Times(0);
  EXPECT_CALL(delegate, OnPointerPanZoomUpdate(device_id, 4.0, 0, 1.5f, 0))
      .Times(1)
      .RetiresOnSaturation();

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.50000065f;
        transform[4] = 2.0f;
        transform[5] = 0.0f;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(delegate,
              OnPointerPanZoomUpdate(device_id, 2.0, 0, 1.50000065f, 0))
      .Times(0);
  EXPECT_CALL(delegate,
              OnPointerPanZoomUpdate(device_id, 2.0, 0, 1.50000047f, 0))
      .Times(1)
      .RetiresOnSaturation();

  EXPECT_CALL(delegate, OnPointerPanZoomEnd(device_id));
  EXPECT_CALL(viewport, GetViewportRect(_))
      .WillOnce([kDisplayWidth, kDisplayHeight](RECT* rect) {
        rect->left = 0;
        rect->top = 0;
        rect->right = kDisplayWidth;
        rect->bottom = kDisplayHeight;
        return S_OK;
      });
  EXPECT_CALL(viewport, ZoomToRect(0, 0, kDisplayWidth, kDisplayHeight, FALSE))
      .WillOnce(Return(S_OK));
  handler->OnContentUpdated(&viewport, &content);
  handler->OnContentUpdated(&viewport, &content);
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_INERTIA,
                                   DIRECTMANIPULATION_RUNNING);
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_READY,
                                   DIRECTMANIPULATION_INERTIA);
}

TEST(DirectManipulationV2Test, TestInertiaCancelSentForUserCancel) {
  NiceMock<MockIDirectManipulationContent> content;
  MockDirectManipulationDelegate delegate;
  MockIDirectManipulationViewport viewport;
  const int kDisplayWidth = 800;
  const int kDisplayHeight = 600;
  auto controller = std::make_unique<DirectManipulationController>(&delegate);
  auto handler = DirectManipulationEventHandler::Create(controller.get());
  int32_t device_id = HandlerDeviceId(handler.Get());

  EXPECT_CALL(viewport, GetViewportRect(_))
      .WillOnce([kDisplayWidth, kDisplayHeight](RECT* rect) {
        rect->left = 0;
        rect->top = 0;
        rect->right = kDisplayWidth;
        rect->bottom = kDisplayHeight;
        return S_OK;
      });
  EXPECT_CALL(viewport, ZoomToRect(0, 0, kDisplayWidth, kDisplayHeight, FALSE))
      .WillOnce(Return(S_OK));
  EXPECT_CALL(delegate, OnPointerPanZoomEnd(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_INERTIA,
                                   DIRECTMANIPULATION_RUNNING);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 100.0f;
        return S_OK;
      });
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 110.0f;
        return S_OK;
      });
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(delegate, OnScrollInertiaCancel(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_READY,
                                   DIRECTMANIPULATION_INERTIA);
}

TEST(DirectManipulationV2Test, TestInertiaCancelNotSentAtInertiaEnd) {
  NiceMock<MockIDirectManipulationContent> content;
  MockDirectManipulationDelegate delegate;
  MockIDirectManipulationViewport viewport;
  const int kDisplayWidth = 800;
  const int kDisplayHeight = 600;
  auto controller = std::make_unique<DirectManipulationController>(&delegate);
  auto handler = DirectManipulationEventHandler::Create(controller.get());
  int32_t device_id = HandlerDeviceId(handler.Get());

  EXPECT_CALL(viewport, GetViewportRect(_))
      .WillOnce([kDisplayWidth, kDisplayHeight](RECT* rect) {
        rect->left = 0;
        rect->top = 0;
        rect->right = kDisplayWidth;
        rect->bottom = kDisplayHeight;
        return S_OK;
      });
  EXPECT_CALL(viewport, ZoomToRect(0, 0, kDisplayWidth, kDisplayHeight, FALSE))
      .WillOnce(Return(S_OK));
  EXPECT_CALL(delegate, OnPointerPanZoomEnd(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_INERTIA,
                                   DIRECTMANIPULATION_RUNNING);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 140.0f;
        return S_OK;
      });
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 1.0f;
        transform[4] = 0.0f;
        transform[5] = 140.0f;
        return S_OK;
      });
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(delegate, OnScrollInertiaCancel(device_id)).Times(0);
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_READY,
                                   DIRECTMANIPULATION_INERTIA);
}

TEST(DirectManipulationV2Test, TestGestureWithInitialData) {
  NiceMock<MockIDirectManipulationContent> content;
  MockDirectManipulationDelegate delegate;
  MockIDirectManipulationViewport viewport;
  const float scale = 1.5f;
  const float pan_x = 32.0f;
  const float pan_y = 16.0f;
  const int kDisplayWidth = 800;
  const int kDisplayHeight = 600;
  auto controller = std::make_unique<DirectManipulationController>(&delegate);
  auto handler = DirectManipulationEventHandler::Create(controller.get());
  int32_t device_id = HandlerDeviceId(handler.Get());

  EXPECT_CALL(viewport, GetPrimaryContent(_, _))
      .WillOnce([&content](REFIID in, void** out) {
        *out = &content;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([](float* transform, DWORD size) {
        transform[0] = 2.0f;
        transform[4] = 234.0f;
        transform[5] = 345.0f;
        return S_OK;
      })
      .RetiresOnSaturation();
  EXPECT_CALL(delegate, OnPointerPanZoomStart(device_id));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_RUNNING,
                                   DIRECTMANIPULATION_READY);

  EXPECT_CALL(content, GetContentTransform(_, 6))
      .WillOnce([scale, pan_x, pan_y](float* transform, DWORD size) {
        transform[0] = 2.0f * scale;
        transform[4] = 234.0f + pan_x;
        transform[5] = 345.0f + pan_y;
        return S_OK;
      });
  EXPECT_CALL(delegate,
              OnPointerPanZoomUpdate(device_id, pan_x, pan_y, scale, 0));
  handler->OnContentUpdated(&viewport, &content);

  EXPECT_CALL(delegate, OnPointerPanZoomEnd(device_id));
  EXPECT_CALL(viewport, GetViewportRect(_))
      .WillOnce([kDisplayWidth, kDisplayHeight](RECT* rect) {
        rect->left = 0;
        rect->top = 0;
        rect->right = kDisplayWidth;
        rect->bottom = kDisplayHeight;
        return S_OK;
      });
  EXPECT_CALL(viewport, ZoomToRect(0, 0, kDisplayWidth, kDisplayHeight, FALSE))
      .WillOnce(Return(S_OK));
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_INERTIA,
                                   DIRECTMANIPULATION_RUNNING);
  handler->OnViewportStatusChanged(&viewport, DIRECTMANIPULATION_READY,
                                   DIRECTMANIPULATION_INERTIA);
}

TEST(DirectManipulationV2Test, PointerHitTestOnlyTouchpadAndTimerLifecycle) {
  auto proc_table = std::make_shared<NiceMock<MockWindowsProcTable>>();
  MockDirectManipulationController controller(nullptr, proc_table);
  MockWindow window(proc_table);
  controller.RegisterMessageHandlers(window.message_router());

  EXPECT_CALL(*proc_table, GetPointerType(1, _))
      .WillOnce([](UINT32, POINTER_INPUT_TYPE* type) {
        *type = PT_TOUCHPAD;
        return TRUE;
      });
  EXPECT_CALL(*proc_table, GetPointerType(2, _))
      .WillOnce([](UINT32, POINTER_INPUT_TYPE* type) {
        *type = PT_TOUCH;
        return TRUE;
      });

  EXPECT_CALL(controller, SetContact(1)).Times(1);
  EXPECT_CALL(controller, SetContact(2)).Times(0);

  window.InjectWindowMessage(DM_POINTERHITTEST, 1, 0);
  window.InjectWindowMessage(DM_POINTERHITTEST, 2, 0);

  // Without an active interaction, WM_TIMER does not call Update.
  EXPECT_CALL(controller, Update()).Times(0);
  EXPECT_EQ(window.InjectWindowMessage(
                WM_TIMER,
                DirectManipulationController::kDirectManipulationTimerId, 0),
            0);

  controller.UnregisterMessageHandlers(window.message_router());
}

TEST(DirectManipulationV2Test, InteractionTimerLifecycleAndDestroySafety) {
  HRESULT com_hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  auto proc_table =
      std::make_shared<::testing::StrictMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, EnableNonClientDpiScaling(_))
      .Times(::testing::AnyNumber())
      .WillRepeatedly(Return(TRUE));
  MockWindow window(proc_table);
  ASSERT_TRUE(window.InitializeChild("DirectManipulationTimerTest", 200, 200));
  HWND hwnd = window.GetWindowHandle();
  ASSERT_NE(hwnd, nullptr);

  MockDirectManipulationDelegate delegate;
  MockDirectManipulationController controller(&delegate, proc_table);
  controller.RegisterMessageHandlers(window.message_router());
  // Even if COM DirectManipulation fails in headless CI, Destroy() cleans up
  // hwnd_; attach the HWND explicitly to exercise SetNeedsUpdate /
  // OnInteraction / WM_TIMER / Destroy independently of COM availability.
  controller.Init(hwnd, 200, 200);
  controller.set_window_handle(hwnd);

  auto handler = DirectManipulationEventHandler::Create(&controller);
  constexpr UINT_PTR kTimerId =
      DirectManipulationController::kDirectManipulationTimerId;

  // Duplicate BEGIN only starts timer once; END stops it; queued WM_TIMER
  // after END does not call Update.
  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_TRUE(controller.timer_running());

  EXPECT_CALL(controller, Update()).Times(1);
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);
  EXPECT_CALL(controller, Update()).Times(0);
  window.InjectWindowMessage(WM_TIMER, kTimerId + 1, 0);

  EXPECT_CALL(*proc_table, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  EXPECT_EQ(handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_END),
            S_OK);
  EXPECT_EQ(handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_END),
            S_OK);
  EXPECT_FALSE(controller.timer_running());

  EXPECT_CALL(controller, Update()).Times(0);
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);

  // Failed SetTimer does not poll and allows retry.
  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{0}));
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_FALSE(controller.timer_running());
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);

  // Successful restart, then failed KillTimer still clears timer_running_.
  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_TRUE(controller.timer_running());

  EXPECT_CALL(*proc_table, KillTimer(hwnd, kTimerId)).WillOnce([]() {
    ::SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return FALSE;
  });
  EXPECT_EQ(handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_END),
            S_OK);
  EXPECT_FALSE(controller.timer_running());
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);

  // WM_SHOWWINDOW(FALSE) stops running timer, and Destroy() stops timer and
  // prevents further polling.
  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_CALL(*proc_table, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  window.InjectWindowMessage(WM_SHOWWINDOW, FALSE, 0);
  EXPECT_FALSE(controller.timer_running());

  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  EXPECT_CALL(*proc_table, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  controller.Destroy();
  EXPECT_FALSE(controller.timer_running());

  // After Destroy(), stray handler calls and WM_TIMER must not start polling.
  EXPECT_EQ(
      handler->OnInteraction(nullptr, DIRECTMANIPULATION_INTERACTION_BEGIN),
      S_OK);
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);

  controller.UnregisterMessageHandlers(window.message_router());
  window.Destroy();
  if (SUCCEEDED(com_hr)) {
    ::CoUninitialize();
  }
}

TEST(DirectManipulationV2Test, InitFailureCleansUpState) {
  auto proc_table =
      std::make_shared<::testing::StrictMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, EnableNonClientDpiScaling(_))
      .Times(::testing::AnyNumber())
      .WillRepeatedly(Return(TRUE));
  MockWindow window(proc_table);
  ASSERT_TRUE(window.InitializeChild("DirectManipulationInitFail", 200, 200));
  HWND hwnd = window.GetWindowHandle();
  ASSERT_NE(hwnd, nullptr);

  MockDirectManipulationController controller(nullptr, proc_table);
  // CoInitializeEx has not been called on this thread (or CoCreateInstance may
  // fail if unsupported); if Init returns -1, hwnd_ must be cleared by
  // Destroy() so SetNeedsUpdate(true) does not start a timer.
  if (controller.Init(hwnd, 200, 200) != 0) {
    EXPECT_CALL(*proc_table, SetTimer(_, _, _, _)).Times(0);
    controller.SetNeedsUpdate(true);
    EXPECT_FALSE(controller.timer_running());
  } else {
    EXPECT_CALL(*proc_table, KillTimer(_, _)).Times(::testing::AnyNumber());
    controller.Destroy();
  }
  window.Destroy();
}

// Exercise interaction callbacks and timer message dispatch with mocked timer
// calls. The strict mock also rejects timer calls during window creation.
class DirectManipulationPollingTest : public ::testing::Test {
 protected:
  void SetUp() override {
    proc_table_ =
        std::make_shared<::testing::StrictMock<MockWindowsProcTable>>();
    EXPECT_CALL(*proc_table_, EnableNonClientDpiScaling(_))
        .Times(::testing::AnyNumber())
        .WillRepeatedly(Return(TRUE));
    window_ = std::make_unique<MockWindow>(proc_table_);
    ASSERT_TRUE(
        window_->InitializeChild("DirectManipulationPolling", 200, 200));
    ASSERT_NE(window_->GetWindowHandle(), nullptr);

    controller_ = std::make_unique<MockDirectManipulationController>(
        &delegate_, proc_table_);
    controller_->set_window_handle(window_->GetWindowHandle());
    controller_->RegisterMessageHandlers(window_->message_router());
    handler_ = DirectManipulationEventHandler::Create(controller_.get());
  }

  void TearDown() override {
    if (controller_ && window_) {
      if (controller_->timer_running()) {
        EXPECT_CALL(*proc_table_,
                    KillTimer(window_->GetWindowHandle(), kTimerId))
            .Times(::testing::AnyNumber())
            .WillRepeatedly(Return(TRUE));
      }
      controller_->Destroy();
      controller_->UnregisterMessageHandlers(window_->message_router());
    }
    handler_.Reset();
    controller_.reset();
    if (window_) {
      window_->Destroy();
    }
  }

  void Interact(DIRECTMANIPULATION_INTERACTION_TYPE interaction) {
    EXPECT_EQ(handler_->OnInteraction(nullptr, interaction), S_OK);
  }

  static constexpr UINT_PTR kTimerId =
      DirectManipulationController::kDirectManipulationTimerId;
  std::shared_ptr<::testing::StrictMock<MockWindowsProcTable>> proc_table_;
  std::unique_ptr<MockWindow> window_;
  NiceMock<MockDirectManipulationDelegate> delegate_;
  std::unique_ptr<MockDirectManipulationController> controller_;
  Microsoft::WRL::ComPtr<DirectManipulationEventHandler> handler_;
};

TEST_F(DirectManipulationPollingTest, InitiallyIdleHasNoTimer) {
  EXPECT_CALL(*proc_table_, SetTimer(_, _, _, _)).Times(0);
  EXPECT_CALL(*proc_table_, KillTimer(_, _)).Times(0);
  EXPECT_CALL(*controller_, Update()).Times(0);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
}

TEST_F(DirectManipulationPollingTest,
       DispatchesUpdatesOnlyDuringAnInteraction) {
  const HWND hwnd = window_->GetWindowHandle();
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*controller_, Update()).Times(1);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(controller_.get()));

  EXPECT_CALL(*controller_, Update()).Times(1);
  Interact(DIRECTMANIPULATION_INTERACTION_TYPE_MANIPULATION);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(controller_.get()));

  EXPECT_CALL(*controller_, Update()).Times(0);
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  Interact(DIRECTMANIPULATION_INTERACTION_END);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);

  Interact(DIRECTMANIPULATION_INTERACTION_END);
  // KillTimer does not remove WM_TIMER messages that were already queued.
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
}

TEST_F(DirectManipulationPollingTest, CanStartAnotherInteraction) {
  const HWND hwnd = window_->GetWindowHandle();
  ::testing::InSequence sequence;
  for (int i = 0; i < 2; ++i) {
    EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
        .WillOnce(Return(UINT_PTR{1}));
    EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
    Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
    Interact(DIRECTMANIPULATION_INTERACTION_END);
    ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
  }
}

TEST_F(DirectManipulationPollingTest,
       FailedTimerCreationDoesNotPollAndCanRetry) {
  const HWND hwnd = window_->GetWindowHandle();
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{0}));
  EXPECT_CALL(*controller_, Update()).Times(0);
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  Interact(DIRECTMANIPULATION_INTERACTION_END);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(controller_.get()));

  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_CALL(*controller_, Update()).Times(1);
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(controller_.get()));

  EXPECT_CALL(*controller_, Update()).Times(0);
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  Interact(DIRECTMANIPULATION_INTERACTION_END);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
}

TEST_F(DirectManipulationPollingTest,
       FailedTimerCancellationIgnoresTicksAndAllowsRestart) {
  const HWND hwnd = window_->GetWindowHandle();
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce([] {
    ::SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return FALSE;
  });
  fml::testing::LogCapture log;
  Interact(DIRECTMANIPULATION_INTERACTION_END);
  EXPECT_THAT(log.str(), ::testing::HasSubstr(
                             "Failed to stop DirectManipulation timer: " +
                             std::to_string(ERROR_INVALID_WINDOW_HANDLE)));
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));

  EXPECT_CALL(*controller_, Update()).Times(0);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  Interact(DIRECTMANIPULATION_INTERACTION_END);
}

TEST_F(DirectManipulationPollingTest,
       ManipulationAndUnmatchedEndDoNotStartPolling) {
  EXPECT_CALL(*proc_table_, SetTimer(_, _, _, _)).Times(0);
  EXPECT_CALL(*proc_table_, KillTimer(_, _)).Times(0);
  EXPECT_CALL(*controller_, Update()).Times(0);
  Interact(DIRECTMANIPULATION_INTERACTION_TYPE_MANIPULATION);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);

  Interact(DIRECTMANIPULATION_INTERACTION_END);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
}

TEST_F(DirectManipulationPollingTest, UnrelatedTimerDoesNotPoll) {
  const HWND hwnd = window_->GetWindowHandle();
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*controller_, Update()).Times(0);
  window_->InjectWindowMessage(WM_TIMER, kTimerId + 1, 0);
  Interact(DIRECTMANIPULATION_INTERACTION_END);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
}

TEST_F(DirectManipulationPollingTest,
       WmShowWindowFalseStopsPollingWhileVisibleParentChangesDoNot) {
  HWND parent =
      ::CreateWindowEx(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 100, 100,
                       nullptr, nullptr, ::GetModuleHandle(nullptr), nullptr);
  ASSERT_NE(parent, nullptr);
  HWND child = window_->GetWindowHandle();
  ::SetParent(child, parent);
  EXPECT_EQ(::GetParent(child), parent);
  EXPECT_FALSE(::IsWindowVisible(child));

  ::ShowWindow(parent, SW_SHOWNOACTIVATE);
  EXPECT_TRUE(::IsWindowVisible(child));
  ::ShowWindow(parent, SW_HIDE);
  EXPECT_FALSE(::IsWindowVisible(child));
  ::ShowWindow(parent, SW_SHOWNOACTIVATE);
  EXPECT_TRUE(::IsWindowVisible(child));

  EXPECT_CALL(*proc_table_, SetTimer(child, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*proc_table_, KillTimer(child, kTimerId)).WillOnce(Return(TRUE));
  window_->InjectWindowMessage(WM_SHOWWINDOW, FALSE, 0);
  EXPECT_FALSE(controller_->timer_running());
  EXPECT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));

  ::SetParent(child, HWND_MESSAGE);
  ::DestroyWindow(parent);
}

TEST_F(DirectManipulationPollingTest,
       ControllerShutdownStopsPollingAndPreventsRestart) {
  const HWND hwnd = window_->GetWindowHandle();
  EXPECT_CALL(*proc_table_, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
  EXPECT_CALL(*proc_table_, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  controller_->Destroy();
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table_.get()));
  EXPECT_CALL(*controller_, Update()).Times(0);
  window_->InjectWindowMessage(WM_TIMER, kTimerId, 0);
  Interact(DIRECTMANIPULATION_INTERACTION_BEGIN);
}

TEST(DirectManipulationV2Test,
     StopsPollingAndClearsWindowBeforeDestroyingController) {
  auto proc_table =
      std::make_shared<::testing::StrictMock<MockWindowsProcTable>>();
  EXPECT_CALL(*proc_table, EnableNonClientDpiScaling(_))
      .Times(::testing::AnyNumber())
      .WillRepeatedly(Return(TRUE));
  MockWindow window(proc_table);
  ASSERT_TRUE(window.InitializeChild("DirectManipulationShutdown", 200, 200));
  HWND hwnd = window.GetWindowHandle();
  ASSERT_NE(hwnd, nullptr);

  auto controller =
      std::make_unique<MockDirectManipulationController>(nullptr, proc_table);
  controller->set_window_handle(hwnd);
  controller->RegisterMessageHandlers(window.message_router());

  constexpr UINT_PTR kTimerId =
      DirectManipulationController::kDirectManipulationTimerId;
  EXPECT_CALL(*proc_table, SetTimer(hwnd, kTimerId, 14, nullptr))
      .WillOnce(Return(UINT_PTR{1}));
  EXPECT_CALL(*controller, Update()).Times(1);
  controller->SetNeedsUpdate(true);
  window.InjectWindowMessage(WM_TIMER, kTimerId, 0);
  ASSERT_TRUE(::testing::Mock::VerifyAndClearExpectations(controller.get()));

  EXPECT_CALL(*controller, Update()).Times(0);
  EXPECT_CALL(*proc_table, KillTimer(hwnd, kTimerId)).WillOnce(Return(TRUE));
  window.InjectWindowMessage(WM_DESTROY, 0, 0);
  EXPECT_TRUE(::testing::Mock::VerifyAndClearExpectations(proc_table.get()));
  // Subsequent SetNeedsUpdate(true) must be ignored by strict mock after
  // WM_DESTROY called Destroy().
  controller->SetNeedsUpdate(true);

  controller->UnregisterMessageHandlers(window.message_router());
  controller.reset();
  window.Destroy();
}

}  // namespace testing
}  // namespace windows_embedder
}  // namespace flutter
