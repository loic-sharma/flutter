// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/services/platform_handler.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <optional>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/macros.h"
#include "flutter/fml/platform/win/wstring_conversion.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/method_result_functions.h"
#include "flutter/shell/platform/common/json_method_codec.h"

namespace flutter {
namespace windows_embedder {

namespace {

constexpr char kChannelName[] = "flutter/platform";

constexpr char kGetClipboardDataMethod[] = "Clipboard.getData";
constexpr char kHasStringsClipboardMethod[] = "Clipboard.hasStrings";
constexpr char kSetClipboardDataMethod[] = "Clipboard.setData";
constexpr char kExitApplicationMethod[] = "System.exitApplication";
constexpr char kRequestAppExitMethod[] = "System.requestAppExit";
constexpr char kInitializationCompleteMethod[] =
    "System.initializationComplete";
constexpr char kPlaySoundMethod[] = "SystemSound.play";

constexpr char kExitCodeKey[] = "exitCode";
constexpr char kExitTypeKey[] = "type";
constexpr char kExitResponseKey[] = "response";
constexpr char kExitResponseCancel[] = "cancel";
constexpr char kExitResponseExit[] = "exit";

constexpr char kTextPlainFormat[] = "text/plain";
constexpr char kTextKey[] = "text";
constexpr char kUnknownClipboardFormatMessage[] = "Unknown clipboard format";

constexpr char kValueKey[] = "value";
constexpr int kAccessDeniedErrorCode = 5;
constexpr int kErrorSuccess = 0;

constexpr char kExitRequestError[] = "ExitApplication error";
constexpr char kInvalidExitRequestMessage[] =
    "Invalid application exit request";

constexpr wchar_t kWindowClassName[] = L"FlutterPlatformHandler";

std::mutex& WindowClassMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

size_t& WindowClassRefCount() {
  static size_t count = 0;
  return count;
}

// A scoped wrapper for GlobalAlloc/GlobalFree.
class ScopedGlobalMemory {
 public:
  ScopedGlobalMemory(unsigned int flags, size_t bytes) {
    memory_ = ::GlobalAlloc(flags, bytes);
    if (!memory_) {
      FML_LOG(ERROR) << "Unable to allocate global memory: "
                     << static_cast<int>(::GetLastError());
    }
  }

  ~ScopedGlobalMemory() {
    if (memory_) {
      if (::GlobalFree(memory_) != nullptr) {
        FML_LOG(ERROR) << "Failed to free global allocation: "
                       << static_cast<int>(::GetLastError());
      }
    }
  }

  HGLOBAL get() { return memory_; }

  HGLOBAL release() {
    HGLOBAL memory = memory_;
    memory_ = nullptr;
    return memory;
  }

 private:
  HGLOBAL memory_ = nullptr;

  FML_DISALLOW_COPY_AND_ASSIGN(ScopedGlobalMemory);
};

// A scoped wrapper for GlobalLock/GlobalUnlock.
class ScopedGlobalLock {
 public:
  explicit ScopedGlobalLock(HGLOBAL memory) : source_(memory) {
    if (memory) {
      locked_memory_ = ::GlobalLock(memory);
      if (!locked_memory_) {
        FML_LOG(ERROR) << "Unable to acquire global lock: " << ::GetLastError();
      }
    }
  }

  ~ScopedGlobalLock() {
    if (locked_memory_) {
      if (!::GlobalUnlock(source_)) {
        DWORD error = ::GetLastError();
        if (error != NO_ERROR) {
          FML_LOG(ERROR) << "Unable to release global lock: " << error;
        }
      }
    }
  }

  void* get() { return locked_memory_; }

 private:
  HGLOBAL source_ = nullptr;
  void* locked_memory_ = nullptr;

  FML_DISALLOW_COPY_AND_ASSIGN(ScopedGlobalLock);
};

// A Clipboard wrapper that automatically closes the clipboard when it goes out
// of scope.
class ScopedClipboard : public ScopedClipboardInterface {
 public:
  ScopedClipboard() = default;
  ~ScopedClipboard() override;

  int Open(HWND window) override;
  bool HasString() override;
  std::variant<std::wstring, int> GetString() override;
  int SetString(const std::wstring string) override;

 private:
  bool opened_ = false;

  FML_DISALLOW_COPY_AND_ASSIGN(ScopedClipboard);
};

ScopedClipboard::~ScopedClipboard() {
  if (opened_) {
    ::CloseClipboard();
  }
}

int ScopedClipboard::Open(HWND window) {
  opened_ = ::OpenClipboard(window) != FALSE;
  if (!opened_) {
    return static_cast<int>(::GetLastError());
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
  return std::wstring(static_cast<wchar_t*>(locked_data.get()));
}

int ScopedClipboard::SetString(const std::wstring string) {
  FML_DCHECK(opened_) << "Called SetString when clipboard is closed";
  if (!::EmptyClipboard()) {
    return static_cast<int>(::GetLastError());
  }
  const size_t null_terminated_byte_count =
      sizeof(decltype(string)::traits_type::char_type) * (string.size() + 1);
  ScopedGlobalMemory destination_memory(GMEM_MOVEABLE,
                                        null_terminated_byte_count);
  {
    ScopedGlobalLock locked_memory(destination_memory.get());
    if (!locked_memory.get()) {
      return static_cast<int>(::GetLastError());
    }
    std::memcpy(locked_memory.get(), string.c_str(),
                null_terminated_byte_count);
  }
  // Unlock before passing the HGLOBAL to SetClipboardData.
  if (!::SetClipboardData(CF_UNICODETEXT, destination_memory.get())) {
    return static_cast<int>(::GetLastError());
  }
  // The clipboard now owns the global memory.
  destination_memory.release();
  return kErrorSuccess;
}

AppExitType StringToAppExitType(const std::string& string) {
  if (string.compare(PlatformHandler::kExitTypeRequired) == 0) {
    return AppExitType::required;
  } else if (string.compare(PlatformHandler::kExitTypeCancelable) == 0) {
    return AppExitType::cancelable;
  }
  FML_LOG(ERROR) << string << " is not recognized as a valid exit type.";
  return AppExitType::required;
}

// Indicates whether an exit request may be canceled by the framework.
// These values must be kept in sync with AppExitType in platform_handler.h.
constexpr const char* kExitTypeNames[] = {PlatformHandler::kExitTypeRequired,
                                          PlatformHandler::kExitTypeCancelable};

}  // namespace

PlatformHandler::PlatformHandler(
    BinaryMessenger* messenger,
    QuitApplicationCallback on_quit,
    std::optional<std::function<std::unique_ptr<ScopedClipboardInterface>()>>
        scoped_clipboard_provider)
    : channel_(std::make_unique<MethodChannel<rapidjson::Document>>(
          messenger,
          kChannelName,
          &JsonMethodCodec::GetInstance())),
      on_quit_(std::move(on_quit)),
      alive_(std::make_shared<std::atomic<bool>>(true)) {
  channel_->SetMethodCallHandler(
      [this](const MethodCall<rapidjson::Document>& call,
             std::unique_ptr<MethodResult<rapidjson::Document>> result) {
        HandleMethodCall(call, std::move(result));
      });
  if (scoped_clipboard_provider.has_value()) {
    scoped_clipboard_provider_ = scoped_clipboard_provider.value();
  } else {
    scoped_clipboard_provider_ = []() {
      return std::make_unique<ScopedClipboard>();
    };
  }

  class_instance_ = ::GetModuleHandle(nullptr);
  {
    std::lock_guard<std::mutex> lock(WindowClassMutex());
    if (WindowClassRefCount() == 0) {
      WNDCLASSW window_class{};
      window_class.hCursor = nullptr;
      window_class.lpszClassName = kWindowClassName;
      window_class.style = 0;
      window_class.cbClsExtra = 0;
      window_class.cbWndExtra = 0;
      window_class.hInstance = class_instance_;
      window_class.hIcon = nullptr;
      window_class.hbrBackground = nullptr;
      window_class.lpszMenuName = nullptr;
      window_class.lpfnWndProc = WndProc;
      if (!::RegisterClassW(&window_class) &&
          ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        FML_LOG(ERROR) << "Failed to register PlatformHandler window class: "
                       << ::GetLastError();
      } else {
        ::SetLastError(ERROR_SUCCESS);
      }
    }
    ++WindowClassRefCount();
    class_registered_ = true;
  }

  window_handle_ =
      ::CreateWindowExW(0, kWindowClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                        nullptr, class_instance_, nullptr);

  if (window_handle_) {
    ::SetWindowLongPtr(window_handle_, GWLP_USERDATA,
                       reinterpret_cast<LONG_PTR>(this));
  } else {
    const DWORD error = ::GetLastError();
    LPWSTR message = nullptr;
    ::FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER |
                         FORMAT_MESSAGE_FROM_SYSTEM |
                         FORMAT_MESSAGE_IGNORE_INSERTS,
                     nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                     reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    if (message) {
      ::OutputDebugStringW(message);
      ::LocalFree(message);
    }
  }
}

PlatformHandler::~PlatformHandler() {
  alive_->store(false);
  if (window_handle_) {
    ::DestroyWindow(window_handle_);
    window_handle_ = nullptr;
  }
  if (class_registered_) {
    class_registered_ = false;
    std::lock_guard<std::mutex> lock(WindowClassMutex());
    if (WindowClassRefCount() > 0) {
      --WindowClassRefCount();
      if (WindowClassRefCount() == 0) {
        if (!::UnregisterClassW(kWindowClassName, class_instance_)) {
          ::SetLastError(ERROR_SUCCESS);
        }
      }
    }
  }
}

void PlatformHandler::GetPlainText(
    std::unique_ptr<MethodResult<rapidjson::Document>> result,
    std::string_view key) {
  std::unique_ptr<ScopedClipboardInterface> clipboard =
      scoped_clipboard_provider_();

  const int open_result = clipboard->Open(window_handle_);
  if (open_result != kErrorSuccess) {
    rapidjson::Document error_code;
    error_code.SetInt(open_result);
    result->Error(kClipboardError, "Unable to open clipboard", error_code);
    return;
  }
  if (!clipboard->HasString()) {
    result->Success(rapidjson::Document());
    return;
  }
  std::variant<std::wstring, int> get_string_result = clipboard->GetString();
  if (std::holds_alternative<int>(get_string_result)) {
    rapidjson::Document error_code;
    error_code.SetInt(std::get<int>(get_string_result));
    result->Error(kClipboardError, "Unable to get clipboard data", error_code);
    return;
  }

  rapidjson::Document document;
  document.SetObject();
  rapidjson::Document::AllocatorType& allocator = document.GetAllocator();
  document.AddMember(
      rapidjson::Value(key.data(), allocator),
      rapidjson::Value(
          fml::WideStringToUtf8(std::get<std::wstring>(get_string_result)),
          allocator),
      allocator);
  result->Success(document);
}

void PlatformHandler::GetHasStrings(
    std::unique_ptr<MethodResult<rapidjson::Document>> result) {
  std::unique_ptr<ScopedClipboardInterface> clipboard =
      scoped_clipboard_provider_();

  bool has_strings = false;
  const int open_result = clipboard->Open(window_handle_);
  if (open_result != kErrorSuccess) {
    // Swallow errors of type ERROR_ACCESS_DENIED. These happen when the app is
    // not in the foreground and GetHasStrings is irrelevant.
    // See https://github.com/flutter/flutter/issues/95817.
    if (open_result != kAccessDeniedErrorCode) {
      rapidjson::Document error_code;
      error_code.SetInt(open_result);
      result->Error(kClipboardError, "Unable to open clipboard", error_code);
      return;
    }
    has_strings = false;
  } else {
    has_strings = clipboard->HasString();
  }

  rapidjson::Document document;
  document.SetObject();
  rapidjson::Document::AllocatorType& allocator = document.GetAllocator();
  document.AddMember(rapidjson::Value(kValueKey, allocator),
                     rapidjson::Value(has_strings), allocator);
  result->Success(document);
}

void PlatformHandler::SetPlainText(
    std::string_view text,
    std::unique_ptr<MethodResult<rapidjson::Document>> result) {
  std::unique_ptr<ScopedClipboardInterface> clipboard =
      scoped_clipboard_provider_();

  const int open_result = clipboard->Open(window_handle_);
  if (open_result != kErrorSuccess) {
    rapidjson::Document error_code;
    error_code.SetInt(open_result);
    result->Error(kClipboardError, "Unable to open clipboard", error_code);
    return;
  }
  std::wstring clipboard_text = fml::Utf8ToWideString(text);
  // Windows clipboard strings are null-terminated, so an embedded null
  // character causes other applications to paste only the text before it.
  std::replace(clipboard_text.begin(), clipboard_text.end(), L'\0', L'\uFFFD');
  const int set_result = clipboard->SetString(clipboard_text);
  if (set_result != kErrorSuccess) {
    rapidjson::Document error_code;
    error_code.SetInt(set_result);
    result->Error(kClipboardError, "Unable to set clipboard data", error_code);
    return;
  }
  result->Success();
}

void PlatformHandler::SystemSoundPlay(
    const std::string& sound_type,
    std::unique_ptr<MethodResult<rapidjson::Document>> result) {
  if (sound_type.compare(kSoundTypeAlert) == 0) {
    ::MessageBeep(MB_OK);
    result->Success();
  } else if (sound_type.compare(kSoundTypeClick) == 0) {
    // No-op, as there is no system sound for key presses.
    result->Success();
  } else if (sound_type.compare(kSoundTypeTick) == 0) {
    // No-op, as there is no system sound for ticks.
    result->Success();
  } else {
    result->NotImplemented();
  }
}

void PlatformHandler::SystemExitApplication(
    AppExitType exit_type,
    UINT exit_code,
    std::unique_ptr<MethodResult<rapidjson::Document>> result) {
  rapidjson::Document result_doc;
  result_doc.SetObject();
  if (exit_type == AppExitType::required) {
    QuitApplication(std::nullopt, std::nullopt, std::nullopt, exit_code);
    result_doc.GetObj().AddMember(kExitResponseKey, kExitResponseExit,
                                  result_doc.GetAllocator());
    result->Success(result_doc);
  } else {
    RequestAppExit(std::nullopt, std::nullopt, std::nullopt, exit_type,
                   exit_code);
    result_doc.GetObj().AddMember(kExitResponseKey, kExitResponseCancel,
                                  result_doc.GetAllocator());
    result->Success(result_doc);
  }
}

void PlatformHandler::RequestAppExit(std::optional<HWND> hwnd,
                                     std::optional<WPARAM> wparam,
                                     std::optional<LPARAM> lparam,
                                     AppExitType exit_type,
                                     UINT exit_code) {
  auto alive = alive_;
  auto callback = std::make_unique<MethodResultFunctions<rapidjson::Document>>(
      [this, alive, exit_code, hwnd, wparam,
       lparam](const rapidjson::Document* response) {
        if (!alive->load()) {
          return;
        }
        RequestAppExitSuccess(hwnd, wparam, lparam, response, exit_code);
      },
      nullptr, nullptr);
  auto args = std::make_unique<rapidjson::Document>();
  args->SetObject();
  args->GetObj().AddMember(
      kExitTypeKey, std::string(kExitTypeNames[static_cast<int>(exit_type)]),
      args->GetAllocator());
  channel_->InvokeMethod(kRequestAppExitMethod, std::move(args),
                         std::move(callback));
}

void PlatformHandler::RequestAppExitSuccess(std::optional<HWND> hwnd,
                                            std::optional<WPARAM> wparam,
                                            std::optional<LPARAM> lparam,
                                            const rapidjson::Document* result,
                                            UINT exit_code) {
  if (!result || !result->IsObject()) {
    FML_LOG(ERROR) << "Application request response did not contain a valid "
                      "response value";
    return;
  }
  rapidjson::Value::ConstMemberIterator itr =
      result->FindMember(kExitResponseKey);
  if (itr == result->MemberEnd() || !itr->value.IsString()) {
    FML_LOG(ERROR) << "Application request response did not contain a valid "
                      "response value";
    return;
  }
  const std::string& exit_type = itr->value.GetString();

  if (exit_type.compare(kExitResponseExit) == 0) {
    QuitApplication(hwnd, wparam, lparam, exit_code);
  }
}

void PlatformHandler::QuitApplication(std::optional<HWND> hwnd,
                                      std::optional<WPARAM> wparam,
                                      std::optional<LPARAM> lparam,
                                      UINT exit_code) {
  if (on_quit_) {
    on_quit_(hwnd, wparam, lparam, exit_code);
  }
}

void PlatformHandler::HandleMethodCall(
    const MethodCall<rapidjson::Document>& method_call,
    std::unique_ptr<MethodResult<rapidjson::Document>> result) {
  const std::string& method = method_call.method_name();
  if (method.compare(kExitApplicationMethod) == 0) {
    if (!method_call.arguments() || !method_call.arguments()->IsObject()) {
      result->Error(kExitRequestError, kInvalidExitRequestMessage);
      return;
    }
    const rapidjson::Value& arguments = *method_call.arguments();

    rapidjson::Value::ConstMemberIterator itr =
        arguments.FindMember(kExitTypeKey);
    if (itr == arguments.MemberEnd() || !itr->value.IsString()) {
      result->Error(kExitRequestError, kInvalidExitRequestMessage);
      return;
    }
    const std::string& exit_type = itr->value.GetString();

    itr = arguments.FindMember(kExitCodeKey);
    if (itr == arguments.MemberEnd() || !itr->value.IsInt()) {
      result->Error(kExitRequestError, kInvalidExitRequestMessage);
      return;
    }
    const UINT exit_code = static_cast<UINT>(arguments[kExitCodeKey].GetInt());

    SystemExitApplication(StringToAppExitType(exit_type), exit_code,
                          std::move(result));
  } else if (method.compare(kGetClipboardDataMethod) == 0) {
    if (!method_call.arguments() || !method_call.arguments()->IsString()) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    const rapidjson::Value& format = *method_call.arguments();

    if (std::strcmp(format.GetString(), kTextPlainFormat) != 0) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    GetPlainText(std::move(result), kTextKey);
  } else if (method.compare(kHasStringsClipboardMethod) == 0) {
    if (!method_call.arguments() || !method_call.arguments()->IsString()) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    const rapidjson::Value& format = *method_call.arguments();

    if (std::strcmp(format.GetString(), kTextPlainFormat) != 0) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    GetHasStrings(std::move(result));
  } else if (method.compare(kSetClipboardDataMethod) == 0) {
    if (!method_call.arguments() || !method_call.arguments()->IsObject()) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    const rapidjson::Value& document = *method_call.arguments();
    rapidjson::Value::ConstMemberIterator itr = document.FindMember(kTextKey);
    if (itr == document.MemberEnd() || !itr->value.IsString()) {
      result->Error(kClipboardError, kUnknownClipboardFormatMessage);
      return;
    }
    SetPlainText(
        std::string_view(itr->value.GetString(), itr->value.GetStringLength()),
        std::move(result));
  } else if (method.compare(kPlaySoundMethod) == 0) {
    if (!method_call.arguments() || !method_call.arguments()->IsString()) {
      result->NotImplemented();
      return;
    }
    const rapidjson::Value& sound_type = *method_call.arguments();
    SystemSoundPlay(sound_type.GetString(), std::move(result));
  } else if (method.compare(kInitializationCompleteMethod) == 0) {
    // Deprecated but should not cause an error.
    result->Success();
  } else {
    result->NotImplemented();
  }
}

// static
LRESULT PlatformHandler::WndProc(HWND const window,
                                 UINT const message,
                                 WPARAM const wparam,
                                 LPARAM const lparam) noexcept {
  return ::DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace windows_embedder
}  // namespace flutter
