// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_ENGINE_H_
#define FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_ENGINE_H_

#include <windows.h>

#include <dxgi.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "flutter/fml/closure.h"
#include "flutter/fml/macros.h"
#include "flutter/fml/mapping.h"
#include "flutter/shell/geometry/geometry.h"
#include "flutter/shell/platform/common/public/flutter_texture_registrar.h"
#include "flutter/shell/platform/windows/accessibility/accessibility_plugin.h"
#include "flutter/shell/platform/windows/api/api_handles.h"
// Include api_handles.h / plugin_host.h before embedder.h.
#include "flutter/shell/platform/embedder/embedder.h"
#include "flutter/shell/platform/windows/core/embedder_bridge.h"
#include "flutter/shell/platform/windows/core/platform_task_runner.h"
#include "flutter/shell/platform/windows/core/plugin_host.h"
#include "flutter/shell/platform/windows/core/project_bundle.h"
#include "flutter/shell/platform/windows/core/view_registry.h"
#include "flutter/shell/platform/windows/core/vsync_scheduler.h"
#include "flutter/shell/platform/windows/graphics/compositor.h"
#include "flutter/shell/platform/windows/graphics/egl/manager.h"
#include "flutter/shell/platform/windows/graphics/egl/proc_table.h"
#include "flutter/shell/platform/windows/graphics/texture_registrar.h"
#include "flutter/shell/platform/windows/input/keyboard_key_handler.h"
#include "flutter/shell/platform/windows/input/text_input_plugin.h"
#include "flutter/shell/platform/windows/platform/display_manager.h"
#include "flutter/shell/platform/windows/platform/windows_proc_table.h"
#include "flutter/shell/platform/windows/services/cursor_handler.h"
#include "flutter/shell/platform/windows/services/lifecycle_manager.h"
#include "flutter/shell/platform/windows/services/platform_handler.h"
#include "flutter/shell/platform/windows/services/platform_view_plugin.h"
#include "flutter/shell/platform/windows/services/settings_plugin.h"
#include "flutter/shell/platform/windows/services/window_proc_delegate_manager.h"

namespace flutter {
namespace windows_embedder {

class EngineModifier;
class FlutterView;
class FlutterViewSizingDelegate;
class Win32Window;
class WindowManager;

// Slim coordinator for a Flutter engine instance on Windows.
class Engine : public TextInputPlugin::ViewDelegate,
               public LifecycleDelegate,
               public AccessibilityPlugin::Delegate {
 public:
  Engine(const ProjectBundle& project,
         std::shared_ptr<WindowsProcTable> windows_proc_table = nullptr);
  virtual ~Engine();

  // Returns the active Engine for |engine_id| on the platform thread, or
  // nullptr if not found.
  static Engine* FromId(int64_t engine_id);

  bool Run();
  bool Run(std::string_view entrypoint);

  bool running() const { return embedder_bridge_->running(); }

  // Executes the deterministic 6-step shutdown sequence on the platform thread.
  // Returns true if a running engine was stopped, false if not running.
  bool Stop();

  bool IsPlatformThread() const {
    return task_runner_->RunsTasksOnCurrentThread();
  }

  void SetSwitches(const std::vector<std::string>& switches);

  void ReloadSystemFonts();
  void ScheduleFrame();
  void SetNextFrameCallback(fml::closure callback);

  // Creates a FlutterView backed by |window| and attaches it to the engine.
  // Non-implicit views are synchronously registered via AddView.
  std::unique_ptr<FlutterView> CreateView(
      std::unique_ptr<Win32Window> window,
      bool is_sized_to_content = false,
      const flutter::BoxConstraints& box_constraints =
          flutter::BoxConstraints(),
      bool allow_implicit_view = true,
      FlutterViewSizingDelegate* sizing_delegate = nullptr);

  // Removes the view from the engine (via RemoveView for non-implicit views)
  // and unregisters it from ViewRegistry.
  void RemoveView(FlutterViewId view_id);

  // Forwards window metrics to the running engine.
  void SendWindowMetricsEvent(const FlutterWindowMetricsEvent& event);

  // Forwards a pointer event to the running engine.
  void SendPointerEvent(const FlutterPointerEvent& event);

  // Forwards a view focus event to the running engine.
  void SendViewFocusEvent(FlutterViewId view_id,
                          FlutterViewFocusState state,
                          FlutterViewFocusDirection direction);

  // |TextInputPlugin::ViewDelegate|
  bool HasView(FlutterViewId view_id) const override;
  void OnCursorRectUpdated(FlutterViewId view_id, const Rect& rect) override;
  void OnResetImeComposing(FlutterViewId view_id) override;

  // Posts a task onto the embedder's render (raster) thread.
  bool PostRasterThreadTask(fml::closure callback) const;

  // Queries the DXGI adapter backing ANGLE's D3D11 device, if available.
  bool GetGraphicsAdapter(IDXGIAdapter** adapter_out) const;

  // |LifecycleDelegate|
  void SendLifecycleMessage(const char* state_name, size_t length) override;
  void PostPlatformTask(std::function<void()> task) override;
  void RequestApplicationQuit(std::optional<HWND> hwnd,
                              std::optional<WPARAM> wparam,
                              std::optional<LPARAM> lparam,
                              AppExitType exit_type) override;
  void OnDwmCompositionChanged() override;

  // Handles external top-level window messages via LifecycleManager.
  std::optional<LRESULT> ProcessExternalWindowMessage(HWND hwnd,
                                                      UINT message,
                                                      WPARAM wparam,
                                                      LPARAM lparam);

  // Forwards view state transitions to LifecycleManager.
  void OnWindowStateEvent(HWND hwnd, WindowStateEvent event);

  // |AccessibilityPlugin::Delegate|
  bool IsSemanticsEnabled() const override { return semantics_enabled_; }
  void Announce(FlutterViewId view_id, const std::wstring& message) override;

  // Enables or disables semantics on the engine and all active views.
  void UpdateSemanticsEnabled(bool enabled);

  // Dispatches a semantics action to the embedder engine.
  bool DispatchSemanticsAction(FlutterViewId view_id,
                               uint64_t target,
                               FlutterSemanticsAction action,
                               fml::MallocMapping data);

  bool semantics_enabled() const { return semantics_enabled_; }
  bool iaccessibleex_enabled() const {
    return project_->accessibility_mode() ==
           FlutterAccessibilityMode::IAccessibleEx;
  }

  // Updates high-contrast accessibility state and notifies SettingsPlugin.
  void UpdateAccessibilityFeatures();
  void UpdateHighContrastMode();

  bool SendPlatformMessage(const char* channel,
                           const uint8_t* message,
                           size_t message_size,
                           FlutterDesktopBinaryReply reply,
                           void* user_data);

  void SendPlatformMessageResponse(
      const FlutterDesktopMessageResponseHandle* handle,
      const uint8_t* data,
      size_t data_length);

  void SetRootIsolateCreateCallback(const fml::closure& callback) {
    root_isolate_create_callback_ = callback;
  }

  void AddPluginRegistrarDestructionCallback(
      FlutterDesktopOnPluginRegistrarDestroyed callback,
      FlutterDesktopPluginRegistrarRef registrar);

  FlutterDesktopPluginRegistrarRef GetRegistrar() const {
    return plugin_host_->GetRegistrar();
  }

  FlutterDesktopMessengerRef messenger() const {
    return plugin_host_->messenger();
  }

  TextureRegistrar* texture_registrar() const {
    return texture_registrar_.get();
  }

  FlutterDesktopTextureRegistrarRef texture_registrar_handle() const {
    return FromTextureRegistrar(texture_registrar_.get());
  }

  FlutterView* view(FlutterViewId view_id) const {
    return view_registry_->FindView(view_id);
  }

  egl::Manager* egl_manager() const { return egl_manager_.get(); }
  Compositor* compositor() const { return compositor_.get(); }
  bool enable_impeller() const { return enable_impeller_; }

  PlatformTaskRunner* task_runner() { return task_runner_.get(); }
  VsyncScheduler* vsync_scheduler() { return vsync_scheduler_.get(); }
  ViewRegistry* view_registry() { return view_registry_.get(); }
  PluginHost* plugin_host() { return plugin_host_.get(); }
  EmbedderBridge* embedder_bridge() { return embedder_bridge_.get(); }
  DisplayManager* display_manager() { return display_manager_.get(); }
  const ProjectBundle& project() const { return *project_; }
  std::shared_ptr<WindowsProcTable> windows_proc_table() const {
    return windows_proc_table_;
  }

  KeyboardKeyHandler* keyboard_key_handler() const {
    return keyboard_key_handler_;
  }
  TextInputPlugin* text_input_plugin() const { return text_input_plugin_; }
  CursorHandler* cursor_handler() const { return cursor_handler_; }
  WindowProcDelegateManager* window_proc_delegate_manager() const {
    return window_proc_delegate_manager_.get();
  }
  LifecycleManager* lifecycle_manager() const { return lifecycle_manager_; }
  PlatformHandler* platform_handler() const { return platform_handler_; }
  SettingsPlugin* settings_plugin() const { return settings_plugin_; }
  AccessibilityPlugin* accessibility_plugin() const {
    return accessibility_plugin_;
  }
  PlatformViewPlugin* platform_view_plugin() const {
    return platform_view_plugin_;
  }
  WindowManager* window_manager() const { return window_manager_; }

  std::string GetExecutableName() const;

 private:
  friend class EngineModifier;

  static bool TopLevelWindowProc(HWND hwnd,
                                 UINT msg,
                                 WPARAM wparam,
                                 LPARAM lparam,
                                 void* user_data,
                                 LRESULT* result);

  void InitializeKeyboard();
  void SendAccessibilityFeatures();
  void OnChannelUpdate(std::string name, bool listening);
  void SendSystemLocales();
  void OnVsync(intptr_t baton);
  void OnPreEngineRestart();
  void OnSemanticsUpdate(const FlutterSemanticsUpdate2* update);
  void OnViewFocusChangeRequest(const FlutterViewFocusChangeRequest* request);
  bool Present(const FlutterPresentViewInfo* info);

  std::unique_ptr<ProjectBundle> project_;
  std::shared_ptr<WindowsProcTable> windows_proc_table_;
  std::shared_ptr<std::atomic<bool>> alive_flag_;

  bool enable_impeller_ = true;
  std::unique_ptr<egl::Manager> egl_manager_;
  std::shared_ptr<egl::ProcTable> gl_;
  std::unique_ptr<Compositor> compositor_;

  std::unique_ptr<PlatformTaskRunner> task_runner_;
  std::unique_ptr<VsyncScheduler> vsync_scheduler_;
  std::unique_ptr<ViewRegistry> view_registry_;
  std::unique_ptr<PluginHost> plugin_host_;
  std::unique_ptr<TextureRegistrar> texture_registrar_;
  std::unique_ptr<DisplayManager> display_manager_;
  std::unique_ptr<WindowProcDelegateManager> window_proc_delegate_manager_;
  std::unique_ptr<EmbedderBridge> embedder_bridge_;

  // Non-owning typed pointers into |plugin_host_| internal plugins.
  CursorHandler* cursor_handler_ = nullptr;
  KeyboardKeyHandler* keyboard_key_handler_ = nullptr;
  TextInputPlugin* text_input_plugin_ = nullptr;
  LifecycleManager* lifecycle_manager_ = nullptr;
  PlatformHandler* platform_handler_ = nullptr;
  SettingsPlugin* settings_plugin_ = nullptr;
  AccessibilityPlugin* accessibility_plugin_ = nullptr;
  PlatformViewPlugin* platform_view_plugin_ = nullptr;
  WindowManager* window_manager_ = nullptr;

  struct NextFrameContext {
    Engine* engine = nullptr;
    std::shared_ptr<std::atomic<bool>> alive;
    fml::closure callback;
    uint64_t generation = 0;
  };

  bool semantics_enabled_ = false;
  bool high_contrast_enabled_ = false;
  bool shutting_down_ = false;
  fml::closure root_isolate_create_callback_;
  std::shared_ptr<NextFrameContext> next_frame_context_;
  std::mutex next_frame_callback_mutex_;

  FML_DISALLOW_COPY_AND_ASSIGN(Engine);
};

}  // namespace windows_embedder
}  // namespace flutter

#endif  // FLUTTER_SHELL_PLATFORM_WINDOWS_CORE_ENGINE_H_
