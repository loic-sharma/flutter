// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/core/engine.h"

#include <wrl/client.h>

#include <algorithm>
#include <iterator>
#include <optional>
#include <unordered_set>
#include <utility>

#include "flutter/fml/logging.h"
#include "flutter/fml/paths.h"
#include "flutter/fml/synchronization/waitable_event.h"
#include "flutter/shell/platform/windows/graphics/compositor_opengl.h"
#include "flutter/shell/platform/windows/graphics/compositor_software.h"
#include "flutter/shell/platform/windows/input/keyboard_key_channel_handler.h"
#include "flutter/shell/platform/windows/input/keyboard_key_embedder_handler.h"
#include "flutter/shell/platform/windows/platform/system_utils.h"
#include "flutter/shell/platform/windows/view/flutter_view.h"
#include "flutter/shell/platform/windows/view/win32_window.h"
#include "flutter/shell/platform/windows/windowing/window_manager.h"

// winbase.h defines GetCurrentTime as a macro.
#undef GetCurrentTime

namespace flutter {
namespace windows_embedder {

namespace {

std::mutex& ActiveEnginesMutex() {
  static auto* mutex = new std::mutex();
  return *mutex;
}

std::unordered_set<Engine*>& ActiveEngines() {
  static auto* engines = new std::unordered_set<Engine*>();
  return *engines;
}

void RegisterActiveEngine(Engine* engine) {
  std::lock_guard<std::mutex> lock(ActiveEnginesMutex());
  ActiveEngines().insert(engine);
}

void UnregisterActiveEngine(Engine* engine) {
  std::lock_guard<std::mutex> lock(ActiveEnginesMutex());
  ActiveEngines().erase(engine);
}

FlutterLocale ConvertToFlutterLocale(const LanguageInfo& info) {
  FlutterLocale locale = {};
  locale.struct_size = sizeof(FlutterLocale);
  locale.language_code = info.language.c_str();
  if (!info.region.empty()) {
    locale.country_code = info.region.c_str();
  }
  if (!info.script.empty()) {
    locale.script_code = info.script.c_str();
  }
  return locale;
}

}  // namespace

Engine::Engine(const ProjectBundle& project,
               std::shared_ptr<WindowsProcTable> windows_proc_table)
    : project_(std::make_unique<ProjectBundle>(project)),
      windows_proc_table_(std::move(windows_proc_table)),
      alive_flag_(std::make_shared<std::atomic<bool>>(true)) {
  if (!windows_proc_table_) {
    windows_proc_table_ = std::make_shared<WindowsProcTable>();
  }

  gl_ = egl::ProcTable::Create();

  bool enable_impeller = true;
  if (project_->impeller_switch() == FlutterImpellerSwitch::Enabled) {
    enable_impeller = true;
  } else if (project_->impeller_switch() == FlutterImpellerSwitch::Disabled) {
    enable_impeller = false;
  }
  for (const auto& env_switch : project_->GetSwitches()) {
    if (env_switch == "--enable-impeller" ||
        env_switch == "--enable-impeller=true") {
      enable_impeller = true;
    } else if (env_switch == "--enable-impeller=false") {
      enable_impeller = false;
    }
  }
  enable_impeller_ = enable_impeller;

  std::optional<egl::D3DFeatureLevel> max_d3d_feature_level;
  if (project_->max_d3d_feature_level().has_value()) {
    max_d3d_feature_level =
        egl::D3DFeatureLevel{project_->max_d3d_feature_level()->major,
                             project_->max_d3d_feature_level()->minor};
    FML_LOG(WARNING) << "Capping ANGLE's D3D11 feature level to "
                     << max_d3d_feature_level->major << "_"
                     << max_d3d_feature_level->minor << ".";
  }

  egl_manager_ = egl::Manager::Create(
      static_cast<egl::GpuPreference>(project_->gpu_preference()),
      /*allow_inverted_surface=*/enable_impeller_, max_d3d_feature_level);

  embedder_bridge_ = std::make_unique<EmbedderBridge>();
  task_runner_ = std::make_unique<PlatformTaskRunner>(
      embedder_bridge_->proc_table().GetCurrentTime,
      [this](const FlutterTask* task) { embedder_bridge_->RunTask(task); });
  vsync_scheduler_ = std::make_unique<VsyncScheduler>(windows_proc_table_);
  view_registry_ = std::make_unique<ViewRegistry>();
  plugin_host_ = std::make_unique<PluginHost>(this);
  texture_registrar_ = std::make_unique<TextureRegistrar>(
      embedder_bridge_.get(), task_runner_.get(), egl_manager_.get(), gl_);
  plugin_host_->InitializeInternalRegistrar();
  cursor_handler_ =
      plugin_host_->AddInternalPlugin(std::make_unique<CursorHandler>(
          plugin_host_->internal_messenger(), windows_proc_table_));
  lifecycle_manager_ =
      plugin_host_->AddInternalPlugin(std::make_unique<LifecycleManager>(this));
  platform_handler_ =
      plugin_host_->AddInternalPlugin(std::make_unique<PlatformHandler>(
          plugin_host_->internal_messenger(),
          [this](std::optional<HWND> hwnd, std::optional<WPARAM> wparam,
                 std::optional<LPARAM> lparam, UINT exit_code) {
            if (lifecycle_manager_) {
              lifecycle_manager_->Quit(hwnd, wparam, lparam, exit_code);
            }
          }));
  settings_plugin_ =
      plugin_host_->AddInternalPlugin(std::make_unique<SettingsPlugin>(
          plugin_host_->internal_messenger(), task_runner_.get()));
  accessibility_plugin_ = plugin_host_->AddInternalPlugin(
      std::make_unique<AccessibilityPlugin>(this));
  accessibility_plugin_->RegisterWithMessenger(
      plugin_host_->internal_messenger());
  platform_view_plugin_ =
      plugin_host_->AddInternalPlugin(std::make_unique<PlatformViewPlugin>(
          plugin_host_->internal_messenger(), task_runner_.get()));
  window_manager_ =
      plugin_host_->AddInternalPlugin(std::make_unique<WindowManager>(this));
  display_manager_ = std::make_unique<DisplayManager>(
      [this](const std::vector<FlutterEngineDisplay>& displays) {
        embedder_bridge_->NotifyDisplayUpdate(displays);
      },
      windows_proc_table_);
  window_proc_delegate_manager_ = std::make_unique<WindowProcDelegateManager>();
  window_proc_delegate_manager_->RegisterTopLevelWindowProcDelegate(
      &Engine::TopLevelWindowProc, this);

  RegisterActiveEngine(this);
}

Engine::~Engine() {
  Stop();
  if (window_proc_delegate_manager_) {
    window_proc_delegate_manager_->UnregisterTopLevelWindowProcDelegate(
        &Engine::TopLevelWindowProc);
  }
  // Ensure destruction callbacks and task cancellation happen even if Run()
  // was never called before destruction.
  plugin_host_->InvokeDestructionCallbacks();
  plugin_host_->InvalidateMessenger();
  cursor_handler_ = nullptr;
  keyboard_key_handler_ = nullptr;
  text_input_plugin_ = nullptr;
  lifecycle_manager_ = nullptr;
  platform_handler_ = nullptr;
  settings_plugin_ = nullptr;
  accessibility_plugin_ = nullptr;
  platform_view_plugin_ = nullptr;
  window_manager_ = nullptr;
  plugin_host_->ClearInternalPlugins();
  task_runner_->Shutdown();
  alive_flag_->store(false);
  {
    std::lock_guard<std::mutex> lock(next_frame_callback_mutex_);
    if (next_frame_context_) {
      next_frame_context_->callback = nullptr;
      next_frame_context_.reset();
    }
  }
  UnregisterActiveEngine(this);
}

// static
Engine* Engine::FromId(int64_t engine_id) {
  auto* candidate = reinterpret_cast<Engine*>(engine_id);
  std::lock_guard<std::mutex> lock(ActiveEnginesMutex());
  if (ActiveEngines().find(candidate) == ActiveEngines().end()) {
    return nullptr;
  }
  FML_DCHECK(candidate->IsPlatformThread());
  if (!candidate->IsPlatformThread()) {
    return nullptr;
  }
  return candidate;
}

void Engine::SetSwitches(const std::vector<std::string>& switches) {
  project_->SetSwitches(switches);
}

bool Engine::Run() {
  return Run("");
}

bool Engine::Run(std::string_view entrypoint) {
  FML_DCHECK(IsPlatformThread());
  if (shutting_down_) {
    return false;
  }
  if (!project_->dart_entrypoint().empty() && !entrypoint.empty() &&
      project_->dart_entrypoint() != entrypoint) {
    FML_LOG(ERROR) << "Conflicting entrypoints were specified in "
                      "FlutterDesktopEngineProperties.dart_entrypoint and "
                      "FlutterDesktopEngineRun(engine, entry_point).";
    return false;
  }
  if (running()) {
    return true;
  }
  if (!project_->HasValidPaths()) {
    FML_LOG(ERROR) << "Missing or unresolvable paths to assets.";
    return false;
  }

  std::vector<std::string> switches = project_->GetSwitches();
  if (enable_impeller_) {
    if (std::find(switches.begin(), switches.end(),
                  "--impeller-use-sdfs=true") == switches.end() &&
        std::find(switches.begin(), switches.end(),
                  "--impeller-use-sdfs=false") == switches.end()) {
      switches.push_back("--impeller-use-sdfs=true");
    }
    if (std::find(switches.begin(), switches.end(), "--enable-impeller") ==
            switches.end() &&
        std::find(switches.begin(), switches.end(), "--enable-impeller=true") ==
            switches.end()) {
      switches.push_back("--enable-impeller");
    }
    if (egl_manager_ && egl_manager_->surface_origin_is_top_left()) {
      switches.push_back("--impeller-top-left-default-framebuffer-origin");
    }
  } else if (project_->impeller_switch() == FlutterImpellerSwitch::Disabled) {
    if (std::find(switches.begin(), switches.end(),
                  "--enable-impeller=false") == switches.end()) {
      switches.push_back("--enable-impeller=false");
    }
  }

  if (project_->enable_flutter_gpu()) {
    if (std::find(switches.begin(), switches.end(), "--enable-flutter-gpu") ==
            switches.end() &&
        std::find(switches.begin(), switches.end(),
                  "--enable-flutter-gpu=true") == switches.end()) {
      switches.push_back("--enable-flutter-gpu");
    }
  }

  if (enable_impeller_ && !egl_manager_) {
    FML_LOG(ERROR) << "Could not create surface manager. Impeller backend "
                      "does not support software rendering.";
    return false;
  }

  if (egl_manager_) {
    auto resolver = [](const char* name) -> void* {
      return reinterpret_cast<void*>(::eglGetProcAddress(name));
    };
    compositor_ = std::make_unique<CompositorOpenGL>(
        egl_manager_.get(), resolver, enable_impeller_);
  } else {
    compositor_ = std::make_unique<CompositorSoftware>();
  }

  FML_DCHECK(!egl_manager_ || !egl_manager_->HasContextCurrent());

  EmbedderBridge::Callbacks callbacks;
  callbacks.on_platform_message = [this](const FlutterPlatformMessage* msg) {
    plugin_host_->HandlePlatformMessage(msg);
  };
  callbacks.on_vsync = [this](intptr_t baton) { OnVsync(baton); };
  callbacks.on_pre_engine_restart = [this]() { OnPreEngineRestart(); };
  callbacks.on_root_isolate_create = [this]() {
    if (root_isolate_create_callback_) {
      root_isolate_create_callback_();
    }
  };
  callbacks.on_channel_update = [this](std::string name, bool listening) {
    OnChannelUpdate(std::move(name), listening);
  };
  callbacks.on_semantics_update =
      [this](const FlutterSemanticsUpdate2* update) {
        OnSemanticsUpdate(update);
      };
  callbacks.on_view_focus_change_request =
      [this](const FlutterViewFocusChangeRequest* request) {
        OnViewFocusChangeRequest(request);
      };
  callbacks.create_backing_store = [this](const FlutterBackingStoreConfig* cfg,
                                          FlutterBackingStore* out) -> bool {
    return compositor_ && compositor_->CreateBackingStore(*cfg, out);
  };
  callbacks.collect_backing_store =
      [this](const FlutterBackingStore* store) -> bool {
    return compositor_ && compositor_->CollectBackingStore(store);
  };
  callbacks.present_view = [this](const FlutterPresentViewInfo* info) -> bool {
    return Present(info);
  };
  callbacks.gl_make_current = [this]() -> bool {
    return egl_manager_ && egl_manager_->render_context()->MakeCurrent();
  };
  callbacks.gl_clear_current = [this]() -> bool {
    return egl_manager_ && egl_manager_->render_context()->ClearCurrent();
  };
  callbacks.gl_make_resource_current = [this]() -> bool {
    return egl_manager_ && egl_manager_->resource_context()->MakeCurrent();
  };
  callbacks.gl_proc_resolver = [](const char* what) -> void* {
    return reinterpret_cast<void*>(::eglGetProcAddress(what));
  };
  callbacks.gl_populate_texture = [this](int64_t texture_id, size_t width,
                                         size_t height,
                                         FlutterOpenGLTexture* texture) {
    return texture_registrar_ && texture_registrar_->PopulateTexture(
                                     texture_id, width, height, texture);
  };

  std::string entrypoint_str(entrypoint);
  if (!embedder_bridge_->Run(
          *project_, reinterpret_cast<int64_t>(this), GetExecutableName(),
          switches, entrypoint_str, task_runner_.get(),
          /*use_opengl=*/(egl_manager_ != nullptr), std::move(callbacks))) {
    return false;
  }

  display_manager_->UpdateDisplays();
  SendSystemLocales();
  InitializeKeyboard();
  if (settings_plugin_) {
    settings_plugin_->StartWatching();
    settings_plugin_->SendSettings();
  }
  return true;
}

bool Engine::Stop() {
  FML_DCHECK(IsPlatformThread());
  if (!running()) {
    return false;
  }

  // Step 1: Mark shutting_down_, reject new external PlatformTaskRunner posts,
  // unregister top-level WindowProc lifecycle hook, and stop watching system
  // settings changes.
  shutting_down_ = true;
  task_runner_->BeginShutdown();
  {
    std::lock_guard<std::mutex> lock(next_frame_callback_mutex_);
    if (next_frame_context_) {
      next_frame_context_->callback = nullptr;
    }
  }
  if (window_proc_delegate_manager_) {
    window_proc_delegate_manager_->UnregisterTopLevelWindowProcDelegate(
        &Engine::TopLevelWindowProc);
  }
  if (settings_plugin_) {
    settings_plugin_->StopWatching();
  }

  // Step 2: Tear down multi-window HostWindows while messenger_ and
  // on_message_ are still valid.
  if (window_manager_) {
    window_manager_->OnEngineShutdown();
  }

  // Step 3: While the engine is still running, collect remaining views, stop
  // DirectManipulation polling, and remove any remaining non-implicit views
  // cleanly via RemoveView. RenderSurfaces are torn down only AFTER
  // Shutdown() joins the raster thread.
  std::vector<FlutterView*> remaining_views;
  std::vector<FlutterViewId> remaining_view_ids;
  view_registry_->ForEachViewShared(
      [&remaining_views, &remaining_view_ids](FlutterViewId view_id,
                                              FlutterView* view) {
        if (view) {
          remaining_views.push_back(view);
          remaining_view_ids.push_back(view_id);
        }
      });
  for (FlutterView* view : remaining_views) {
    view->StopDirectManipulation();
  }
  for (FlutterViewId view_id : remaining_view_ids) {
    if (view_id != kImplicitViewId) {
      RemoveView(view_id);
    }
  }

  // Step 4: Shut down the embedder engine (joins raster/UI/IO threads), then
  // synchronously destroy any remaining view render surfaces before
  // egl_manager_ is torn down.
  bool result = embedder_bridge_->Shutdown();
  for (FlutterView* view : remaining_views) {
    view->DestroyRenderSurface();
  }
  {
    std::lock_guard<std::mutex> lock(next_frame_callback_mutex_);
    next_frame_context_.reset();
  }

  // Step 5: Notify plugin destruction callbacks while messenger_ is still
  // valid, then invalidate messenger_ and release internal plugins.
  plugin_host_->InvokeDestructionCallbacks();
  plugin_host_->InvalidateMessenger();
  cursor_handler_ = nullptr;
  keyboard_key_handler_ = nullptr;
  text_input_plugin_ = nullptr;
  lifecycle_manager_ = nullptr;
  platform_handler_ = nullptr;
  settings_plugin_ = nullptr;
  accessibility_plugin_ = nullptr;
  platform_view_plugin_ = nullptr;
  window_manager_ = nullptr;
  plugin_host_->ClearInternalPlugins();

  // Step 6: Drain/cancel pending platform tasks on the platform thread.
  task_runner_->Shutdown();

  return result;
}

std::unique_ptr<FlutterView> Engine::CreateView(
    std::unique_ptr<Win32Window> window,
    bool is_sized_to_content,
    const flutter::BoxConstraints& box_constraints,
    bool allow_implicit_view,
    FlutterViewSizingDelegate* sizing_delegate) {
  FML_DCHECK(IsPlatformThread());
  const FlutterViewId view_id =
      view_registry_->AllocateViewId(allow_implicit_view);

  auto view = std::make_unique<FlutterView>(
      view_id, this, std::move(window), is_sized_to_content, box_constraints,
      sizing_delegate, windows_proc_table_);

  view->CreateRenderSurface();
  view->UpdateSemanticsEnabled(semantics_enabled_);

  view_registry_->RegisterView(view_id, view.get());

  if (!view->IsImplicitView()) {
    FML_DCHECK(running());

    struct Captures {
      fml::AutoResetWaitableEvent latch;
      bool added = false;
    };
    Captures captures;

    FlutterWindowMetricsEvent metrics = view->CreateWindowMetricsEvent();

    FlutterAddViewInfo info = {};
    info.struct_size = sizeof(FlutterAddViewInfo);
    info.view_id = view_id;
    info.view_metrics = &metrics;
    info.user_data = &captures;
    info.add_view_callback = [](const FlutterAddViewResult* result) {
      auto* captures = reinterpret_cast<Captures*>(result->user_data);
      captures->added = result->added;
      captures->latch.Signal();
    };

    if (!embedder_bridge_->AddView(info)) {
      FML_LOG(ERROR) << "Starting the add view operation failed.";
      view_registry_->UnregisterView(view_id);
      return nullptr;
    }

    captures.latch.Wait();

    if (!captures.added) {
      FML_LOG(ERROR) << "FlutterEngineAddView failed to add view";
      view_registry_->UnregisterView(view_id);
      return nullptr;
    }
  }

  return view;
}

void Engine::RemoveView(FlutterViewId view_id) {
  FML_DCHECK(IsPlatformThread());
  FML_DCHECK(running());

  if (view_id != kImplicitViewId) {
    struct Captures {
      fml::AutoResetWaitableEvent latch;
      bool removed = false;
    };
    Captures captures;

    FlutterRemoveViewInfo info = {};
    info.struct_size = sizeof(FlutterRemoveViewInfo);
    info.view_id = view_id;
    info.user_data = &captures;
    info.remove_view_callback = [](const FlutterRemoveViewResult* result) {
      auto* captures = reinterpret_cast<Captures*>(result->user_data);
      captures->removed = result->removed;
      captures->latch.Signal();
    };

    if (!embedder_bridge_->RemoveView(info)) {
      FML_LOG(ERROR) << "Starting the remove view operation failed.";
      return;
    }

    captures.latch.Wait();

    if (!captures.removed) {
      FML_LOG(ERROR) << "FlutterEngineRemoveView failed to remove view";
      return;
    }
  }

  if (text_input_plugin_) {
    text_input_plugin_->OnViewRemoved(view_id);
  }
  view_registry_->UnregisterView(view_id);
}

void Engine::SendWindowMetricsEvent(const FlutterWindowMetricsEvent& event) {
  embedder_bridge_->SendWindowMetricsEvent(event);
}

void Engine::SendPointerEvent(const FlutterPointerEvent& event) {
  embedder_bridge_->SendPointerEvent(event);
}

void Engine::SendViewFocusEvent(FlutterViewId view_id,
                                FlutterViewFocusState state,
                                FlutterViewFocusDirection direction) {
  FlutterViewFocusEvent event = {};
  event.struct_size = sizeof(event);
  event.view_id = view_id;
  event.state = state;
  event.direction = direction;
  embedder_bridge_->SendViewFocusEvent(event);
}

bool Engine::HasView(FlutterViewId view_id) const {
  return view(view_id) != nullptr;
}

void Engine::OnCursorRectUpdated(FlutterViewId view_id, const Rect& rect) {
  if (FlutterView* target = view(view_id)) {
    target->OnCursorRectUpdated(rect);
  }
}

void Engine::OnResetImeComposing(FlutterViewId view_id) {
  if (FlutterView* target = view(view_id)) {
    target->OnResetImeComposing();
  }
}

bool Engine::PostRasterThreadTask(fml::closure callback) const {
  return embedder_bridge_->PostRenderThreadTask(std::move(callback));
}

bool Engine::GetGraphicsAdapter(IDXGIAdapter** adapter_out) const {
  if (!adapter_out) {
    return false;
  }
  if (egl_manager_) {
    Microsoft::WRL::ComPtr<ID3D11Device> d3d_device;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
    if (egl_manager_->GetDevice(d3d_device.GetAddressOf()) &&
        SUCCEEDED(d3d_device.As(&dxgi_device))) {
      if (SUCCEEDED(dxgi_device->GetAdapter(adapter_out))) {
        return true;
      }
    }
  }
  return false;
}

void Engine::OnDwmCompositionChanged() {
  if (display_manager_) {
    display_manager_->UpdateDisplays();
  }
  view_registry_->ForEachViewShared(
      [](FlutterViewId /*view_id*/, FlutterView* view) {
        if (view) {
          view->OnDwmCompositionChanged();
        }
      });
}

void Engine::SendLifecycleMessage(const char* state_name, size_t length) {
  embedder_bridge_->SendPlatformMessage(
      "flutter/lifecycle", reinterpret_cast<const uint8_t*>(state_name), length,
      /*reply=*/nullptr, /*user_data=*/nullptr);
}

void Engine::PostPlatformTask(std::function<void()> task) {
  task_runner_->PostTask(std::move(task));
}

void Engine::RequestApplicationQuit(std::optional<HWND> hwnd,
                                    std::optional<WPARAM> wparam,
                                    std::optional<LPARAM> lparam,
                                    AppExitType exit_type) {
  if (platform_handler_) {
    platform_handler_->RequestAppExit(hwnd, wparam, lparam, exit_type, 0);
  }
}

std::optional<LRESULT> Engine::ProcessExternalWindowMessage(HWND hwnd,
                                                            UINT message,
                                                            WPARAM wparam,
                                                            LPARAM lparam) {
  if (lifecycle_manager_) {
    return lifecycle_manager_->ExternalWindowMessage(hwnd, message, wparam,
                                                     lparam);
  }
  return std::nullopt;
}

void Engine::OnWindowStateEvent(HWND hwnd, WindowStateEvent event) {
  if (lifecycle_manager_) {
    lifecycle_manager_->OnWindowStateEvent(hwnd, event);
  }
}

void Engine::Announce(FlutterViewId view_id, const std::wstring& message) {
  if (FlutterView* target = view(view_id)) {
    target->AnnounceAlert(message);
  }
}

void Engine::UpdateSemanticsEnabled(bool enabled) {
  if (running() && semantics_enabled_ != enabled) {
    semantics_enabled_ = enabled;
    embedder_bridge_->UpdateSemanticsEnabled(enabled);
    view_registry_->ForEachViewShared(
        [enabled](FlutterViewId /*view_id*/, FlutterView* view) {
          if (view) {
            view->UpdateSemanticsEnabled(enabled);
          }
        });
  }
}

bool Engine::DispatchSemanticsAction(FlutterViewId view_id,
                                     uint64_t target,
                                     FlutterSemanticsAction action,
                                     fml::MallocMapping data) {
  FlutterSendSemanticsActionInfo info{
      .struct_size = sizeof(FlutterSendSemanticsActionInfo),
      .view_id = view_id,
      .node_id = target,
      .action = action,
      .data = data.GetMapping(),
      .data_length = data.GetSize(),
  };
  return embedder_bridge_->SendSemanticsAction(info);
}

void Engine::OnSemanticsUpdate(const FlutterSemanticsUpdate2* update) {
  if (!update) {
    return;
  }
  if (FlutterView* target = view(update->view_id)) {
    target->OnSemanticsUpdate(update);
  }
}

void Engine::UpdateAccessibilityFeatures() {
  UpdateHighContrastMode();
}

void Engine::UpdateHighContrastMode() {
  high_contrast_enabled_ = windows_proc_table_->GetHighContrastEnabled();
  SendAccessibilityFeatures();
  if (settings_plugin_) {
    settings_plugin_->UpdateHighContrastMode(high_contrast_enabled_);
  }
}

void Engine::SendAccessibilityFeatures() {
  int flags = 0;
  if (high_contrast_enabled_) {
    flags |=
        FlutterAccessibilityFeature::kFlutterAccessibilityFeatureHighContrast;
  }
  embedder_bridge_->UpdateAccessibilityFeatures(
      static_cast<FlutterAccessibilityFeature>(flags));
}

void Engine::OnChannelUpdate(std::string name, bool listening) {
  if (!lifecycle_manager_) {
    return;
  }
  if (name == "flutter/platform" && listening) {
    lifecycle_manager_->BeginProcessingExit();
  } else if (name == "flutter/lifecycle" && listening) {
    lifecycle_manager_->BeginProcessingLifecycle();
  }
}

// static
bool Engine::TopLevelWindowProc(HWND hwnd,
                                UINT msg,
                                WPARAM wparam,
                                LPARAM lparam,
                                void* user_data,
                                LRESULT* result) {
  auto* that = static_cast<Engine*>(user_data);
  if (!that) {
    return false;
  }
  if (that->display_manager_ && that->display_manager_->HandleWindowMessage(
                                    hwnd, msg, wparam, lparam, result)) {
    return true;
  }
  if (that->lifecycle_manager_ &&
      that->lifecycle_manager_->WindowProc(hwnd, msg, wparam, lparam, result)) {
    return true;
  }
  return false;
}

void Engine::ReloadSystemFonts() {
  FML_DCHECK(IsPlatformThread());
  embedder_bridge_->ReloadSystemFonts();
}

void Engine::ScheduleFrame() {
  FML_DCHECK(IsPlatformThread());
  embedder_bridge_->ScheduleFrame();
}

void Engine::SetNextFrameCallback(fml::closure callback) {
  FML_DCHECK(IsPlatformThread());
  if (shutting_down_) {
    return;
  }

  NextFrameContext* raw_ctx = nullptr;
  {
    std::lock_guard<std::mutex> lock(next_frame_callback_mutex_);
    if (!next_frame_context_) {
      next_frame_context_ = std::make_shared<NextFrameContext>();
      next_frame_context_->engine = this;
      next_frame_context_->alive = alive_flag_;
    }
    next_frame_context_->callback = std::move(callback);
    ++next_frame_context_->generation;
    raw_ctx = next_frame_context_.get();
  }

  embedder_bridge_->SetNextFrameCallback(
      [](void* user_data) {
        auto* ctx = static_cast<NextFrameContext*>(user_data);
        if (!ctx || !ctx->alive || !ctx->alive->load()) {
          return;
        }
        fml::closure cb;
        {
          std::lock_guard<std::mutex> lock(
              ctx->engine->next_frame_callback_mutex_);
          cb = std::move(ctx->callback);
        }
        if (cb) {
          ctx->engine->task_runner_->PostTask(std::move(cb));
        }
      },
      raw_ctx);
}

bool Engine::SendPlatformMessage(const char* channel,
                                 const uint8_t* message,
                                 size_t message_size,
                                 FlutterDesktopBinaryReply reply,
                                 void* user_data) {
  return embedder_bridge_->SendPlatformMessage(channel, message, message_size,
                                               reply, user_data);
}

void Engine::SendPlatformMessageResponse(
    const FlutterDesktopMessageResponseHandle* handle,
    const uint8_t* data,
    size_t data_length) {
  embedder_bridge_->SendPlatformMessageResponse(handle, data, data_length);
}

void Engine::AddPluginRegistrarDestructionCallback(
    FlutterDesktopOnPluginRegistrarDestroyed callback,
    FlutterDesktopPluginRegistrarRef registrar) {
  FML_DCHECK(IsPlatformThread());
  plugin_host_->AddDestructionCallback(callback, registrar);
}

void Engine::SendSystemLocales() {
  std::vector<LanguageInfo> languages =
      GetPreferredLanguageInfo(*windows_proc_table_);
  std::vector<FlutterLocale> flutter_locales;
  flutter_locales.reserve(languages.size());
  for (const auto& info : languages) {
    flutter_locales.push_back(ConvertToFlutterLocale(info));
  }
  std::vector<const FlutterLocale*> flutter_locale_list;
  flutter_locale_list.reserve(flutter_locales.size());
  std::transform(flutter_locales.begin(), flutter_locales.end(),
                 std::back_inserter(flutter_locale_list),
                 [](const auto& arg) -> const auto* { return &arg; });
  embedder_bridge_->UpdateLocales(flutter_locale_list);
}

void Engine::OnVsync(intptr_t baton) {
  uint64_t current_time = embedder_bridge_->GetEngineCurrentTime();
  auto [start_nanos, target_nanos] =
      vsync_scheduler_->ComputeNextFrameTimes(current_time);
  embedder_bridge_->OnVsync(baton, start_nanos, target_nanos);
}

void Engine::InitializeKeyboard() {
  BinaryMessenger* internal_messenger = plugin_host_->internal_messenger();

  auto keyboard_key_handler =
      std::make_unique<KeyboardKeyHandler>(internal_messenger);
  keyboard_key_handler->AddDelegate(
      std::make_unique<KeyboardKeyEmbedderHandler>(
          [this](const FlutterKeyEvent& event, FlutterKeyEventCallback callback,
                 void* user_data) {
            embedder_bridge_->SendKeyEvent(event, callback, user_data);
          },
          ::GetKeyState,
          [](UINT virtual_key, bool extended) -> SHORT {
            return static_cast<SHORT>(::MapVirtualKey(
                virtual_key, extended ? MAPVK_VK_TO_VSC_EX : MAPVK_VK_TO_VSC));
          }));
  keyboard_key_handler->AddDelegate(
      std::make_unique<KeyboardKeyChannelHandler>(internal_messenger));
  keyboard_key_handler->InitKeyboardChannel();

  keyboard_key_handler_ = plugin_host_->ReplaceInternalPlugin(
      keyboard_key_handler_, std::move(keyboard_key_handler));
  text_input_plugin_ = plugin_host_->ReplaceInternalPlugin(
      text_input_plugin_,
      std::make_unique<TextInputPlugin>(internal_messenger, this, this));
}

void Engine::OnPreEngineRestart() {
  InitializeKeyboard();
  if (window_manager_) {
    window_manager_->OnPreEngineRestart();
  }
}

void Engine::OnViewFocusChangeRequest(
    const FlutterViewFocusChangeRequest* request) {
  if (!request) {
    return;
  }
  view_registry_->WithViewShared(request->view_id, [](FlutterView* view) {
    return view ? view->Focus() : false;
  });
}

bool Engine::Present(const FlutterPresentViewInfo* info) {
  if (!info || !compositor_) {
    return false;
  }
  return view_registry_->WithViewShared(info->view_id, [this, info](
                                                           FlutterView* view) {
    return view && compositor_->Present(view, info->layers, info->layers_count);
  });
}

std::string Engine::GetExecutableName() const {
  std::pair<bool, std::string> result = fml::paths::GetExecutablePath();
  if (result.first) {
    const std::string& executable_path = result.second;
    size_t last_separator = executable_path.find_last_of("/\\");
    if (last_separator == std::string::npos ||
        last_separator == executable_path.size() - 1) {
      return executable_path;
    }
    return executable_path.substr(last_separator + 1);
  }
  return "Flutter";
}

}  // namespace windows_embedder
}  // namespace flutter
