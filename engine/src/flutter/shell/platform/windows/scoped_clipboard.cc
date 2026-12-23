// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/scoped_clipboard.h"

#include <cstring>

#include "flutter/fml/logging.h"

namespace flutter {

namespace {
constexpr int kErrorSuccess = 0;
}  // namespace

ScopedGlobalMemory::ScopedGlobalMemory(unsigned int flags, size_t bytes) {
  memory_ = ::GlobalAlloc(flags, bytes);
  if (!memory_) {
    DWORD error = ::GetLastError();
    FML_LOG(ERROR) << "Unable to allocate global memory: "
                   << static_cast<int>(error);
    ::SetLastError(error);
  }
}

ScopedGlobalMemory::~ScopedGlobalMemory() {
  if (memory_) {
    if (::GlobalFree(memory_) != nullptr) {
      FML_LOG(ERROR) << "Failed to free global allocation: "
                     << static_cast<int>(::GetLastError());
    }
  }
}

HGLOBAL ScopedGlobalMemory::release() {
  HGLOBAL memory = memory_;
  memory_ = nullptr;
  return memory;
}

ScopedGlobalLock::ScopedGlobalLock(HGLOBAL memory) {
  source_ = memory;
  if (memory) {
    locked_memory_ = ::GlobalLock(memory);
    if (!locked_memory_) {
      DWORD error = ::GetLastError();
      FML_LOG(ERROR) << "Unable to acquire global lock: " << error;
      ::SetLastError(error);
    }
  }
}

ScopedGlobalLock::~ScopedGlobalLock() {
  if (locked_memory_) {
    if (!::GlobalUnlock(source_)) {
      DWORD error = ::GetLastError();
      if (error != NO_ERROR) {
        FML_LOG(ERROR) << "Unable to release global lock: " << error;
      }
    }
  }
}

ScopedClipboard::ScopedClipboard() = default;

ScopedClipboard::~ScopedClipboard() {
  if (opened_) {
    ::CloseClipboard();
  }
}

int ScopedClipboard::Open(HWND window) {
  opened_ = ::OpenClipboard(window);

  if (!opened_) {
    return ::GetLastError();
  }

  return kErrorSuccess;
}

bool ScopedClipboard::HasString() {
  // Allow either plain text format, since getting data will auto-interpolate.
  return ::IsClipboardFormatAvailable(CF_UNICODETEXT) ||
         ::IsClipboardFormatAvailable(CF_TEXT);
}

std::variant<std::wstring, int> ScopedClipboard::GetString() {
  FML_DCHECK(opened_) << "Called GetString when clipboard is closed";

  HANDLE data = ::GetClipboardData(CF_UNICODETEXT);
  if (data == nullptr) {
    return static_cast<int>(::GetLastError());
  }
  ScopedGlobalLock locked_data(data);

  if (!locked_data.get()) {
    return static_cast<int>(::GetLastError());
  }
  return static_cast<wchar_t*>(locked_data.get());
}

int ScopedClipboard::SetString(const std::wstring string) {
  FML_DCHECK(opened_) << "Called SetString when clipboard is closed";
  if (!::EmptyClipboard()) {
    return ::GetLastError();
  }
  size_t null_terminated_byte_count =
      sizeof(decltype(string)::traits_type::char_type) * (string.size() + 1);
  ScopedGlobalMemory destination_memory(GMEM_MOVEABLE,
                                        null_terminated_byte_count);
  if (!destination_memory.get()) {
    return ::GetLastError();
  }
  {
    ScopedGlobalLock locked_memory(destination_memory.get());
    if (!locked_memory.get()) {
      return ::GetLastError();
    }
    memcpy(locked_memory.get(), string.c_str(), null_terminated_byte_count);
  }
  if (!::SetClipboardData(CF_UNICODETEXT, destination_memory.get())) {
    return ::GetLastError();
  }
  // The clipboard now owns the global memory.
  destination_memory.release();
  return kErrorSuccess;
}

}  // namespace flutter
