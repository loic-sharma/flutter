# Flutter Windows Embedder — Architecture Design & Audit

## 1. Overview & Objectives

This document records the architectural design, resolved structural audit items, behavioral/ABI invariants, and module structure of the Flutter Windows embedder (`engine/src/flutter/shell/platform/windows/`).

### Key Goals
1. **100% Source, Binary/ABI, and Channel Protocol Parity**:
   - Exact 165-symbol export parity in `flutter_windows.dll` (50 `FlutterDesktop*` + 16 `InternalFlutterWindows_WindowManager_*` + 99 `InternalFlutterGpu_*`), verified by `tools/check_exports.py` against `tools/baseline_exports.txt` and compile-time `conformance/abi_contract_unittests.cc`.
   - Preserves `public/flutter_windows.h`, `flutter_windows_internal.h`, `window_manager_ffi.h`/`window_manager.h`, `common/public/*`, `client_wrapper/`, and `@ffi.Native` FFI contracts.
2. **Modular Decomposition & Deterministic Lifetime**:
   - Decomposes legacy god classes into cohesive subsystems under `namespace flutter::windows_embedder`, enforces thread affinity (`FML_DCHECK`) and a deterministic 6-step shutdown sequence, replaces the 6-class `HostWindow` inheritance hierarchy with composable policies, and fixes identified Win32/COM/lifetime bugs.

---

## 2. Resolved Audit Items

### 2.1 Architectural Flaws Eliminated
1. **Engine Coordinator Decomposition**:
   - Split monolithic `FlutterWindowsEngine` into slim `Engine` coordinator + `EmbedderBridge`, `ViewRegistry`, `PlatformTaskRunner` & `VsyncScheduler`, `ProjectBundle`, and `PluginHost` (uniform internal plugin registration).
2. **Window & View Controller Decomposition**:
   - Separated thin `Win32Window` + modular `WindowMessageRouter` from focused controllers (`PointerInputController`, `DirectManipulationController`, `KeyboardInputController`, `ImeController`, `AccessibilityHost`, `ResizeCoordinator`, `RenderSurface`), connected via narrow per-subsystem interfaces while preserving `WindowsProcTable` as the testing seam.
3. **Composable `HostWindow` Policies**:
   - Replaced the 6-class inheritance hierarchy with a single concrete `HostWindow` composed with focused policies (`SizingPolicy`, `PositioningPolicy`, `ModalPolicy`, `FullscreenPolicy`, `WindowChromePolicy`). `HostWindow` resets `view_controller_` deterministically before policy teardown.
4. **Safe Casts & Handle Validation**:
   - Safe policy lookup + null guards in `window_manager_api.cc`/`WindowManager`; consistent `FML_DCHECK` handle preconditions and safe null/error returns per §4.2.
5. **Lifecycle, Shutdown & Raw-Pointer Race Fixes**:
   - `Engine::Stop()` enforces the deterministic 6-step shutdown sequence (§5.3), rejects new `PlatformTaskRunner` posts at Step 1, keeps `messenger_` valid through Steps 2–5, destroys remaining `RenderSurface`s synchronously after `embedder_bridge_->Shutdown()` joins the raster thread, and drains/cancels queued platform tasks cleanly.
   - `HostWindow` passes `this` via `lpCreateParams` and binds `GWLP_USERDATA` in `WM_NCCREATE`.
6. **Targeted Win32 / COM / State-Machine Fixes**:
   - Ref-counted `FLUTTERVIEW` window class registration in `Win32Window`.
   - `PlatformHandler::ScopedClipboard::SetString` unlocks `HGLOBAL` before `SetClipboardData(CF_UNICODETEXT, ...)`.
   - `DirectManipulationEventHandler::AddRef` / `Release` return accurate COM reference counts.
   - `ResizeCoordinator` uses an explicit state machine (`kIdle`, `kResizeStarted`, `kFrameGenerated`, `kDone`) with remaining-budget `PlatformTaskRunner::PollOnce` pumping.

---

## 3. Critical Win32 / COM / Behavioral Invariants

1. **Window Creation & First-Frame Deferral**:
   - `Win32Window` child HWND is created with `WS_CHILD | WS_VISIBLE` on `HWND_MESSAGE` initially, then reparented via `SetParent` into `HostWindow` or the runner HWND.
   - `HostWindow` (`FLUTTER_HOST_WINDOW`) aligns top-left with `DWMWA_EXTENDED_FRAME_BOUNDS` drop shadow (`AlignOriginWithFrame`), applies `DWMWA_USE_IMMERSIVE_DARK_MODE`, calls `EnableNonClientDpiScaling(hwnd)` in `WM_NCCREATE`, intercepts `WM_NCLBUTTONDOWN` on `HTCAPTION`, and defers `ShowWindow(hwnd, cmd_show)` until the first frame callback fires on the platform thread.
   - On `WM_DESTROY` in `HostWindow`, the child `FlutterView` HWND is hidden and unparented (`ShowWindow(handle, SW_HIDE); SetParent(handle, nullptr);`) before child destruction.
2. **Mouse, Touch, Stylus & DirectManipulation**:
   - `GetMessageExtraInfo()` signature filtering (`0xFF515700` mask `0xFFFFFF00`), capture management across multi-button drags, `WM_SETCURSOR` (`HTCLIENT` -> `TRUE`), `WM_POINTER*` with `SequentialIdGenerator(0, 128)`, and `DirectManipulation` 14ms timer + inertia transform reset.
3. **Keyboard & IME**:
   - `VK_PACKET` ignored, `NormalizeShiftLParam`, AltGr `VK_LCONTROL`+`VK_RMENU` synthesis, `PeekMessage` `WM_CHAR`/`WM_DEADCHAR` pairing with surrogate-pair buffering, `KeyboardKeyHandler` (`KeyboardKeyEmbedderHandler` -> `KeyboardKeyChannelHandler`) + `TextInputPlugin` + `KeyboardInputController`, and IME composition state machine.
4. **Rendering, EGL/ANGLE, Textures & Resize**:
   - `egl::Manager` GPU preference + LUID/WARP fallback, `allow_inverted_surface` when Impeller is enabled, software fallback when `!egl_manager_` and Impeller is disabled, `ResizeCoordinator` `PollOnce` + `DwmFlush()`, and `ExternalTexture` (`PixelBuffer`, `D3D`).
5. **Lifecycle & App Exit**:
   - `LifecycleManager` manages `flutter/lifecycle` and `flutter/platform`, `WM_CLOSE` last-window `System.requestAppExit` flow, and coalesced `UpdateState` transitions.
6. **Accessibility**:
   - `WM_GETOBJECT` with `UiaRootObjectId` (gated by `#ifdef FLUTTER_ENGINE_USE_UIA`) or `OBJID_CLIENT` enables semantics, with `AXFragmentRootWin` + `AlertPlatformNodeDelegate` + `AXPlatformNodeWin` alert node and `FlutterDesktopAccessibilityMode`.

---

## 4. Exact ABI & 165-Symbol Export Inventory

Baseline captured via `dumpbin /EXPORTS` into `tools/baseline_exports.txt`: **165 exported symbols** (66 embedder-implemented + 99 `InternalFlutterGpu_*` re-exported from `embedder_as_internal_library`).

### 4.1 Symbol Groups (165 Total)
1. **`public/flutter_windows.h` (32 exports)**: ViewController (7), Engine (12), View & External Messages (3), Plugin Registrar Extensions (7), Freestanding Utilities (3).
2. **`flutter_windows_internal.h` (3 exports)**: `FlutterDesktopEngineCreateViewController`, `FlutterDesktopEngineRegisterPlatformViewType`, `FlutterDesktopEngineForId`.
3. **`common/public/` Implementations (15 exports)**: `flutter_messenger.h` (9), `flutter_plugin_registrar.h` (3), `flutter_texture_registrar.h` (3).
4. **`window_manager_ffi.h` / `window_manager.h` (16 exports)**: `InternalFlutterWindows_WindowManager_*`.
5. **`embedder_as_internal_library` (99 exports)**: `InternalFlutterGpu_*`.

### 4.2 C API Validation & Handle Identity Contract
| API Surface | Validation / Ownership Contract |
|---|---|
| `FlutterProjectArgs.engine_id` / `FlutterDesktopEngineForId` | `engine_id == reinterpret_cast<int64_t>(static_cast<Engine*>(this))`. `Engine::FromId` validates against the active-engine registry on the platform thread (`FML_DCHECK(IsPlatformThread)`). |
| `FlutterDesktopViewControllerCreate` | Takes ownership of `engine`; destroys `engine` immediately and returns `nullptr` if view creation or `Engine::Run` fails. |
| `FlutterDesktopEngineCreateViewController` | Borrows `engine` (caller retains ownership and must call `FlutterDesktopEngineDestroy`). |
| `PostPlatformThreadTask` (Engine & Registrar) | `FML_DCHECK(callback != nullptr)`; `on_cancel` is invoked on the platform thread if discarded before execution. |
| `Messenger` (`Send`, `SendWithReply`, `SendResponse`, `SetCallback`) | `FML_DCHECK(FlutterDesktopMessengerIsAvailable(messenger))`. `AddRef`/`Release`/`Lock`/`Unlock`/`IsAvailable` are thread-safe. |
| `GetGraphicsAdapter` (Engine / View / Registrar) | Returns `false` / `nullptr` safely when no EGL/D3D11 device is present. |
| `InternalFlutterWindows_WindowManager_*` | `GetTopLevelWindowHandle` returns `nullptr` if missing; setters/queries are safe no-ops / `false` when handle is null; `UpdateTooltipPosition` / `UpdatePopupPosition` validate `PositioningPolicy`. |
| Primary opaque handles (`Engine`, `ViewController`, `View`, `PluginRegistrar`, `TextureRegistrar`) | Validate non-null with `FML_DCHECK(handle != nullptr)` in debug builds. |

---

## 5. Module Architecture

### 5.1 Directory & Module Boundaries
```
engine/src/flutter/shell/platform/windows/
  DESIGN.md
  BUILD.gn
  public/flutter_windows.h
  flutter_windows_internal.h
  window_manager_ffi.h
  window_manager.h              # Forwarding header to window_manager_ffi.h + windowing/window_manager.h
  keyboard_key_embedder_handler.h # Forwarding header for generated flutter_key_map.g.cc
  flutter_key_map.g.cc
  tools/
    baseline_exports.txt        # Canonical 165-symbol baseline snapshot
    check_exports.py            # Automated dumpbin /EXPORTS parity verifier
  conformance/                  # Boundary-level C ABI & behavioral conformance suites
  api/                          # Thin C ABI & FFI facade
  core/                         # Engine, EmbedderBridge, ViewRegistry, PlatformTaskRunner,
                                # TaskRunnerWindow, VsyncScheduler, ProjectBundle, PluginHost
  platform/                     # WindowsProcTable, DpiUtils, DisplayManager, SystemUtils,
                                # EventWatcher, SequentialIdGenerator, WcharUtil, RectHelper
  graphics/                     # egl/, Compositor{OpenGL,Software}, RenderSurface,
                                # ExternalTexture{D3D,PixelBuffer}, TextureRegistrar
  view/                         # Win32Window, FlutterView, FlutterViewController, ResizeCoordinator
  input/                        # PointerInputController, DirectManipulationController,
                                # KeyboardInputController, KeyboardKey*, ImeController, TextInputPlugin
  services/                     # PlatformHandler, LifecycleManager, SettingsPlugin, CursorHandler,
                                # WindowProcDelegateManager, PlatformView{Plugin,Manager}
  accessibility/                # AccessibilityPlugin, AccessibilityHost, AccessibilityBridgeWindows,
                                # PlatformNodeDelegateWindows
  windowing/                    # WindowManager, HostWindow, policies/{Sizing,Positioning,Modal,
                                # Fullscreen,WindowChrome}Policy
  testing/                      # Shared test harness, EngineModifier, ViewModifier, mocks
  client_wrapper/               # Public C++ client wrapper
  fixtures/                     # Dart test fixture
```

### 5.2 Threading Invariants (`FML_DCHECK` Enforced)
1. **Platform Thread (`task_runner_->RunsTasksOnCurrentThread()`)**:
   - All Win32 HWND creation/destruction/message dispatch, `HostWindow` & policies, `WindowManager`, input controllers, `AccessibilityHost`/`AccessibilityBridgeWindows`, `PluginHost` handlers, `DisplayManager`, `ViewRegistry` mutations (exclusive lock), and `Engine` startup/shutdown.
2. **Raster Thread (engine render callbacks)**:
   - `CompositorOpenGL`/`CompositorSoftware`, `RenderSurface::Resize`, `ExternalTexture*::PopulateTexture`, `ViewRegistry::WithViewShared` (shared lock).
   - Cross-thread transitions post to `PlatformTaskRunner` via `PostTask` with weak/lifetime guards and never block the platform thread on `std::condition_variable`.
3. **Any-Thread Entrypoints**:
   - `IsPlatformThread`, `PostPlatformThreadTask`, `FlutterDesktopMessenger{AddRef,Release,IsAvailable,Lock,Unlock}`, and `FlutterDesktopTextureRegistrar*`.

### 5.3 Deterministic Shutdown Sequence (`Engine::Stop()`)
1. **Guard & Stop External Entrypoints**: Set `shutting_down_ = true`, call `task_runner_->BeginShutdown()` to reject new external posts, unregister top-level `WindowProc` delegates, and stop `SettingsPlugin` watchers while keeping `messenger_` available through Steps 2–5.
2. **Tear Down Multi-Window `HostWindow`s**: `window_manager_->OnEngineShutdown()` destroys active `HostWindow`s while `on_message_` and `messenger_` remain valid, then clears `on_message_`.
3. **Tear Down Remaining Views & Polling**: Stop `DirectManipulationController` polling on remaining views and call `RemoveView` for remaining non-implicit views in `ViewRegistry`.
4. **Shut Down `FlutterEngine` & Destroy Remaining Surfaces**: Invoke `embedder_bridge_->Shutdown()` (joining raster/UI/IO threads), then synchronously destroy remaining `RenderSurface`s before `egl_manager_` is torn down.
5. **Fire Registrar Destruction Callbacks & Invalidate Messenger**: Invoke `FlutterDesktopOnPluginRegistrarDestroyed` callbacks while `messenger_` is still available, then invalidate `messenger_` and release internal plugins.
6. **Drain / Cancel Pending Platform Tasks**: Flush/cancel remaining `PlatformTaskRunner` closures on the platform thread so `on_cancel` callbacks run deterministically.

### 5.4 Composable `HostWindow` Policy Design
One concrete `HostWindow` class parameterized by `WindowArchetype` (`kRegular`, `kDialog`, `kTooltip`, `kPopup`, `kSatellite`) owns `SizingPolicy`, optional `PositioningPolicy`, optional `ModalPolicy`, optional `FullscreenPolicy`, and `WindowChromePolicy`, destroying `view_controller_` before policy objects.
