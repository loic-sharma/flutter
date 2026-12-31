#include "flutter_window.h"

#include "webview_platform_view.h"

bool FlutterWindow::OnCreate() {
  if (!Win32Window::OnCreate()) return false;
  RECT frame = GetClientArea();
  FlutterDesktopEngineProperties properties = {};
  properties.assets_path = L"data\\flutter_assets";
  properties.icu_data_path = L"data\\icudtl.dat";
  properties.aot_library_path = L"data\\app.so";
  // For testing the fallback.
  if (::GetEnvironmentVariableW(L"DEMO_UNMERGED", nullptr, 0) > 0)
    properties.ui_thread_policy = RunOnSeparateThread;
  FlutterDesktopEngineRef engine = FlutterDesktopEngineCreate(&properties);
  if (!engine) return false;
  RegisterWebView(engine, &controller_);
  controller_ = FlutterDesktopViewControllerCreate(
      frame.right - frame.left, frame.bottom - frame.top, engine);
  if (!controller_) return false;
  SetChildContent(FlutterDesktopViewGetHWND(
      FlutterDesktopViewControllerGetView(controller_)));
  FlutterDesktopEngineSetNextFrameCallback(
      engine, [](void* data) { static_cast<FlutterWindow*>(data)->Show(); },
      this);
  FlutterDesktopViewControllerForceRedraw(controller_);
  return true;
}

void FlutterWindow::OnDestroy() {
  if (controller_) {
    FlutterDesktopViewControllerRef controller = controller_;
    controller_ = nullptr;
    FlutterDesktopViewControllerDestroy(controller);
  }
  Win32Window::OnDestroy();
}

LRESULT FlutterWindow::MessageHandler(HWND hwnd, UINT const message,
                                      WPARAM const wparam,
                                      LPARAM const lparam) noexcept {
  LRESULT result;
  if (controller_ && FlutterDesktopViewControllerHandleTopLevelWindowProc(
                         controller_, hwnd, message, wparam, lparam, &result))
    return result;
  return Win32Window::MessageHandler(hwnd, message, wparam, lparam);
}
