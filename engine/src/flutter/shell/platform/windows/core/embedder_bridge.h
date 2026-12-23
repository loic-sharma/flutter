// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_EMBEDDER_BRIDGE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_EMBEDDER_BRIDGE_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/shell/platform/common/public/flutter_messenger.h"
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/core/project_bundle.h"

namespace flutter {
namespace windows_embedder {

// Encapsulates the embedder.h C proc-table, FlutterEngine handle, AOT data,
// and renderer/compositor/project-args assembly.
class EmbedderBridge {
 public:
  struct Callbacks {
    std::function<void(const FlutterPlatformMessage*)> on_platform_message;
    std::function<void(intptr_t baton)> on_vsync;
    std::function<void()> on_pre_engine_restart;
    std::function<void()> on_root_isolate_create;
    std::function<void(std::string channel, bool listening)> on_channel_update;
    std::function<void(const FlutterViewFocusChangeRequest*)>
        on_view_focus_change_request;
    std::function<void(const FlutterSemanticsUpdate2*)> on_semantics_update;

    std::function<bool(const FlutterBackingStoreConfig*, FlutterBackingStore*)>
        create_backing_store;
    std::function<bool(const FlutterBackingStore*)> collect_backing_store;
    std::function<bool(const FlutterPresentViewInfo*)> present_view;

    std::function<bool()> gl_make_current;
    std::function<bool()> gl_clear_current;
    std::function<bool()> gl_make_resource_current;
    std::function<void*(const char*)> gl_proc_resolver;
    std::function<bool(int64_t, size_t, size_t, FlutterOpenGLTexture*)>
        gl_populate_texture;
  };

  EmbedderBridge();
  ~EmbedderBridge();

  bool running() const { return engine_ != nullptr; }
  FLUTTER_API_SYMBOL(FlutterEngine) engine() const { return engine_; }

  FlutterEngineProcTable& proc_table() { return embedder_api_; }
  const FlutterEngineProcTable& proc_table() const { return embedder_api_; }

  bool RunsAOTCompiledDartCode() const;
  uint64_t GetEngineCurrentTime() const;

  bool Run(const ProjectBundle& project,
           int64_t engine_id,
           const std::string& executable_name,
           const std::vector<std::string>& switches,
           const std::string& entrypoint,
           PlatformTaskRunner* task_runner,
           bool use_opengl,
           Callbacks callbacks);

  bool Shutdown();

  bool RunTask(const FlutterTask* task);
  void ReloadSystemFonts();
  void ScheduleFrame();
  void SetNextFrameCallback(VoidCallback callback, void* user_data);
  bool SendPlatformMessage(const char* channel,
                           const uint8_t* message,
                           size_t message_size,
                           FlutterDesktopBinaryReply reply,
                           void* user_data);
  void SendPlatformMessageResponse(
      const FlutterDesktopMessageResponseHandle* handle,
      const uint8_t* data,
      size_t data_length);
  void UpdateLocales(const std::vector<const FlutterLocale*>& locales);
  void NotifyDisplayUpdate(const std::vector<FlutterEngineDisplay>& displays);
  void SendWindowMetricsEvent(const FlutterWindowMetricsEvent& event);
  void SendPointerEvent(const FlutterPointerEvent& event);
  void SendKeyEvent(const FlutterKeyEvent& event,
                    FlutterKeyEventCallback callback,
                    void* user_data);
  void SendViewFocusEvent(const FlutterViewFocusEvent& event);
  bool SendSemanticsAction(const FlutterSendSemanticsActionInfo& info);
  void UpdateSemanticsEnabled(bool enabled);
  void UpdateAccessibilityFeatures(FlutterAccessibilityFeature features);
  bool RegisterExternalTexture(int64_t texture_id);
  bool UnregisterExternalTexture(int64_t texture_id);
  bool MarkExternalTextureFrameAvailable(int64_t texture_id);
  bool PostRenderThreadTask(fml::closure callback) const;
  bool AddView(const FlutterAddViewInfo& info);
  bool RemoveView(const FlutterRemoveViewInfo& info);
  void OnVsync(intptr_t baton,
               int64_t frame_start_time_nanos,
               int64_t frame_target_time_nanos);

 private:
  FlutterRendererConfig BuildOpenGLRendererConfig();
  FlutterRendererConfig BuildSoftwareRendererConfig();

  FlutterEngineProcTable embedder_api_ = {};
  FLUTTER_API_SYMBOL(FlutterEngine) engine_ = nullptr;
  UniqueAotDataPtr aot_data_;
  Callbacks callbacks_;

  FML_DISALLOW_COPY_AND_ASSIGN(EmbedderBridge);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_EMBEDDER_BRIDGE_H_
