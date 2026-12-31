#ifndef RUNNER_WEBVIEW_PLATFORM_VIEW_H_
#define RUNNER_WEBVIEW_PLATFORM_VIEW_H_

#include "flutter/shell/platform/windows/flutter_windows_internal.h"

// Registers the "webview" platform view type, which shows WebView2.
void RegisterWebView(FlutterDesktopEngineRef engine,
                     FlutterDesktopViewControllerRef* controller);

#endif
