// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLUGIN_HOST_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLUGIN_HOST_H_

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "flutter/fml/macros.h"
#include "flutter/fml/memory/ref_ptr.h"
#include "flutter/shell/platform/common/client_wrapper/binary_messenger_impl.h"
#include "flutter/shell/platform/common/client_wrapper/include/flutter/plugin_registrar.h"
#include "flutter/shell/platform/common/incoming_message_dispatcher.h"
#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/common/public/flutter_plugin_registrar.h"
#include "flutter/shell/platform/embedder/embedder.h"

namespace flutter {
namespace windows_embedder {
class Engine;
}  // namespace windows_embedder
}  // namespace flutter

// Opaque C API backing struct for FlutterDesktopPluginRegistrarRef.
struct FlutterDesktopPluginRegistrar {
  flutter::windows_embedder::Engine* engine = nullptr;
};

namespace flutter {
namespace windows_embedder {

// Reference-counted, thread-safe messenger handle backing
// FlutterDesktopMessengerRef. Invalidated on engine shutdown via
// SetEngine(nullptr).
class FlutterDesktopMessenger {
 public:
  FlutterDesktopMessenger() = default;

  FlutterDesktopMessengerRef ToRef() {
    return reinterpret_cast<FlutterDesktopMessengerRef>(this);
  }

  static FlutterDesktopMessenger* FromRef(FlutterDesktopMessengerRef ref) {
    return reinterpret_cast<FlutterDesktopMessenger*>(ref);
  }

  Engine* GetEngine() const { return engine_; }

  void SetEngine(Engine* engine) {
    std::scoped_lock lock(mutex_);
    engine_ = engine;
  }

  FlutterDesktopMessenger* AddRef() {
    ref_count_.fetch_add(1);
    return this;
  }

  void Release() {
    int32_t old_count = ref_count_.fetch_sub(1);
    if (old_count <= 1) {
      delete this;
    }
  }

  std::mutex& GetMutex() { return mutex_; }

 private:
  Engine* engine_ = nullptr;
  std::mutex mutex_;
  std::atomic<int32_t> ref_count_ = 0;

  FML_DISALLOW_COPY_AND_ASSIGN(FlutterDesktopMessenger);
};

// Base interface for internal embedder plugins managed uniformly by PluginHost.
class InternalPlugin {
 public:
  virtual ~InternalPlugin() = default;
};

// Owns messenger, incoming message dispatcher, plugin registrar handles,
// deterministic registrar destruction callbacks, and internal plugins.
class PluginHost {
 public:
  explicit PluginHost(Engine* engine);
  ~PluginHost();

  // Initializes the internal PluginRegistrar once Engine owns this PluginHost.
  void InitializeInternalRegistrar();

  FlutterDesktopMessengerRef messenger() const { return messenger_->ToRef(); }
  BinaryMessenger* messenger_wrapper() const {
    return messenger_wrapper_.get();
  }
  IncomingMessageDispatcher* message_dispatcher() const {
    return message_dispatcher_.get();
  }
  FlutterDesktopPluginRegistrarRef GetRegistrar() const {
    return plugin_registrar_.get();
  }
  BinaryMessenger* internal_messenger() const {
    return internal_plugin_registrar_->messenger();
  }

  void AddDestructionCallback(FlutterDesktopOnPluginRegistrarDestroyed callback,
                              FlutterDesktopPluginRegistrarRef registrar);

  // Fires registered destruction callbacks in deterministic registration order
  // while messenger_ is still available. Safe to call multiple times.
  void InvokeDestructionCallbacks();

  // Marks messenger_ unavailable (GetEngine() == nullptr) under lock.
  void InvalidateMessenger();

  // Dispatches an incoming engine platform message to registered handlers.
  void HandlePlatformMessage(const FlutterPlatformMessage* engine_message);

  template <typename T>
  T* AddInternalPlugin(std::unique_ptr<T> plugin) {
    T* raw = plugin.get();
    internal_plugins_.push_back(std::move(plugin));
    return raw;
  }

  template <typename T>
  T* ReplaceInternalPlugin(InternalPlugin* existing,
                           std::unique_ptr<T> plugin) {
    T* raw = plugin.get();
    if (existing != nullptr) {
      for (auto& entry : internal_plugins_) {
        if (entry.get() == existing) {
          entry = std::move(plugin);
          return raw;
        }
      }
    }
    internal_plugins_.push_back(std::move(plugin));
    return raw;
  }

  void ClearInternalPlugins() { internal_plugins_.clear(); }

 private:
  fml::RefPtr<FlutterDesktopMessenger> messenger_;
  std::unique_ptr<FlutterDesktopPluginRegistrar> plugin_registrar_;
  std::unique_ptr<BinaryMessengerImpl> messenger_wrapper_;
  std::unique_ptr<IncomingMessageDispatcher> message_dispatcher_;
  std::unique_ptr<PluginRegistrar> internal_plugin_registrar_;

  std::vector<std::pair<FlutterDesktopOnPluginRegistrarDestroyed,
                        FlutterDesktopPluginRegistrarRef>>
      destruction_callbacks_;
  std::vector<std::unique_ptr<InternalPlugin>> internal_plugins_;

  FML_DISALLOW_COPY_AND_ASSIGN(PluginHost);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_PLUGIN_HOST_H_
