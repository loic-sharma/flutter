// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/input/direct_manipulation_controller.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/platform/wchar_util.h"

#define RETURN_IF_FAILED(operation)            \
  if (FAILED(operation)) {                     \
    FML_LOG(ERROR) << #operation << " failed"; \
    Destroy();                                 \
    return -1;                                 \
  }

#define WARN_IF_FAILED(operation)              \
  if (FAILED(operation)) {                     \
    FML_LOG(ERROR) << #operation << " failed"; \
  }

namespace flutter {
namespace windows_embedder {

// static
Microsoft::WRL::ComPtr<DirectManipulationEventHandler>
DirectManipulationEventHandler::Create(
    DirectManipulationController* controller) {
  Microsoft::WRL::ComPtr<DirectManipulationEventHandler> handler;
  handler.Attach(new DirectManipulationEventHandler(controller));
  handler->AddRef();
  return handler;
}

DirectManipulationEventHandler::DirectManipulationEventHandler(
    DirectManipulationController* controller)
    : controller_(controller) {}

int32_t DirectManipulationEventHandler::GetDeviceId() const {
  return static_cast<int32_t>(reinterpret_cast<intptr_t>(this));
}

STDMETHODIMP DirectManipulationEventHandler::QueryInterface(REFIID iid,
                                                            void** ppv) {
  if (!ppv) {
    return E_POINTER;
  }
  if (iid == IID_IUnknown ||
      iid == IID_IDirectManipulationViewportEventHandler) {
    *ppv = static_cast<IDirectManipulationViewportEventHandler*>(this);
    AddRef();
    return S_OK;
  }
  if (iid == IID_IDirectManipulationInteractionEventHandler) {
    *ppv = static_cast<IDirectManipulationInteractionEventHandler*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE DirectManipulationEventHandler::AddRef() {
  return ref_count_.fetch_add(1, std::memory_order_relaxed) + 1;
}

ULONG STDMETHODCALLTYPE DirectManipulationEventHandler::Release() {
  const ULONG new_count =
      ref_count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
  if (new_count == 0) {
    delete this;
  }
  return new_count;
}

DirectManipulationEventHandler::GestureData
DirectManipulationEventHandler::ConvertToGestureData(float transform[6]) {
  // DirectManipulation provides updates with very high precision. If the user
  // holds their fingers steady on a trackpad, DirectManipulation sends
  // jittery updates. This calculation reduces the precision of the scale
  // value of the event to avoid jitter.
  constexpr int kMantissaBitsChop = 2;
  constexpr float kFactor = (1 << kMantissaBitsChop) + 1;
  float c = kFactor * transform[0];
  return GestureData{
      c - (c - transform[0]),  // scale
      transform[4],            // pan_x
      transform[5],            // pan_y
  };
}

HRESULT DirectManipulationEventHandler::OnViewportStatusChanged(
    IDirectManipulationViewport* viewport,
    DIRECTMANIPULATION_STATUS current,
    DIRECTMANIPULATION_STATUS previous) {
  if (!controller_) {
    return S_OK;
  }
  if (during_synthesized_reset_) {
    during_synthesized_reset_ = current != DIRECTMANIPULATION_READY;
    return S_OK;
  }
  during_inertia_ = current == DIRECTMANIPULATION_INERTIA;
  if (current == DIRECTMANIPULATION_RUNNING) {
    Microsoft::WRL::ComPtr<IDirectManipulationContent> content;
    HRESULT hr = viewport->GetPrimaryContent(IID_PPV_ARGS(&content));
    if (SUCCEEDED(hr) && content) {
      float transform[6];
      hr = content->GetContentTransform(transform, ARRAYSIZE(transform));
      if (SUCCEEDED(hr)) {
        initial_gesture_data_ = ConvertToGestureData(transform);
      } else {
        FML_LOG(ERROR) << "GetContentTransform failed";
      }
    } else {
      FML_LOG(ERROR) << "GetPrimaryContent failed";
    }
    if (controller_->delegate()) {
      controller_->delegate()->OnPointerPanZoomStart(GetDeviceId());
    }
  } else if (previous == DIRECTMANIPULATION_RUNNING) {
    // Reset deltas to ensure only inertia values will be compared later.
    last_pan_delta_x_ = 0.0f;
    last_pan_delta_y_ = 0.0f;
    if (controller_->delegate()) {
      controller_->delegate()->OnPointerPanZoomEnd(GetDeviceId());
    }
  } else if (previous == DIRECTMANIPULATION_INERTIA) {
    if (controller_->delegate() &&
        (std::max)(std::abs(last_pan_delta_x_), std::abs(last_pan_delta_y_)) >
            0.01f) {
      controller_->delegate()->OnScrollInertiaCancel(GetDeviceId());
    }
    // Need to reset the content transform to its original position
    // so that we are ready for the next gesture.
    // Use during_synthesized_reset_ flag to prevent sending reset also to the
    // framework.
    during_synthesized_reset_ = true;
    last_pan_x_ = 0.0f;
    last_pan_y_ = 0.0f;
    last_pan_delta_x_ = 0.0f;
    last_pan_delta_y_ = 0.0f;
    RECT rect = {};
    HRESULT hr = viewport->GetViewportRect(&rect);
    if (FAILED(hr)) {
      FML_LOG(ERROR) << "Failed to get the current viewport rect";
      return E_FAIL;
    }
    hr = viewport->ZoomToRect(
        static_cast<float>(rect.left), static_cast<float>(rect.top),
        static_cast<float>(rect.right), static_cast<float>(rect.bottom), FALSE);
    if (FAILED(hr)) {
      FML_LOG(ERROR) << "Failed to reset the gesture using ZoomToRect";
      return E_FAIL;
    }
  }
  return S_OK;
}

HRESULT DirectManipulationEventHandler::OnViewportUpdated(
    IDirectManipulationViewport* viewport) {
  return S_OK;
}

HRESULT DirectManipulationEventHandler::OnContentUpdated(
    IDirectManipulationViewport* viewport,
    IDirectManipulationContent* content) {
  if (!controller_) {
    return S_OK;
  }
  float transform[6];
  HRESULT hr = content->GetContentTransform(transform, ARRAYSIZE(transform));
  if (FAILED(hr)) {
    FML_LOG(ERROR) << "GetContentTransform failed";
    return S_OK;
  }
  if (!during_synthesized_reset_) {
    GestureData data = ConvertToGestureData(transform);
    float scale = data.scale / initial_gesture_data_.scale;
    float pan_x = data.pan_x - initial_gesture_data_.pan_x;
    float pan_y = data.pan_y - initial_gesture_data_.pan_y;
    last_pan_delta_x_ = pan_x - last_pan_x_;
    last_pan_delta_y_ = pan_y - last_pan_y_;
    last_pan_x_ = pan_x;
    last_pan_y_ = pan_y;
    if (controller_->delegate() && !during_inertia_) {
      controller_->delegate()->OnPointerPanZoomUpdate(GetDeviceId(), pan_x,
                                                      pan_y, scale, 0);
    }
  }
  return S_OK;
}

HRESULT DirectManipulationEventHandler::OnInteraction(
    IDirectManipulationViewport2* viewport,
    DIRECTMANIPULATION_INTERACTION_TYPE interaction) {
  if (!controller_) {
    return S_OK;
  }
  // Unlike viewport updates, interaction notifications are delivered without
  // polling the update manager. Keep polling throughout the interaction,
  // including inertia, but allow the platform thread to sleep when idle.
  switch (interaction) {
    case DIRECTMANIPULATION_INTERACTION_BEGIN:
      controller_->SetNeedsUpdate(true);
      break;
    case DIRECTMANIPULATION_INTERACTION_END:
      controller_->SetNeedsUpdate(false);
      break;
    default:
      break;
  }
  return S_OK;
}

DirectManipulationController::DirectManipulationController(
    DirectManipulationDelegate* delegate,
    std::shared_ptr<WindowsProcTable> windows_proc_table)
    : delegate_(delegate), windows_proc_table_(std::move(windows_proc_table)) {
  if (!windows_proc_table_) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }
}

DirectManipulationController::~DirectManipulationController() {
  Destroy();
}

int DirectManipulationController::Init(HWND hwnd,
                                       unsigned int width,
                                       unsigned int height) {
  Destroy();
  hwnd_ = hwnd;
  if (!hwnd_) {
    return -1;
  }

  ::SetUserObjectInformationA(::GetCurrentProcess(),
                              UOI_TIMERPROC_EXCEPTION_SUPPRESSION, FALSE, 1);

  RETURN_IF_FAILED(::CoCreateInstance(
      CLSID_DirectManipulationManager, nullptr, CLSCTX_INPROC_SERVER,
      IID_IDirectManipulationManager, &manager_));
  RETURN_IF_FAILED(manager_->GetUpdateManager(
      IID_IDirectManipulationUpdateManager, &update_manager_));
  RETURN_IF_FAILED(manager_->CreateViewport(
      nullptr, hwnd_, IID_IDirectManipulationViewport, &viewport_));
  DIRECTMANIPULATION_CONFIGURATION configuration =
      DIRECTMANIPULATION_CONFIGURATION_INTERACTION |
      DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_X |
      DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_Y |
      DIRECTMANIPULATION_CONFIGURATION_SCALING |
      DIRECTMANIPULATION_CONFIGURATION_TRANSLATION_INERTIA;
  RETURN_IF_FAILED(viewport_->ActivateConfiguration(configuration));
  RETURN_IF_FAILED(viewport_->SetViewportOptions(
      DIRECTMANIPULATION_VIEWPORT_OPTIONS_MANUALUPDATE));
  handler_ = DirectManipulationEventHandler::Create(this);
  RETURN_IF_FAILED(viewport_->AddEventHandler(hwnd_, handler_.Get(),
                                              &viewport_handler_cookie_));
  RECT rect = {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
  RETURN_IF_FAILED(viewport_->SetViewportRect(&rect));
  RETURN_IF_FAILED(manager_->Activate(hwnd_));
  RETURN_IF_FAILED(viewport_->Enable());
  RETURN_IF_FAILED(update_manager_->Update(nullptr));
  return 0;
}

void DirectManipulationController::ResizeViewport(unsigned int width,
                                                  unsigned int height) {
  if (viewport_) {
    RECT rect = {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    WARN_IF_FAILED(viewport_->SetViewportRect(&rect));
  }
}

void DirectManipulationController::SetDelegate(
    DirectManipulationDelegate* delegate) {
  delegate_ = delegate;
}

void DirectManipulationController::SetContact(UINT contact_id) {
  if (viewport_) {
    viewport_->SetContact(contact_id);
  }
}

void DirectManipulationController::Update() {
  if (update_manager_) {
    HRESULT hr = update_manager_->Update(nullptr);
    if (FAILED(hr)) {
      FML_LOG(ERROR) << "update_manager_->Update failed";
      DWORD error = ::GetLastError();
      FML_LOG(ERROR) << error;
      LPWSTR message = nullptr;
      ::FormatMessageW(
          FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
              FORMAT_MESSAGE_IGNORE_INSERTS,
          nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
          reinterpret_cast<LPWSTR>(&message), 0, nullptr);
      if (message) {
        FML_LOG(ERROR) << WCharBufferToString(message);
        ::LocalFree(message);
      }
    }
  }
}

void DirectManipulationController::SetNeedsUpdate(bool needs_update) {
  if (!hwnd_ || needs_update == timer_running_) {
    return;
  }
  if (needs_update) {
    // SetTimer is not precise; a 14ms interval ensures 60 Hz (~16ms) updates.
    timer_running_ = windows_proc_table_->SetTimer(
                         hwnd_, kDirectManipulationTimerId,
                         kDirectManipulationTimerIntervalMs, nullptr) != 0;
    if (!timer_running_) {
      FML_LOG(ERROR) << "Failed to start DirectManipulation timer";
    }
  } else {
    timer_running_ = false;
    if (!windows_proc_table_->KillTimer(hwnd_, kDirectManipulationTimerId)) {
      const DWORD error = ::GetLastError();
      FML_LOG(ERROR) << "Failed to stop DirectManipulation timer: " << error;
    }
  }
}

void DirectManipulationController::Destroy() {
  SetNeedsUpdate(false);
  if (handler_) {
    handler_->ClearController();
  }

  if (viewport_) {
    WARN_IF_FAILED(viewport_->Disable());
    WARN_IF_FAILED(viewport_->RemoveEventHandler(viewport_handler_cookie_));
    WARN_IF_FAILED(viewport_->Abandon());
  }

  if (hwnd_ && manager_) {
    WARN_IF_FAILED(manager_->Deactivate(hwnd_));
  }

  handler_.Reset();
  viewport_.Reset();
  update_manager_.Reset();
  manager_.Reset();
  hwnd_ = nullptr;
  viewport_handler_cookie_ = 0;
}

void DirectManipulationController::RegisterMessageHandlers(
    WindowMessageRouter& router) {
  router.RegisterHandler(DM_POINTERHITTEST, this);
  router.RegisterHandler(WM_TIMER, this);
  router.RegisterHandler(WM_SIZE, this);
  router.RegisterHandler(WM_SHOWWINDOW, this);
  router.RegisterHandler(WM_DESTROY, this);
  router.RegisterHandler(WM_NCDESTROY, this);
}

void DirectManipulationController::UnregisterMessageHandlers(
    WindowMessageRouter& router) {
  router.UnregisterHandler(this);
}

std::optional<LRESULT> DirectManipulationController::HandleWindowMessage(
    HWND hwnd,
    UINT message,
    WPARAM wparam,
    LPARAM lparam) {
  switch (message) {
    case DM_POINTERHITTEST: {
      UINT contact_id = GET_POINTERID_WPARAM(wparam);
      POINTER_INPUT_TYPE pointer_type;
      if (windows_proc_table_->GetPointerType(contact_id, &pointer_type) &&
          pointer_type == PT_TOUCHPAD) {
        SetContact(contact_id);
      }
      return std::nullopt;
    }
    case WM_TIMER: {
      if (wparam == kDirectManipulationTimerId) {
        if (timer_running_) {
          Update();
        }
        return 0;
      }
      return std::nullopt;
    }
    case WM_SIZE: {
      ResizeViewport(LOWORD(lparam), HIWORD(lparam));
      return std::nullopt;
    }
    case WM_SHOWWINDOW: {
      if (wparam == FALSE) {
        SetNeedsUpdate(false);
      }
      return std::nullopt;
    }
    case WM_DESTROY:
    case WM_NCDESTROY: {
      Destroy();
      return std::nullopt;
    }
    default:
      return std::nullopt;
  }
}

}  // namespace windows_embedder
}  // namespace flutter
