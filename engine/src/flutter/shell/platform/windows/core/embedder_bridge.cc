// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/embedder_bridge.h"

#include <windows.h>

#include <algorithm>
#include <iterator>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/platform/win/wstring_conversion.h"
#include "flutter/fml/string_conversion.h"
#include "flutter/shell/platform/embedder/embedder_struct_macros.h"

// winbase.h defines GetCurrentTime as a macro.
#undef GetCurrentTime

namespace flutter {
namespace windows_embedder {

namespace {

void WindowsPlatformThreadPrioritySetter(FlutterThreadPriority priority) {
  switch (priority) {
    case FlutterThreadPriority::kBackground:
      ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
      break;
    case FlutterThreadPriority::kDisplay:
    case FlutterThreadPriority::kRaster:
      ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
      break;
    case FlutterThreadPriority::kNormal:
      break;
  }
}

}  // namespace

EmbedderBridge::EmbedderBridge() : aot_data_(nullptr, nullptr) {
  embedder_api_.struct_size = sizeof(FlutterEngineProcTable);
  FlutterEngineGetProcAddresses(&embedder_api_);
}

EmbedderBridge::~EmbedderBridge() {
  if (engine_) {
    Shutdown();
  }
}

bool EmbedderBridge::RunsAOTCompiledDartCode() const {
  return embedder_api_.RunsAOTCompiledDartCode != nullptr &&
         embedder_api_.RunsAOTCompiledDartCode();
}

uint64_t EmbedderBridge::GetEngineCurrentTime() const {
  return embedder_api_.GetCurrentTime();
}

FlutterRendererConfig EmbedderBridge::BuildOpenGLRendererConfig() {
  FlutterRendererConfig config = {};
  config.type = kOpenGL;
  config.open_gl.struct_size = sizeof(config.open_gl);
  config.open_gl.make_current = [](void* user_data) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.gl_make_current &&
           self->callbacks_.gl_make_current();
  };
  config.open_gl.clear_current = [](void* user_data) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.gl_clear_current &&
           self->callbacks_.gl_clear_current();
  };
  config.open_gl.present = [](void* user_data) -> bool { FML_UNREACHABLE(); };
  config.open_gl.fbo_reset_after_present = true;
  config.open_gl.fbo_with_frame_info_callback =
      [](void* user_data, const FlutterFrameInfo* info) -> uint32_t {
    FML_UNREACHABLE();
  };
  config.open_gl.gl_proc_resolver = [](void* user_data,
                                       const char* what) -> void* {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.gl_proc_resolver
               ? self->callbacks_.gl_proc_resolver(what)
               : nullptr;
  };
  config.open_gl.make_resource_current = [](void* user_data) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.gl_make_resource_current &&
           self->callbacks_.gl_make_resource_current();
  };
  config.open_gl.gl_external_texture_frame_callback =
      [](void* user_data, int64_t texture_id, size_t width, size_t height,
         FlutterOpenGLTexture* texture) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.gl_populate_texture &&
           self->callbacks_.gl_populate_texture(texture_id, width, height,
                                                texture);
  };
  return config;
}

FlutterRendererConfig EmbedderBridge::BuildSoftwareRendererConfig() {
  FlutterRendererConfig config = {};
  config.type = kSoftware;
  config.software.struct_size = sizeof(config.software);
  config.software.surface_present_callback =
      [](void* user_data, const void* allocation, size_t row_bytes,
         size_t height) -> bool {
    FML_UNREACHABLE();
    return false;
  };
  return config;
}

bool EmbedderBridge::Run(const ProjectBundle& project,
                         int64_t engine_id,
                         const std::string& executable_name,
                         const std::vector<std::string>& switches,
                         const std::string& entrypoint,
                         PlatformTaskRunner* task_runner,
                         bool use_opengl,
                         Callbacks callbacks) {
  if (RunsAOTCompiledDartCode()) {
    aot_data_ = project.LoadAotData(embedder_api_);
    if (!aot_data_) {
      FML_LOG(ERROR) << "Unable to start engine without AOT data.";
      return false;
    }
  }

  callbacks_ = std::move(callbacks);

  std::string assets_path_string = fml::PathToUtf8(project.assets_path());
  std::string icu_path_string = fml::PathToUtf8(project.icu_path());

  std::vector<const char*> argv = {executable_name.c_str()};
  std::transform(
      switches.begin(), switches.end(), std::back_inserter(argv),
      [](const std::string& arg) -> const char* { return arg.c_str(); });

  const std::vector<std::string>& entrypoint_args =
      project.dart_entrypoint_arguments();
  std::vector<const char*> entrypoint_argv;
  std::transform(
      entrypoint_args.begin(), entrypoint_args.end(),
      std::back_inserter(entrypoint_argv),
      [](const std::string& arg) -> const char* { return arg.c_str(); });

  FlutterTaskRunnerDescription platform_task_runner = {};
  platform_task_runner.struct_size = sizeof(FlutterTaskRunnerDescription);
  platform_task_runner.user_data = task_runner;
  platform_task_runner.runs_task_on_current_thread_callback =
      [](void* user_data) -> bool {
    return static_cast<PlatformTaskRunner*>(user_data)
        ->RunsTasksOnCurrentThread();
  };
  platform_task_runner.post_task_callback = [](FlutterTask task,
                                               uint64_t target_time_nanos,
                                               void* user_data) -> void {
    static_cast<PlatformTaskRunner*>(user_data)->PostFlutterTask(
        task, target_time_nanos);
  };

  FlutterCustomTaskRunners custom_task_runners = {};
  custom_task_runners.struct_size = sizeof(FlutterCustomTaskRunners);
  custom_task_runners.platform_task_runner = &platform_task_runner;
  custom_task_runners.thread_priority_setter =
      &WindowsPlatformThreadPrioritySetter;

  if (project.ui_thread_policy() !=
      FlutterUIThreadPolicy::RunOnSeparateThread) {
    custom_task_runners.ui_task_runner = &platform_task_runner;
  } else {
    FML_LOG(WARNING) << "Running with unmerged platform and UI threads. This "
                        "will be removed in future.";
  }

  FlutterProjectArgs args = {};
  args.struct_size = sizeof(FlutterProjectArgs);
  args.shutdown_dart_vm_when_done = true;
  args.assets_path = assets_path_string.c_str();
  args.icu_data_path = icu_path_string.c_str();
  args.command_line_argc = static_cast<int>(argv.size());
  args.command_line_argv = argv.empty() ? nullptr : argv.data();
  args.engine_id = engine_id;

  if (!entrypoint.empty()) {
    args.custom_dart_entrypoint = entrypoint.c_str();
  } else if (!project.dart_entrypoint().empty()) {
    args.custom_dart_entrypoint = project.dart_entrypoint().c_str();
  }
  args.dart_entrypoint_argc = static_cast<int>(entrypoint_argv.size());
  args.dart_entrypoint_argv =
      entrypoint_argv.empty() ? nullptr : entrypoint_argv.data();

  args.platform_message_callback =
      [](const FlutterPlatformMessage* engine_message, void* user_data) {
        auto* self = static_cast<EmbedderBridge*>(user_data);
        if (self->callbacks_.on_platform_message) {
          self->callbacks_.on_platform_message(engine_message);
        }
      };
  args.vsync_callback = [](void* user_data, intptr_t baton) {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    if (self->callbacks_.on_vsync) {
      self->callbacks_.on_vsync(baton);
    }
  };
  args.on_pre_engine_restart_callback = [](void* user_data) {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    if (self->callbacks_.on_pre_engine_restart) {
      self->callbacks_.on_pre_engine_restart();
    }
  };
  args.update_semantics_callback2 = [](const FlutterSemanticsUpdate2* update,
                                       void* user_data) {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    if (self->callbacks_.on_semantics_update) {
      self->callbacks_.on_semantics_update(update);
    }
  };
  args.root_isolate_create_callback = [](void* user_data) {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    if (self->callbacks_.on_root_isolate_create) {
      self->callbacks_.on_root_isolate_create();
    }
  };
  args.channel_update_callback = [](const FlutterChannelUpdate* update,
                                    void* user_data) {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    if (self->callbacks_.on_channel_update &&
        SAFE_ACCESS(update, channel, nullptr) != nullptr) {
      std::string channel_name(update->channel);
      self->callbacks_.on_channel_update(std::move(channel_name),
                                         SAFE_ACCESS(update, listening, false));
    }
  };
  args.view_focus_change_request_callback =
      [](const FlutterViewFocusChangeRequest* request, void* user_data) {
        auto* self = static_cast<EmbedderBridge*>(user_data);
        if (self->callbacks_.on_view_focus_change_request) {
          self->callbacks_.on_view_focus_change_request(request);
        }
      };
  args.custom_task_runners = &custom_task_runners;

  FlutterCompositor compositor = {};
  compositor.struct_size = sizeof(FlutterCompositor);
  compositor.user_data = this;
  compositor.create_backing_store_callback =
      [](const FlutterBackingStoreConfig* config,
         FlutterBackingStore* backing_store_out, void* user_data) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.create_backing_store &&
           self->callbacks_.create_backing_store(config, backing_store_out);
  };
  compositor.collect_backing_store_callback =
      [](const FlutterBackingStore* backing_store, void* user_data) -> bool {
    auto* self = static_cast<EmbedderBridge*>(user_data);
    return self->callbacks_.collect_backing_store &&
           self->callbacks_.collect_backing_store(backing_store);
  };
  compositor.present_view_callback =
      [](const FlutterPresentViewInfo* info) -> bool {
    auto* self = static_cast<EmbedderBridge*>(info->user_data);
    return self->callbacks_.present_view && self->callbacks_.present_view(info);
  };
  args.compositor = &compositor;

  if (aot_data_) {
    args.aot_data = aot_data_.get();
  }

  FlutterRendererConfig renderer_config =
      use_opengl ? BuildOpenGLRendererConfig() : BuildSoftwareRendererConfig();

  FlutterEngineResult result = embedder_api_.Run(
      FLUTTER_ENGINE_VERSION, &renderer_config, &args, this, &engine_);
  if (result != kSuccess || engine_ == nullptr) {
    FML_LOG(ERROR) << "Failed to start Flutter engine: error " << result;
    engine_ = nullptr;
    return false;
  }
  return true;
}

bool EmbedderBridge::Shutdown() {
  if (!engine_) {
    return false;
  }
  FlutterEngineResult result = embedder_api_.Shutdown(engine_);
  engine_ = nullptr;
  aot_data_.reset();
  return result == kSuccess;
}

bool EmbedderBridge::RunTask(const FlutterTask* task) {
  if (!engine_) {
    FML_LOG(ERROR) << "Cannot post an engine task when engine is not running.";
    return false;
  }
  if (embedder_api_.RunTask(engine_, task) != kSuccess) {
    FML_LOG(ERROR) << "Failed to post an engine task.";
    return false;
  }
  return true;
}

void EmbedderBridge::ReloadSystemFonts() {
  if (engine_) {
    embedder_api_.ReloadSystemFonts(engine_);
  }
}

void EmbedderBridge::ScheduleFrame() {
  if (engine_) {
    embedder_api_.ScheduleFrame(engine_);
  }
}

void EmbedderBridge::SetNextFrameCallback(VoidCallback callback,
                                          void* user_data) {
  if (engine_) {
    embedder_api_.SetNextFrameCallback(engine_, callback, user_data);
  }
}

bool EmbedderBridge::SendPlatformMessage(const char* channel,
                                         const uint8_t* message,
                                         size_t message_size,
                                         FlutterDesktopBinaryReply reply,
                                         void* user_data) {
  if (!engine_) {
    return false;
  }
  FlutterPlatformMessageResponseHandle* response_handle = nullptr;
  if (reply != nullptr && user_data != nullptr) {
    FlutterEngineResult result =
        embedder_api_.PlatformMessageCreateResponseHandle(
            engine_, reply, user_data, &response_handle);
    if (result != kSuccess) {
      FML_LOG(ERROR) << "Failed to create response handle";
      return false;
    }
  }

  FlutterPlatformMessage platform_message = {
      sizeof(FlutterPlatformMessage),
      channel,
      message,
      message_size,
      response_handle,
  };

  FlutterEngineResult message_result =
      embedder_api_.SendPlatformMessage(engine_, &platform_message);
  if (response_handle != nullptr) {
    embedder_api_.PlatformMessageReleaseResponseHandle(engine_,
                                                       response_handle);
  }
  return message_result == kSuccess;
}

void EmbedderBridge::SendPlatformMessageResponse(
    const FlutterDesktopMessageResponseHandle* handle,
    const uint8_t* data,
    size_t data_length) {
  if (engine_) {
    embedder_api_.SendPlatformMessageResponse(engine_, handle, data,
                                              data_length);
  }
}

void EmbedderBridge::UpdateLocales(
    const std::vector<const FlutterLocale*>& locales) {
  if (engine_) {
    embedder_api_.UpdateLocales(
        engine_, const_cast<const FlutterLocale**>(locales.data()),
        locales.size());
  }
}

void EmbedderBridge::NotifyDisplayUpdate(
    const std::vector<FlutterEngineDisplay>& displays) {
  if (engine_) {
    embedder_api_.NotifyDisplayUpdate(engine_,
                                      kFlutterEngineDisplaysUpdateTypeStartup,
                                      displays.data(), displays.size());
  }
}

void EmbedderBridge::SendWindowMetricsEvent(
    const FlutterWindowMetricsEvent& event) {
  if (engine_) {
    embedder_api_.SendWindowMetricsEvent(engine_, &event);
  }
}

void EmbedderBridge::SendPointerEvent(const FlutterPointerEvent& event) {
  if (engine_) {
    embedder_api_.SendPointerEvent(engine_, &event, 1);
  }
}

void EmbedderBridge::SendKeyEvent(const FlutterKeyEvent& event,
                                  FlutterKeyEventCallback callback,
                                  void* user_data) {
  if (engine_) {
    embedder_api_.SendKeyEvent(engine_, &event, callback, user_data);
  }
}

void EmbedderBridge::SendViewFocusEvent(const FlutterViewFocusEvent& event) {
  if (engine_) {
    embedder_api_.SendViewFocusEvent(engine_, &event);
  }
}

bool EmbedderBridge::SendSemanticsAction(
    const FlutterSendSemanticsActionInfo& info) {
  if (!engine_) {
    return false;
  }
  return embedder_api_.SendSemanticsAction(engine_, &info) == kSuccess;
}

void EmbedderBridge::UpdateSemanticsEnabled(bool enabled) {
  if (engine_) {
    embedder_api_.UpdateSemanticsEnabled(engine_, enabled);
  }
}

void EmbedderBridge::UpdateAccessibilityFeatures(
    FlutterAccessibilityFeature features) {
  if (engine_) {
    embedder_api_.UpdateAccessibilityFeatures(engine_, features);
  }
}

bool EmbedderBridge::RegisterExternalTexture(int64_t texture_id) {
  return engine_ &&
         embedder_api_.RegisterExternalTexture(engine_, texture_id) == kSuccess;
}

bool EmbedderBridge::UnregisterExternalTexture(int64_t texture_id) {
  return engine_ && embedder_api_.UnregisterExternalTexture(
                        engine_, texture_id) == kSuccess;
}

bool EmbedderBridge::MarkExternalTextureFrameAvailable(int64_t texture_id) {
  return engine_ && embedder_api_.MarkExternalTextureFrameAvailable(
                        engine_, texture_id) == kSuccess;
}

bool EmbedderBridge::PostRenderThreadTask(fml::closure callback) const {
  if (!engine_) {
    return false;
  }
  struct Captures {
    fml::closure callback;
  };
  auto* captures = new Captures{std::move(callback)};
  if (embedder_api_.PostRenderThreadTask(
          engine_,
          [](void* opaque) {
            auto* c = reinterpret_cast<Captures*>(opaque);
            c->callback();
            delete c;
          },
          captures) == kSuccess) {
    return true;
  }
  delete captures;
  return false;
}

bool EmbedderBridge::AddView(const FlutterAddViewInfo& info) {
  return engine_ && embedder_api_.AddView(engine_, &info) == kSuccess;
}

bool EmbedderBridge::RemoveView(const FlutterRemoveViewInfo& info) {
  return engine_ && embedder_api_.RemoveView(engine_, &info) == kSuccess;
}

void EmbedderBridge::OnVsync(intptr_t baton,
                             int64_t frame_start_time_nanos,
                             int64_t frame_target_time_nanos) {
  if (engine_) {
    embedder_api_.OnVsync(engine_, baton, frame_start_time_nanos,
                          frame_target_time_nanos);
  }
}

}  // namespace windows_embedder
}  // namespace flutter
