// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_DIRECT_MANIPULATION_CONTROLLER_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_DIRECT_MANIPULATION_CONTROLLER_H_

#include <windows.h>

#include <directmanipulation.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

#include "flutter/fml/macros.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/win32_window.h"

namespace flutter {
namespace windows_embedder {

class DirectManipulationController;

// Narrow delegate receiving pan/zoom gesture updates from DirectManipulation.
class DirectManipulationDelegate {
 public:
  virtual ~DirectManipulationDelegate() = default;

  virtual void OnPointerPanZoomStart(int32_t device_id) = 0;
  virtual void OnPointerPanZoomUpdate(int32_t device_id,
                                      double pan_x,
                                      double pan_y,
                                      double scale,
                                      double rotation) = 0;
  virtual void OnPointerPanZoomEnd(int32_t device_id) = 0;
  virtual void OnScrollInertiaCancel(int32_t device_id) = 0;
};

// Implements DirectManipulation COM event handling interfaces, receiving calls
// from the system when trackpad gesture events occur.
class DirectManipulationEventHandler
    : public IDirectManipulationViewportEventHandler,
      public IDirectManipulationInteractionEventHandler {
 public:
  static Microsoft::WRL::ComPtr<DirectManipulationEventHandler> Create(
      DirectManipulationController* controller);

  void ClearController() { controller_ = nullptr; }

  // |IUnknown|
  STDMETHODIMP QueryInterface(REFIID iid, void** ppv) override;
  ULONG STDMETHODCALLTYPE AddRef() override;
  ULONG STDMETHODCALLTYPE Release() override;

  // |IDirectManipulationViewportEventHandler|
  HRESULT STDMETHODCALLTYPE
  OnViewportStatusChanged(IDirectManipulationViewport* viewport,
                          DIRECTMANIPULATION_STATUS current,
                          DIRECTMANIPULATION_STATUS previous) override;

  // |IDirectManipulationViewportEventHandler|
  HRESULT STDMETHODCALLTYPE
  OnViewportUpdated(IDirectManipulationViewport* viewport) override;

  // |IDirectManipulationViewportEventHandler|
  HRESULT STDMETHODCALLTYPE
  OnContentUpdated(IDirectManipulationViewport* viewport,
                   IDirectManipulationContent* content) override;

  // |IDirectManipulationInteractionEventHandler|
  HRESULT STDMETHODCALLTYPE
  OnInteraction(IDirectManipulationViewport2* viewport,
                DIRECTMANIPULATION_INTERACTION_TYPE interaction) override;

 private:
  explicit DirectManipulationEventHandler(
      DirectManipulationController* controller);
  ~DirectManipulationEventHandler() = default;

  struct GestureData {
    float scale;
    float pan_x;
    float pan_y;
  };

  GestureData ConvertToGestureData(float transform[6]);
  int32_t GetDeviceId() const;

  std::atomic<ULONG> ref_count_{0};
  DirectManipulationController* controller_ = nullptr;
  bool during_synthesized_reset_ = false;
  bool during_inertia_ = false;
  GestureData initial_gesture_data_ = {
      1.0f,  // scale
      0.0f,  // pan_x
      0.0f,  // pan_y
  };
  float last_pan_x_ = 0.0f;
  float last_pan_y_ = 0.0f;
  float last_pan_delta_x_ = 0.0f;
  float last_pan_delta_y_ = 0.0f;

  FML_DISALLOW_COPY_AND_ASSIGN(DirectManipulationEventHandler);
};

// Manages DirectManipulation COM viewport/update lifecycle and routes
// DM_POINTERHITTEST, WM_TIMER, WM_SIZE, and teardown messages for a window.
class DirectManipulationController : public WindowMessageHandler {
 public:
  static constexpr UINT_PTR kDirectManipulationTimerId = 1;
  static constexpr UINT kDirectManipulationTimerIntervalMs = 14;

  explicit DirectManipulationController(
      DirectManipulationDelegate* delegate = nullptr,
      std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  ~DirectManipulationController() override;

  // Initializes a DirectManipulation viewport for |hwnd| with the specified
  // dimensions. Returns 0 on success or -1 on failure.
  int Init(HWND hwnd, unsigned int width, unsigned int height);

  // Resizes the DirectManipulation viewport when the window size changes.
  void ResizeViewport(unsigned int width, unsigned int height);

  // Sets the delegate receiving pan/zoom callbacks.
  void SetDelegate(DirectManipulationDelegate* delegate);
  DirectManipulationDelegate* delegate() const { return delegate_; }

  // Called when DM_POINTERHITTEST occurs with a PT_TOUCHPAD pointer.
  virtual void SetContact(UINT contact_id);

  // Polls the DirectManipulation update manager for pending gesture updates.
  virtual void Update();

  // Starts or stops the 14ms polling timer in response to interaction
  // notifications.
  void SetNeedsUpdate(bool needs_update);
  bool timer_running() const { return timer_running_; }

  // Releases the event handler, timer, and DirectManipulation COM objects.
  void Destroy();

  void RegisterMessageHandlers(WindowMessageRouter& router);
  void UnregisterMessageHandlers(WindowMessageRouter& router);

  // |WindowMessageHandler|
  std::optional<LRESULT> HandleWindowMessage(HWND hwnd,
                                             UINT message,
                                             WPARAM wparam,
                                             LPARAM lparam) override;

 protected:
  void set_window_handle(HWND hwnd) { hwnd_ = hwnd; }

 private:
  DirectManipulationDelegate* delegate_ = nullptr;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  HWND hwnd_ = nullptr;
  bool timer_running_ = false;
  DWORD viewport_handler_cookie_ = 0;

  Microsoft::WRL::ComPtr<IDirectManipulationManager> manager_;
  Microsoft::WRL::ComPtr<IDirectManipulationUpdateManager> update_manager_;
  Microsoft::WRL::ComPtr<IDirectManipulationViewport> viewport_;
  Microsoft::WRL::ComPtr<DirectManipulationEventHandler> handler_;

  FML_DISALLOW_COPY_AND_ASSIGN(DirectManipulationController);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_INPUT_DIRECT_MANIPULATION_CONTROLLER_H_
