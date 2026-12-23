// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_HOST_WINDOW_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_HOST_WINDOW_H_

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/common/windowing.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/view/flutter_view_controller.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
#include "flutter/shell/platform/windows/windowing/policies/fullscreen_policy.h"
#include "flutter/shell/platform/windows/windowing/policies/modal_policy.h"
#include "flutter/shell/platform/windows/windowing/policies/positioning_policy.h"
#include "flutter/shell/platform/windows/windowing/policies/sizing_policy.h"
#include "flutter/shell/platform/windows/windowing/policies/window_chrome_policy.h"

namespace flutter {
namespace windows_embedder {

using ::flutter::WindowArchetype;

class DisplayManager;
class Engine;
class HostWindow;
class PlatformTaskRunner;

// Narrow delegate interface implemented by WindowManager / host coordinators
// to observe HostWindow lifecycle, message, and presentation events without
// coupling HostWindow to Engine or WindowManager internals.
class HostWindowDelegate {
 public:
  virtual ~HostWindowDelegate() = default;

  // Invoked for Win32 messages dispatched after WM_NCCREATE (excluding
  // WM_NCDESTROY). Returning an engaged LRESULT short-circuits default
  // handling.
  virtual std::optional<LRESULT> OnMessage(HostWindow* window,
                                           HWND hwnd,
                                           UINT message,
                                           WPARAM wparam,
                                           LPARAM lparam) {
    return std::nullopt;
  }

  // Invoked to forward top-level messages (e.g. WM_ACTIVATE) to plugin /
  // top-level WindowProc delegates before C++ activation handling.
  virtual std::optional<LRESULT> OnTopLevelWindowProc(HWND hwnd,
                                                      UINT message,
                                                      WPARAM wparam,
                                                      LPARAM lparam) {
    return std::nullopt;
  }

  // Invoked from WM_NCDESTROY after GWLP_USERDATA is cleared. The delegate
  // may destroy |window| during this call.
  virtual void OnWindowDestroyed(HostWindow* window, HWND hwnd) {}

  // Invoked when the window is first shown after its initial frame renders.
  virtual void OnShow(HostWindow* window, HWND hwnd) {}

  // Invoked when the host window focuses its child view on activation.
  virtual void OnFocus(HostWindow* window, HWND hwnd) {}
};

// Parameters used to construct a HostWindow with composed archetype policies.
struct HostWindowCreationConfig {
  WindowArchetype archetype = WindowArchetype::kRegular;
  HostWindowDelegate* delegate = nullptr;
  Engine* engine = nullptr;
  PlatformTaskRunner* task_runner = nullptr;
  const DisplayManager* display_manager = nullptr;
  std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr;

  DWORD window_style = WS_OVERLAPPEDWINDOW;
  DWORD extended_window_style = 0;
  std::wstring title;
  flutter::BoxConstraints box_constraints;
  flutter::Rect initial_window_rect;
  std::optional<HWND> owner_window;
  int cmd_show = SW_SHOWNORMAL;

  bool sized_to_content = false;
  bool resizable = true;

  // Set for kTooltip, kPopup, and kSatellite archetypes.
  flutter::GetWindowPositionCallback get_position_callback = nullptr;

  // Optional hook for taskbar fullscreen notifications in tests.
  FullscreenPolicy::TaskbarFullscreenHook taskbar_hook = nullptr;
};

// Single concrete top-level Win32 window host composed with archetype-specific
// policies (SizingPolicy, WindowChromePolicy, and optional PositioningPolicy,
// ModalPolicy, FullscreenPolicy). Replaces the legacy 6-class HostWindow*
// inheritance hierarchy while preserving behavioral parity and fixing Win32
// lifetime/initialization hazards.
class HostWindow final : public FlutterViewSizingDelegate {
 public:
  // Creates a regular top-level window.
  static std::unique_ptr<HostWindow> CreateRegularWindow(
      HostWindowDelegate* delegate,
      Engine* engine,
      const flutter::WindowSizeRequest& preferred_size,
      const flutter::BoxConstraints& constraints,
      LPCWSTR title,
      bool sized_to_content,
      bool resizable);

  // Creates a dialog window (modal to |owner_window| if present).
  static std::unique_ptr<HostWindow> CreateDialogWindow(
      HostWindowDelegate* delegate,
      Engine* engine,
      const flutter::WindowSizeRequest& preferred_size,
      const flutter::BoxConstraints& constraints,
      LPCWSTR title,
      std::optional<HWND> const& owner_window,
      bool sized_to_content,
      bool resizable);

  // Creates a non-activating tooltip window anchored to |parent|.
  static std::unique_ptr<HostWindow> CreateTooltipWindow(
      HostWindowDelegate* delegate,
      Engine* engine,
      const flutter::BoxConstraints& constraints,
      flutter::GetWindowPositionCallback get_position_callback,
      HWND parent);

  // Creates a popup window anchored to |parent|.
  static std::unique_ptr<HostWindow> CreatePopupWindow(
      HostWindowDelegate* delegate,
      Engine* engine,
      const flutter::BoxConstraints& constraints,
      flutter::GetWindowPositionCallback get_position_callback,
      HWND parent);

  // Creates a satellite window anchored to |parent|.
  static std::unique_ptr<HostWindow> CreateSatelliteWindow(
      HostWindowDelegate* delegate,
      Engine* engine,
      const flutter::WindowSizeRequest& preferred_size,
      const flutter::BoxConstraints& constraints,
      flutter::GetWindowPositionCallback get_position_callback,
      HWND parent,
      LPCWSTR title,
      bool sized_to_content,
      bool resizable);

  // Creates a HostWindow from an explicit creation configuration (allows
  // standalone unit tests with |engine == nullptr|).
  static std::unique_ptr<HostWindow> Create(
      const HostWindowCreationConfig& config);

  ~HostWindow() override;

  // Looks up the HostWindow associated with |hwnd| via GWLP_USERDATA.
  // Returns nullptr before WM_NCCREATE or after WM_NCDESTROY.
  static HostWindow* GetThisFromHandle(HWND hwnd);

  // Returns active (non-destroying) HostWindows directly owned by |owner_hwnd|.
  static std::vector<HostWindow*> GetOwnedWindows(HWND owner_hwnd);

  // Returns the current logical client content size of |hwnd|.
  static flutter::ActualWindowSize GetWindowContentSize(HWND hwnd);

  // FlutterViewSizingDelegate:
  void DidUpdateViewSize(size_t width, size_t height) override;
  PhysicalWindowBounds GetWorkArea() const override;

  HWND GetWindowHandle() const { return window_handle_; }
  HWND GetFlutterViewWindowHandle() const;
  FlutterViewController* view_controller() const {
    return view_controller_.get();
  }
  WindowArchetype archetype() const { return archetype_; }
  bool is_being_destroyed() const { return is_being_destroyed_; }
  uint64_t creation_sequence() const { return creation_sequence_; }
  const WindowsProcTable* windows_proc_table() const {
    return windows_proc_table_.get();
  }

  SizingPolicy* sizing_policy() const { return sizing_policy_.get(); }
  PositioningPolicy* positioning_policy() const {
    return positioning_policy_.get();
  }
  ModalPolicy* modal_policy() const { return modal_policy_.get(); }
  FullscreenPolicy* fullscreen_policy() const {
    return fullscreen_policy_.get();
  }
  WindowChromePolicy* chrome_policy() const { return chrome_policy_.get(); }

  void SetContentSize(const flutter::WindowSizeRequest& size);
  void SetConstraints(const flutter::WindowConstraints& constraints);
  void SetFullscreen(bool fullscreen,
                     std::optional<FlutterEngineDisplayId> display_id);
  bool GetFullscreen() const;

  void UpdatePosition();
  void OnParentMoved();
  void SetSatelliteParent(HWND new_parent);

  HostWindow* GetOwnerWindow() const;
  void UpdateModalState();
  void FocusRootView();

  // Runs pre-show placement (e.g. satellite initial placement) before the
  // window is shown for the first time.
  void OnFirstFrame();

  // Explicitly destroys the underlying HWND if still valid.
  void Destroy();

 private:
  explicit HostWindow(const HostWindowCreationConfig& config);

  bool Initialize(const HostWindowCreationConfig& config);
  bool InitializeFlutterView(Engine* engine,
                             const HostWindowCreationConfig& config);

  static bool RegisterWindowClass();
  static void UnregisterWindowClass();

  static LRESULT CALLBACK WndProc(HWND hwnd,
                                  UINT message,
                                  WPARAM wparam,
                                  LPARAM lparam);
  LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam);

  void HandleWindowActivation(HWND hwnd, WPARAM wparam);
  void SendCurrentWindowMetrics();

  WindowArchetype archetype_;
  HostWindowDelegate* delegate_ = nullptr;
  const DisplayManager* display_manager_ = nullptr;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;

  HWND window_handle_ = nullptr;
  int cmd_show_ = SW_SHOWNORMAL;
  bool class_registered_ = false;
  bool is_being_destroyed_ = false;
  uint64_t creation_sequence_ = 0;

  std::shared_ptr<std::atomic<bool>> alive_token_;

  // Policies are created before the HWND and torn down AFTER view_controller_
  // in ~HostWindow() so raster/view callbacks can never outlive them.
  std::unique_ptr<WindowChromePolicy> chrome_policy_;
  std::unique_ptr<SizingPolicy> sizing_policy_;
  std::unique_ptr<PositioningPolicy> positioning_policy_;
  std::unique_ptr<ModalPolicy> modal_policy_;
  std::unique_ptr<FullscreenPolicy> fullscreen_policy_;

  std::unique_ptr<FlutterViewController> view_controller_;

  FML_DISALLOW_COPY_AND_ASSIGN(HostWindow);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_WINDOWING_HOST_WINDOW_H_
