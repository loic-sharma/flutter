// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/flutter_windows_internal.h"
#include "flutter/shell/platform/windows/public/flutter_windows.h"
#include "flutter/shell/platform/windows/window_manager_ffi.h"
#include "gtest/gtest.h"

namespace flutter {
namespace testing {
namespace {

// =============================================================================
// 1. Compile-time ABI signature checks for all 66 embedder-exported functions.
// =============================================================================

// --- public/flutter_windows.h (32 exports) ---
static_assert(std::is_same_v<
              decltype(&FlutterDesktopViewControllerCreate),
              FlutterDesktopViewControllerRef (*)(int,
                                                  int,
                                                  FlutterDesktopEngineRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopViewControllerDestroy),
                             void (*)(FlutterDesktopViewControllerRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopViewControllerGetViewId),
                   FlutterDesktopViewId (*)(FlutterDesktopViewControllerRef)>);
static_assert(std::is_same_v<
              decltype(&FlutterDesktopViewControllerGetEngine),
              FlutterDesktopEngineRef (*)(FlutterDesktopViewControllerRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopViewControllerGetView),
                   FlutterDesktopViewRef (*)(FlutterDesktopViewControllerRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopViewControllerForceRedraw),
                             void (*)(FlutterDesktopViewControllerRef)>);
static_assert(std::is_same_v<
              decltype(&FlutterDesktopViewControllerHandleTopLevelWindowProc),
              bool (*)(FlutterDesktopViewControllerRef,
                       HWND,
                       UINT,
                       WPARAM,
                       LPARAM,
                       LRESULT*)>);

static_assert(std::is_same_v<decltype(&FlutterDesktopEngineCreate),
                             FlutterDesktopEngineRef (*)(
                                 const FlutterDesktopEngineProperties*)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineDestroy),
                             bool (*)(FlutterDesktopEngineRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineRun),
                             bool (*)(FlutterDesktopEngineRef, const char*)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineProcessMessages),
                             uint64_t (*)(FlutterDesktopEngineRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineReloadSystemFonts),
                             void (*)(FlutterDesktopEngineRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineGetPluginRegistrar),
                   FlutterDesktopPluginRegistrarRef (*)(FlutterDesktopEngineRef,
                                                        const char*)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineGetMessenger),
                   FlutterDesktopMessengerRef (*)(FlutterDesktopEngineRef)>);
static_assert(std::is_same_v<
              decltype(&FlutterDesktopEngineGetTextureRegistrar),
              FlutterDesktopTextureRegistrarRef (*)(FlutterDesktopEngineRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineSetNextFrameCallback),
                   void (*)(FlutterDesktopEngineRef, VoidCallback, void*)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineIsPlatformThread),
                             bool (*)(FlutterDesktopEngineRef)>);
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopEnginePostPlatformThreadTask),
        void (*)(FlutterDesktopEngineRef, VoidCallback, VoidCallback, void*)>);

static_assert(std::is_same_v<decltype(&FlutterDesktopViewGetHWND),
                             HWND (*)(FlutterDesktopViewRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopViewGetGraphicsAdapter),
                             IDXGIAdapter* (*)(FlutterDesktopViewRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineGetGraphicsAdapter),
                   bool (*)(FlutterDesktopEngineRef, IDXGIAdapter**)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineProcessExternalWindowMessage),
                   bool (*)(FlutterDesktopEngineRef,
                            HWND,
                            UINT,
                            WPARAM,
                            LPARAM,
                            LRESULT*)>);

static_assert(std::is_same_v<
              decltype(&FlutterDesktopPluginRegistrarGetView),
              FlutterDesktopViewRef (*)(FlutterDesktopPluginRegistrarRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopPluginRegistrarGetViewById),
                   FlutterDesktopViewRef (*)(FlutterDesktopPluginRegistrarRef,
                                             FlutterDesktopViewId)>);
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopPluginRegistrarRegisterTopLevelWindowProcDelegate),
        void (*)(FlutterDesktopPluginRegistrarRef,
                 FlutterDesktopWindowProcCallback,
                 void*)>);
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopPluginRegistrarUnregisterTopLevelWindowProcDelegate),
        void (*)(FlutterDesktopPluginRegistrarRef,
                 FlutterDesktopWindowProcCallback)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopPluginRegistrarGetGraphicsAdapter),
                   bool (*)(FlutterDesktopPluginRegistrarRef, IDXGIAdapter**)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopPluginRegistrarIsPlatformThread),
                   bool (*)(FlutterDesktopPluginRegistrarRef)>);
static_assert(std::is_same_v<
              decltype(&FlutterDesktopPluginRegistrarPostPlatformThreadTask),
              void (*)(FlutterDesktopPluginRegistrarRef,
                       VoidCallback,
                       VoidCallback,
                       void*)>);

static_assert(
    std::is_same_v<decltype(&FlutterDesktopGetDpiForHWND), UINT (*)(HWND)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopGetDpiForMonitor),
                             UINT (*)(HMONITOR)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopResyncOutputStreams), void (*)()>);

// --- flutter_windows_internal.h (3 exports) ---
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineCreateViewController),
                   FlutterDesktopViewControllerRef (*)(
                       FlutterDesktopEngineRef,
                       const FlutterDesktopViewControllerProperties*)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopEngineRegisterPlatformViewType),
                   void (*)(FlutterDesktopEngineRef,
                            const char*,
                            FlutterPlatformViewTypeEntry)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopEngineForId),
                             FlutterDesktopEngineRef (*)(int64_t)>);

// --- common/public/flutter_messenger.h (9 exports) ---
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerSend),
                             bool (*)(FlutterDesktopMessengerRef,
                                      const char*,
                                      const uint8_t*,
                                      size_t)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerSendWithReply),
                             bool (*)(FlutterDesktopMessengerRef,
                                      const char*,
                                      const uint8_t*,
                                      size_t,
                                      FlutterDesktopBinaryReply,
                                      void*)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopMessengerSendResponse),
                   void (*)(FlutterDesktopMessengerRef,
                            const FlutterDesktopMessageResponseHandle*,
                            const uint8_t*,
                            size_t)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerSetCallback),
                             void (*)(FlutterDesktopMessengerRef,
                                      const char*,
                                      FlutterDesktopMessageCallback,
                                      void*)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopMessengerAddRef),
                   FlutterDesktopMessengerRef (*)(FlutterDesktopMessengerRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerRelease),
                             void (*)(FlutterDesktopMessengerRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerIsAvailable),
                             bool (*)(FlutterDesktopMessengerRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopMessengerLock),
                   FlutterDesktopMessengerRef (*)(FlutterDesktopMessengerRef)>);
static_assert(std::is_same_v<decltype(&FlutterDesktopMessengerUnlock),
                             void (*)(FlutterDesktopMessengerRef)>);

// --- common/public/flutter_plugin_registrar.h (3 exports) ---
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopPluginRegistrarGetMessenger),
        FlutterDesktopMessengerRef (*)(FlutterDesktopPluginRegistrarRef)>);
static_assert(
    std::is_same_v<decltype(&FlutterDesktopRegistrarGetTextureRegistrar),
                   FlutterDesktopTextureRegistrarRef (*)(
                       FlutterDesktopPluginRegistrarRef)>);
static_assert(std::is_same_v<
              decltype(&FlutterDesktopPluginRegistrarSetDestructionHandler),
              void (*)(FlutterDesktopPluginRegistrarRef,
                       FlutterDesktopOnPluginRegistrarDestroyed)>);

// --- common/public/flutter_texture_registrar.h (3 exports) ---
static_assert(std::is_same_v<
              decltype(&FlutterDesktopTextureRegistrarRegisterExternalTexture),
              int64_t (*)(FlutterDesktopTextureRegistrarRef,
                          const FlutterDesktopTextureInfo*)>);
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopTextureRegistrarUnregisterExternalTexture),
        void (*)(FlutterDesktopTextureRegistrarRef,
                 int64_t,
                 void (*)(void*),
                 void*)>);
static_assert(
    std::is_same_v<
        decltype(&FlutterDesktopTextureRegistrarMarkExternalTextureFrameAvailable),
        bool (*)(FlutterDesktopTextureRegistrarRef, int64_t)>);

// --- window_manager_ffi.h (16 exports) ---
static_assert(
    std::is_same_v<decltype(&InternalFlutterWindows_WindowManager_Initialize),
                   void (*)(int64_t, const flutter::WindowingInitRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_CreateRegularWindow),
        FlutterViewId (*)(int64_t,
                          const flutter::RegularWindowCreationRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_CreateDialogWindow),
        FlutterViewId (*)(int64_t,
                          const flutter::DialogWindowCreationRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_CreateTooltipWindow),
        FlutterViewId (*)(int64_t,
                          const flutter::TooltipWindowCreationRequest*)>);
static_assert(std::is_same_v<
              decltype(&InternalFlutterWindows_WindowManager_CreatePopupWindow),
              FlutterViewId (*)(int64_t,
                                const flutter::PopupWindowCreationRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_GetTopLevelWindowHandle),
        HWND (*)(int64_t, FlutterViewId)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_GetWindowContentSize),
        flutter::ActualWindowSize (*)(HWND)>);
static_assert(std::is_same_v<
              decltype(&InternalFlutterWindows_WindowManager_SetWindowSize),
              void (*)(HWND, const flutter::WindowSizeRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_SetWindowConstraints),
        void (*)(HWND, const flutter::WindowConstraints*)>);
static_assert(std::is_same_v<
              decltype(&InternalFlutterWindows_WindowManager_SetFullscreen),
              void (*)(HWND, const flutter::FullscreenRequest*)>);
static_assert(std::is_same_v<
              decltype(&InternalFlutterWindows_WindowManager_OnDestroyWindow),
              void (*)(HWND)>);
static_assert(std::is_same_v<
              decltype(&InternalFlutterWindows_WindowManager_GetFullscreen),
              bool (*)(HWND)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_UpdateTooltipPosition),
        void (*)(HWND)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_UpdatePopupPosition),
        void (*)(HWND)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_CreateSatelliteWindow),
        FlutterViewId (*)(int64_t,
                          const flutter::SatelliteWindowCreationRequest*)>);
static_assert(
    std::is_same_v<
        decltype(&InternalFlutterWindows_WindowManager_SetSatelliteParent),
        void (*)(HWND, HWND)>);

// =============================================================================
// 2. Enum value & struct layout checks (sizeof and offsetof).
// =============================================================================

static_assert(NoPreference == 0);
static_assert(LowPowerPreference == 1);
static_assert(HighPerformancePreference == 2);

static_assert(Default == 0);
static_assert(RunOnPlatformThread == 1);
static_assert(RunOnSeparateThread == 2);

static_assert(DefaultAccessibilityMode == 0);
static_assert(IAccessibleMode == 1);
static_assert(IAccessibleExMode == 2);

static_assert(DefaultImpeller == 0);
static_assert(EnabledImpeller == 1);
static_assert(DisabledImpeller == 2);

// Public & internal C structs (64-bit Windows ABI).
static_assert(sizeof(void*) == 8, "Expected 64-bit Windows target");

static_assert(sizeof(FlutterDesktopEngineProperties) == 72);
static_assert(offsetof(FlutterDesktopEngineProperties, assets_path) == 0);
static_assert(offsetof(FlutterDesktopEngineProperties, icu_data_path) == 8);
static_assert(offsetof(FlutterDesktopEngineProperties, aot_library_path) == 16);
static_assert(offsetof(FlutterDesktopEngineProperties, dart_entrypoint) == 24);
static_assert(offsetof(FlutterDesktopEngineProperties, dart_entrypoint_argc) ==
              32);
static_assert(offsetof(FlutterDesktopEngineProperties, dart_entrypoint_argv) ==
              40);
static_assert(offsetof(FlutterDesktopEngineProperties, gpu_preference) == 48);
static_assert(offsetof(FlutterDesktopEngineProperties, ui_thread_policy) == 52);
static_assert(offsetof(FlutterDesktopEngineProperties, accessibility_mode) ==
              56);
static_assert(offsetof(FlutterDesktopEngineProperties, impeller_switch) == 60);
static_assert(offsetof(FlutterDesktopEngineProperties, enable_flutter_gpu) ==
              64);

static_assert(sizeof(FlutterDesktopViewControllerProperties) == 8);
static_assert(offsetof(FlutterDesktopViewControllerProperties, width) == 0);
static_assert(offsetof(FlutterDesktopViewControllerProperties, height) == 4);

static_assert(sizeof(FlutterPlatformViewCreationParameters) == 40);
static_assert(offsetof(FlutterPlatformViewCreationParameters, struct_size) ==
              0);
static_assert(offsetof(FlutterPlatformViewCreationParameters, parent_window) ==
              8);
static_assert(offsetof(FlutterPlatformViewCreationParameters,
                       platform_view_type) == 16);
static_assert(offsetof(FlutterPlatformViewCreationParameters, user_data) == 24);
static_assert(offsetof(FlutterPlatformViewCreationParameters,
                       platform_view_id) == 32);

static_assert(sizeof(FlutterPlatformViewTypeEntry) == 24);
static_assert(offsetof(FlutterPlatformViewTypeEntry, struct_size) == 0);
static_assert(offsetof(FlutterPlatformViewTypeEntry, factory) == 8);
static_assert(offsetof(FlutterPlatformViewTypeEntry, user_data) == 16);

// All 13 FFI structs in window_manager_ffi.h matching _window_win32.dart.
static_assert(sizeof(WindowSizeRequest) == 24);
static_assert(offsetof(WindowSizeRequest, has_preferred_view_size) == 0);
static_assert(offsetof(WindowSizeRequest, preferred_view_width) == 8);
static_assert(offsetof(WindowSizeRequest, preferred_view_height) == 16);

static_assert(sizeof(WindowConstraints) == 40);
static_assert(offsetof(WindowConstraints, has_view_constraints) == 0);
static_assert(offsetof(WindowConstraints, view_min_width) == 8);
static_assert(offsetof(WindowConstraints, view_min_height) == 16);
static_assert(offsetof(WindowConstraints, view_max_width) == 24);
static_assert(offsetof(WindowConstraints, view_max_height) == 32);

static_assert(sizeof(WindowRect) == 16);
static_assert(offsetof(WindowRect, left) == 0);
static_assert(offsetof(WindowRect, top) == 4);
static_assert(offsetof(WindowRect, width) == 8);
static_assert(offsetof(WindowRect, height) == 12);

static_assert(sizeof(WindowSize) == 8);
static_assert(offsetof(WindowSize, width) == 0);
static_assert(offsetof(WindowSize, height) == 4);

static_assert(sizeof(RegularWindowCreationRequest) == 80);
static_assert(offsetof(RegularWindowCreationRequest, preferred_size) == 0);
static_assert(offsetof(RegularWindowCreationRequest, preferred_constraints) ==
              24);
static_assert(offsetof(RegularWindowCreationRequest, title) == 64);
static_assert(offsetof(RegularWindowCreationRequest, sized_to_content) == 72);
static_assert(offsetof(RegularWindowCreationRequest, resizable) == 73);

static_assert(sizeof(DialogWindowCreationRequest) == 88);
static_assert(offsetof(DialogWindowCreationRequest, preferred_size) == 0);
static_assert(offsetof(DialogWindowCreationRequest, preferred_constraints) ==
              24);
static_assert(offsetof(DialogWindowCreationRequest, title) == 64);
static_assert(offsetof(DialogWindowCreationRequest, parent_or_null) == 72);
static_assert(offsetof(DialogWindowCreationRequest, sized_to_content) == 80);
static_assert(offsetof(DialogWindowCreationRequest, resizable) == 81);

static_assert(sizeof(TooltipWindowCreationRequest) == 56);
static_assert(offsetof(TooltipWindowCreationRequest, preferred_constraints) ==
              0);
static_assert(offsetof(TooltipWindowCreationRequest, parent) == 40);
static_assert(offsetof(TooltipWindowCreationRequest, get_position_callback) ==
              48);

static_assert(sizeof(PopupWindowCreationRequest) == 56);
static_assert(offsetof(PopupWindowCreationRequest, preferred_constraints) == 0);
static_assert(offsetof(PopupWindowCreationRequest, parent) == 40);
static_assert(offsetof(PopupWindowCreationRequest, get_position_callback) ==
              48);

static_assert(sizeof(SatelliteWindowCreationRequest) == 96);
static_assert(offsetof(SatelliteWindowCreationRequest, preferred_size) == 0);
static_assert(offsetof(SatelliteWindowCreationRequest, preferred_constraints) ==
              24);
static_assert(offsetof(SatelliteWindowCreationRequest, parent) == 64);
static_assert(offsetof(SatelliteWindowCreationRequest, get_position_callback) ==
              72);
static_assert(offsetof(SatelliteWindowCreationRequest, title) == 80);
static_assert(offsetof(SatelliteWindowCreationRequest, sized_to_content) == 88);
static_assert(offsetof(SatelliteWindowCreationRequest, resizable) == 89);

static_assert(sizeof(WindowsMessage) == 56);
static_assert(offsetof(WindowsMessage, view_id) == 0);
static_assert(offsetof(WindowsMessage, hwnd) == 8);
static_assert(offsetof(WindowsMessage, message) == 16);
static_assert(offsetof(WindowsMessage, wParam) == 24);
static_assert(offsetof(WindowsMessage, lParam) == 32);
static_assert(offsetof(WindowsMessage, result) == 40);
static_assert(offsetof(WindowsMessage, handled) == 48);

static_assert(sizeof(WindowingInitRequest) == 8);
static_assert(offsetof(WindowingInitRequest, on_message) == 0);

static_assert(sizeof(ActualWindowSize) == 16);
static_assert(offsetof(ActualWindowSize, width) == 0);
static_assert(offsetof(ActualWindowSize, height) == 8);

static_assert(sizeof(FullscreenRequest) == 16);
static_assert(offsetof(FullscreenRequest, fullscreen) == 0);
static_assert(offsetof(FullscreenRequest, has_display_id) == 1);
static_assert(offsetof(FullscreenRequest, display_id) == 8);

TEST(ConformanceAbiTest, StructDefaultsAndUtilitiesSmoke) {
  WindowSizeRequest size_req;
  EXPECT_FALSE(size_req.has_preferred_view_size);

  WindowConstraints constraints;
  EXPECT_FALSE(constraints.has_view_constraints);

  RegularWindowCreationRequest reg_req;
  EXPECT_FALSE(reg_req.sized_to_content);
  EXPECT_TRUE(reg_req.resizable);

  DialogWindowCreationRequest dlg_req;
  EXPECT_FALSE(dlg_req.sized_to_content);
  EXPECT_TRUE(dlg_req.resizable);

  SatelliteWindowCreationRequest sat_req;
  EXPECT_FALSE(sat_req.sized_to_content);
  EXPECT_TRUE(sat_req.resizable);

  EXPECT_GT(FlutterDesktopGetDpiForHWND(nullptr), 0u);
}

}  // namespace
}  // namespace testing
}  // namespace flutter
