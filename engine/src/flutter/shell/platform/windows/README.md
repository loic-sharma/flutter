# Windows Platform Embedder

This code is the glue between the Flutter engine and the Windows platform.
It is responsible for:

1. Launching the Flutter engine.
2. Providing and managing Win32 views and top-level host windows for the Flutter engine.
3. Dispatching platform events, accessibility, text input, and external textures between Win32/COM and the Flutter engine.

For more information on embedders, see the
[Flutter architectural overview](https://docs.flutter.dev/resources/architectural-overview).

See also:

1. [Flutter tool's Windows logic](https://github.com/flutter/flutter/tree/master/packages/flutter_tools/lib/src/windows) - Builds and runs Flutter Windows apps on the command line.
1. [Windows app template](https://github.com/flutter/flutter/tree/master/packages/flutter_tools/templates/app/windows.tmpl) - The entrypoint for Flutter Windows app.
1. [`DESIGN.md`](DESIGN.md) - Architecture overview, threading invariants, and shutdown contract.

## Developing

See:

1. [Setting up the Engine development environment](https://github.com/flutter/flutter/blob/main/docs/engine/contributing/Setting-up-the-Engine-development-environment.md)
2. [Compiling for Windows](https://github.com/flutter/flutter/blob/main/docs/engine/contributing/Compiling-the-engine.md#compiling-for-windows)
3. [Debugging Windows builds with Visual Studio](https://github.com/flutter/flutter/blob/main/docs/engine/Debugging-the-engine.md#debugging-windows-builds-with-visual-studio)

### Directory layout

1. [`public/`](public) and [`flutter_windows_internal.h`](flutter_windows_internal.h) - Public and internal C ABI headers.
1. [`api/`](api) - Thin C ABI and FFI export entrypoints.
1. [`core/`](core) - `Engine`, `EmbedderBridge`, `ViewRegistry`, `PlatformTaskRunner`, `VsyncScheduler`, `ProjectBundle`, and `PluginHost`.
1. [`platform/`](platform) - Win32 proc table seam, DPI utilities, `DisplayManager`, system utilities, and helpers.
1. [`graphics/`](graphics) - ANGLE/EGL management, OpenGL/software compositors, `RenderSurface`, and `TextureRegistrar`.
1. [`view/`](view) - `Win32Window`, `FlutterView`, `FlutterViewController`, and `ResizeCoordinator`.
1. [`input/`](input) - Pointer, DirectManipulation, keyboard, and IME/text input controllers.
1. [`services/`](services) - Cursor, lifecycle, platform, settings, window-proc delegate, and platform view services.
1. [`accessibility/`](accessibility) - MSAA/UIA accessibility host, plugin, and bridge.
1. [`windowing/`](windowing) - `WindowManager`, `HostWindow`, and composable sizing/positioning/modal/fullscreen/chrome policies.
1. [`conformance/`](conformance) and [`tools/`](tools) - ABI/behavioral conformance suites and `check_exports.py`.
1. [`//shell/platform/embedder/embedder.h`](https://github.com/flutter/flutter/blob/main/engine/src/flutter/shell/platform/embedder/embedder.h) - The API boundary between the Windows embedder and the Flutter engine.
