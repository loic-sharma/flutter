// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/platform/event_watcher.h"

#include <utility>

namespace flutter {
namespace windows_embedder {

EventWatcher::EventWatcher(std::function<void()> callback)
    : callback_(std::move(callback)) {
  handle_ = ::CreateEvent(nullptr, TRUE, FALSE, nullptr);
  if (handle_ != nullptr) {
    ::RegisterWaitForSingleObject(&handle_for_wait_, handle_, &CallbackForWait,
                                  reinterpret_cast<void*>(this), INFINITE,
                                  WT_EXECUTEONLYONCE | WT_EXECUTEINWAITTHREAD);
  }
}

EventWatcher::~EventWatcher() {
  if (handle_for_wait_ != nullptr) {
    ::UnregisterWaitEx(handle_for_wait_, INVALID_HANDLE_VALUE);
    handle_for_wait_ = nullptr;
  }
  if (handle_ != nullptr) {
    ::CloseHandle(handle_);
    handle_ = nullptr;
  }
}

HANDLE EventWatcher::GetHandle() {
  return handle_;
}

// static
VOID CALLBACK EventWatcher::CallbackForWait(PVOID context, BOOLEAN) {
  EventWatcher* self = reinterpret_cast<EventWatcher*>(context);
  ::ResetEvent(self->handle_);
  if (self->callback_) {
    self->callback_();
  }
}

}  // namespace windows_embedder
}  // namespace flutter
