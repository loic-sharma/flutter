#ifndef RUNNER_FLUTTER_WINDOW_H_
#define RUNNER_FLUTTER_WINDOW_H_

#include <flutter_windows.h>

#include "win32_window.h"

// Uses the C API, as the C++ wrapper doesn't expose the engine reference.
class FlutterWindow : public Win32Window {
 protected:
  bool OnCreate() override;
  void OnDestroy() override;
  LRESULT MessageHandler(HWND window, UINT const message, WPARAM const wparam,
                         LPARAM const lparam) noexcept override;

 private:
  FlutterDesktopViewControllerRef controller_ = nullptr;
};

#endif
