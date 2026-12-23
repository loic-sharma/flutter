// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/lifecycle_manager.h"

#include <TlHelp32.h>
#include <WinUser.h>
#include <tchar.h>

#include <cstring>
#include <utility>

#include "flutter/fml/logging.h"

namespace flutter {
namespace windows_embedder {

namespace {

class ThreadSnapshot {
 public:
  ThreadSnapshot() {
    thread_snapshot_ = ::CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  }
  ~ThreadSnapshot() {
    if (thread_snapshot_ != INVALID_HANDLE_VALUE) {
      ::CloseHandle(thread_snapshot_);
    }
  }

  std::optional<THREADENTRY32> GetFirstThread() {
    if (thread_snapshot_ == INVALID_HANDLE_VALUE) {
      FML_LOG(ERROR) << "Failed to get thread snapshot";
      return std::nullopt;
    }
    THREADENTRY32 thread{};
    thread.dwSize = sizeof(thread);
    if (!::Thread32First(thread_snapshot_, &thread)) {
      const DWORD error_num = ::GetLastError();
      char msg[256] = {};
      ::FormatMessageA(
          FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
          error_num, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), msg,
          sizeof(msg), nullptr);
      FML_LOG(ERROR) << "Failed to get thread(" << error_num << "): " << msg;
      return std::nullopt;
    }
    return thread;
  }

  bool GetNextThread(THREADENTRY32& thread) {
    if (thread_snapshot_ == INVALID_HANDLE_VALUE) {
      return false;
    }
    return ::Thread32Next(thread_snapshot_, &thread) != FALSE;
  }

 private:
  HANDLE thread_snapshot_ = INVALID_HANDLE_VALUE;
};

int64_t NumWindowsForThread(const THREADENTRY32& thread) {
  int64_t num_windows = 0;
  ::EnumThreadWindows(
      thread.th32ThreadID,
      [](HWND hwnd, LPARAM lparam) -> BOOL {
        auto* windows_ptr = reinterpret_cast<int64_t*>(lparam);
        if (::GetParent(hwnd) == nullptr) {
          (*windows_ptr)++;
        }
        return *windows_ptr <= 1 ? TRUE : FALSE;
      },
      reinterpret_cast<LPARAM>(&num_windows));
  return num_windows;
}

}  // namespace

LifecycleManager::LifecycleManager(LifecycleDelegate* delegate)
    : delegate_(delegate), alive_(std::make_shared<std::atomic<bool>>(true)) {}

LifecycleManager::~LifecycleManager() {
  alive_->store(false);
}

void LifecycleManager::Quit(std::optional<HWND> hwnd,
                            std::optional<WPARAM> wparam,
                            std::optional<LPARAM> lparam,
                            UINT exit_code) {
  if (!hwnd.has_value()) {
    ::PostQuitMessage(static_cast<int>(exit_code));
  } else {
    FML_CHECK(wparam.has_value() && lparam.has_value());
    sent_close_messages_[std::make_tuple(*hwnd, *wparam, *lparam)]++;
    DispatchMessage(*hwnd, WM_CLOSE, *wparam, *lparam);
  }
}

void LifecycleManager::DispatchMessage(HWND hwnd,
                                       UINT message,
                                       WPARAM wparam,
                                       LPARAM lparam) {
  ::PostMessage(hwnd, message, wparam, lparam);
}

bool LifecycleManager::HandleCloseMessage(HWND hwnd,
                                          WPARAM wparam,
                                          LPARAM lparam) {
  if (!process_exit_) {
    return false;
  }
  auto key = std::make_tuple(hwnd, wparam, lparam);
  auto itr = sent_close_messages_.find(key);
  if (itr != sent_close_messages_.end()) {
    if (itr->second == 1) {
      sent_close_messages_.erase(itr);
    } else {
      sent_close_messages_[key]--;
    }
    return false;
  }
  if (IsLastWindowOfProcess()) {
    if (delegate_) {
      delegate_->RequestApplicationQuit(hwnd, wparam, lparam,
                                        AppExitType::cancelable);
    }
    return true;
  }
  return false;
}

bool LifecycleManager::WindowProc(HWND hwnd,
                                  UINT msg,
                                  WPARAM wpar,
                                  LPARAM lpar,
                                  LRESULT* result) {
  switch (msg) {
    case WM_CLOSE:
      return HandleCloseMessage(hwnd, wpar, lpar);

    case WM_DWMCOMPOSITIONCHANGED:
      if (delegate_) {
        delegate_->OnDwmCompositionChanged();
      }
      break;

    case WM_SIZE:
      if (wpar == SIZE_MAXIMIZED || wpar == SIZE_RESTORED) {
        OnWindowStateEvent(hwnd, WindowStateEvent::kShow);
      } else if (wpar == SIZE_MINIMIZED) {
        OnWindowStateEvent(hwnd, WindowStateEvent::kHide);
      }
      break;

    case WM_SHOWWINDOW:
      if (!wpar) {
        OnWindowStateEvent(hwnd, WindowStateEvent::kHide);
      } else {
        OnWindowStateEvent(hwnd, WindowStateEvent::kShow);
      }
      break;

    case WM_DESTROY:
      OnWindowStateEvent(hwnd, WindowStateEvent::kHide);
      break;
  }
  return false;
}

bool LifecycleManager::IsLastWindowOfProcess() {
  const DWORD pid = ::GetCurrentProcessId();
  ThreadSnapshot thread_snapshot;
  std::optional<THREADENTRY32> first_thread = thread_snapshot.GetFirstThread();
  if (!first_thread.has_value()) {
    FML_LOG(ERROR) << "No first thread found";
    return true;
  }

  int64_t num_windows = 0;
  THREADENTRY32 thread = *first_thread;
  do {
    if (thread.th32OwnerProcessID == pid) {
      num_windows += NumWindowsForThread(thread);
      if (num_windows > 1) {
        return false;
      }
    }
  } while (thread_snapshot.GetNextThread(thread));

  return num_windows <= 1;
}

void LifecycleManager::BeginProcessingLifecycle() {
  process_lifecycle_ = true;
}

void LifecycleManager::BeginProcessingExit() {
  process_exit_ = true;
}

void LifecycleManager::SetLifecycleState(AppLifecycleState state) {
  if (state_ == state) {
    return;
  }
  state_ = state;
  if (delegate_ && process_lifecycle_) {
    const char* state_name = AppLifecycleStateToString(state);
    delegate_->SendLifecycleMessage(state_name, std::strlen(state_name));
  }
}

void LifecycleManager::UpdateState() {
  AppLifecycleState new_state = AppLifecycleState::kResumed;
  if (visible_windows_.empty()) {
    new_state = AppLifecycleState::kHidden;
  } else if (focused_windows_.empty()) {
    new_state = AppLifecycleState::kInactive;
  }
  SetLifecycleState(new_state);
}

void LifecycleManager::OnWindowStateEvent(HWND hwnd, WindowStateEvent event) {
  if (!update_state_scheduled_ && delegate_) {
    update_state_scheduled_ = true;
    auto alive = alive_;
    delegate_->PostPlatformTask([this, alive]() {
      if (!alive->load()) {
        return;
      }
      update_state_scheduled_ = false;
      UpdateState();
    });
  }

  switch (event) {
    case WindowStateEvent::kShow:
      visible_windows_.insert(hwnd);
      break;
    case WindowStateEvent::kHide:
      visible_windows_.erase(hwnd);
      focused_windows_.erase(hwnd);
      break;
    case WindowStateEvent::kFocus:
      focused_windows_.insert(hwnd);
      break;
    case WindowStateEvent::kUnfocus:
      focused_windows_.erase(hwnd);
      break;
  }
}

std::optional<LRESULT> LifecycleManager::ExternalWindowMessage(HWND hwnd,
                                                               UINT message,
                                                               WPARAM wparam,
                                                               LPARAM lparam) {
  std::optional<WindowStateEvent> event = std::nullopt;

  switch (message) {
    case WM_SHOWWINDOW:
      event = wparam ? WindowStateEvent::kShow : WindowStateEvent::kHide;
      break;
    case WM_SIZE:
      switch (wparam) {
        case SIZE_MINIMIZED:
          event = WindowStateEvent::kHide;
          break;
        case SIZE_RESTORED:
        case SIZE_MAXIMIZED:
          event = WindowStateEvent::kShow;
          break;
      }
      break;
    case WM_SETFOCUS:
      event = WindowStateEvent::kFocus;
      break;
    case WM_KILLFOCUS:
      event = WindowStateEvent::kUnfocus;
      break;
    case WM_DESTROY:
      event = WindowStateEvent::kHide;
      break;
    case WM_CLOSE:
      if (HandleCloseMessage(hwnd, wparam, lparam)) {
        return 0;
      }
      break;
  }

  if (event.has_value()) {
    OnWindowStateEvent(hwnd, *event);
  }

  return std::nullopt;
}

}  // namespace windows_embedder
}  // namespace flutter
