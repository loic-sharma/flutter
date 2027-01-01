# Windows platform views prototype

Demos and measuring scripts for hosting WebView2 as a platform view on Windows
with DirectComposition. This is prototype code. It is not meant to be merged.

## Build and run

1. Build the engine on this branch as `host_debug_unopt`.
2. Extract the
   [`Microsoft.Web.WebView2`](https://www.nuget.org/packages/Microsoft.Web.WebView2)
   NuGet package. Version 1.0.4443.33 was used.
3. In PowerShell 7:

```powershell
$env:WEBVIEW2_SDK = 'path\to\the\extracted\package'
scripts/build.ps1 input
scripts/run.ps1 input
```

## Demos

| Demo | Shows | Script |
|---|---|---|
| `input` | WebView2 with mouse input, focus, a Flutter dialog, resizing and two web views | `input.ps1` |
| `sync` | WebView2 between two Flutter layers in a scrolling list | `sync.ps1`, `perf.ps1`, `webview.ps1` |
| `resize` | One Flutter layer, for flashes while resizing | `resize.ps1` |
| `cost` | Latency and GPU memory, in a window or full screen | `cost.ps1`, `fullscreen.ps1` |
| `mutators` | Clips, transforms and opacity next to the same Flutter widgets | `capture.ps1`, then `mutators.ps1` |

Pass the executable that `build.ps1` prints as `-Exe`. For example:

```powershell
$exe = "$PWD/build/demos/sync/platform_views_demo.exe"
scripts/sync.ps1 -Exe $exe -Out "$PWD/build/sync.png" -Switches enable-direct-composition
scripts/sync.ps1 -Exe $exe -Out "$PWD/build/sync.png" -Switches 'enable-direct-composition,direct-composition-content=swapchain' -Load 30
```

`cost.ps1 -FullScreen` measures full-screen latency. `fullscreen.ps1` counts
which full-screen frames Windows shows directly and which DWM composes.
`fullscreen_control.ps1` does the same for a small app without Flutter.
If both counts are zero, the display is probably off.

The scripts put the demo's window on top and capture the screen, so leave the
computer alone and run them one at a time. `input.ps1` briefly moves the cursor.

`windows/runner/webview_platform_view.cpp` is the plugin side: it fills the
visual that Flutter provides, forwards mouse input and reports focus changes.
