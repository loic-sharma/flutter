// Copyright 2013 The Flutter Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "flutter/shell/platform/windows/egl/manager.h"

#include <algorithm>
#include <string_view>
#include <vector>

#include "flutter/fml/logging.h"
#include "flutter/shell/platform/windows/egl/composition_surface.h"
#include "flutter/shell/platform/windows/egl/egl.h"

namespace flutter {
namespace egl {

namespace {

// Returns whether |extensions|, a space delimited extension list, contains
// |name| as a whole entry.
bool HasExtension(std::string_view extensions, std::string_view name) {
  for (size_t start = 0; start <= extensions.size();) {
    const size_t space = extensions.find(' ', start);
    const size_t end =
        space == std::string_view::npos ? extensions.size() : space;
    if (extensions.substr(start, end - start) == name) {
      return true;
    }
    if (space == std::string_view::npos) {
      break;
    }
    start = space + 1;
  }
  return false;
}

// If |max_feature_level| is set, appends attributes that limit ANGLE's D3D11
// device to at most that feature level.
void AppendMaxFeatureLevel(std::optional<D3DFeatureLevel> max_feature_level,
                           std::vector<EGLint>& attributes) {
  if (!max_feature_level.has_value()) {
    return;
  }
  attributes.push_back(EGL_PLATFORM_ANGLE_MAX_VERSION_MAJOR_ANGLE);
  attributes.push_back(static_cast<EGLint>(max_feature_level->major));
  attributes.push_back(EGL_PLATFORM_ANGLE_MAX_VERSION_MINOR_ANGLE);
  attributes.push_back(static_cast<EGLint>(max_feature_level->minor));

  // ANGLE caches displays per process, keyed on a fixed set of attributes
  // that does not include the feature level cap. Add a key based on the
  // feature level to prevent incorrect cache hits for displays that have
  // different feature levels.
  attributes.push_back(EGL_PLATFORM_ANGLE_DISPLAY_KEY_ANGLE);
  attributes.push_back(static_cast<EGLint>(max_feature_level->major * 10 +
                                           max_feature_level->minor));
}

}  // namespace

int Manager::instance_count_ = 0;

std::unique_ptr<Manager> Manager::Create(
    GpuPreference gpu_preference,
    bool allow_inverted_surface,
    std::optional<D3DFeatureLevel> max_feature_level) {
  std::unique_ptr<Manager> manager;
  manager.reset(
      new Manager(gpu_preference, allow_inverted_surface, max_feature_level));
  if (!manager->IsValid()) {
    return nullptr;
  }
  return std::move(manager);
}

Manager::Manager(GpuPreference gpu_preference,
                 bool allow_inverted_surface,
                 std::optional<D3DFeatureLevel> max_feature_level) {
  ++instance_count_;

  if (!InitializeDisplay(gpu_preference, allow_inverted_surface,
                         max_feature_level)) {
    return;
  }

  if (!InitializeConfig()) {
    return;
  }

  if (!InitializeContexts()) {
    return;
  }

  is_valid_ = true;
}

Manager::~Manager() {
  CleanUp();
  --instance_count_;
}

bool Manager::InitializeDisplay(
    GpuPreference gpu_preference,
    bool allow_inverted_surface,
    std::optional<D3DFeatureLevel> max_feature_level) {
  // If the request for a low power GPU is provided,
  // we will attempt to select GPU explicitly, via ANGLE extension
  // that allows to specify the GPU to use via LUID.
  std::optional<LUID> luid = std::nullopt;
  switch (gpu_preference) {
    case GpuPreference::LowPowerPreference:
      luid = GetLowPowerGpuLuid();
      break;
    case GpuPreference::HighPerformancePreference:
      luid = GetHighPerformanceGpuLuid();
      break;
    case GpuPreference::NoPreference:
      break;
  }

  // EGL_ANGLE_surface_orientation and EGL_EXPERIMENTAL_PRESENT_PATH_FAST_ANGLE
  // are mutually exclusive on ANGLE's D3D11 backend: the orientation extension
  // is only advertised when present path fast is off, and SwapChain11 asserts
  // that a non-default orientation is never combined with it.
  //
  // Both avoid ANGLE's intermediate offscreen texture, so they are equivalent
  // in terms of allocations and presentation. They differ in how the default
  // framebuffer's Y axis is handled. Present path fast preserves OpenGL's
  // bottom-left origin and compensates by flipping, which forces any blit into
  // the swapchain through a full-screen shader pass because D3D11 cannot flip
  // during a copy. The inverted orientation instead exposes the D3D
  // backbuffer's top-left origin directly, so an unflipped blit can be a plain
  // copy or multisample resolve.
  const bool request_present_path_fast = !allow_inverted_surface;

  // Builds the preferred display attributes, which request ANGLE's D3D11
  // renderer. eglInitialize will only succeed with these attributes if the
  // hardware supports D3D11 Feature Level 10_0+.
  auto build_d3d11_attributes = [&](bool with_luid) {
    std::vector<EGLint> attributes = {
        EGL_PLATFORM_ANGLE_TYPE_ANGLE,
        EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE,

        // EGL_PLATFORM_ANGLE_ENABLE_AUTOMATIC_TRIM_ANGLE is an option that will
        // enable ANGLE to automatically call the IDXGIDevice3::Trim method on
        // behalf of the application when it gets suspended.
        EGL_PLATFORM_ANGLE_ENABLE_AUTOMATIC_TRIM_ANGLE,
        EGL_TRUE,
    };

    if (request_present_path_fast) {
      // This extension allows angle to render directly on a D3D swapchain
      // in the correct orientation on D3D11.
      attributes.push_back(EGL_EXPERIMENTAL_PRESENT_PATH_ANGLE);
      attributes.push_back(EGL_EXPERIMENTAL_PRESENT_PATH_FAST_ANGLE);
    }

    if (with_luid) {
      // Specify the LUID of the GPU to use.
      attributes.push_back(EGL_PLATFORM_ANGLE_D3D_LUID_HIGH_ANGLE);
      attributes.push_back(static_cast<EGLint>(luid->HighPart));
      attributes.push_back(EGL_PLATFORM_ANGLE_D3D_LUID_LOW_ANGLE);
      attributes.push_back(static_cast<EGLint>(luid->LowPart));
    }

    AppendMaxFeatureLevel(max_feature_level, attributes);

    attributes.push_back(EGL_NONE);
    return attributes;
  };

  // These are preferred display attributes and request ANGLE's D3D11
  // renderer (use only in case of valid LUID returned from above).
  const std::vector<EGLint> d3d11_display_attributes_with_luid =
      luid.has_value() ? build_d3d11_attributes(/*with_luid=*/true)
                       : std::vector<EGLint>{};

  const std::vector<EGLint> d3d11_display_attributes =
      build_d3d11_attributes(/*with_luid=*/false);

  // These are used to request ANGLE's D3D11 renderer, with D3D11 Feature
  // Level 9_3.
  const EGLint d3d11_fl_9_3_display_attributes[] = {
      EGL_PLATFORM_ANGLE_TYPE_ANGLE,
      EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE,
      EGL_PLATFORM_ANGLE_MAX_VERSION_MAJOR_ANGLE,
      9,
      EGL_PLATFORM_ANGLE_MAX_VERSION_MINOR_ANGLE,
      3,
      EGL_PLATFORM_ANGLE_ENABLE_AUTOMATIC_TRIM_ANGLE,
      EGL_TRUE,
      EGL_NONE,
  };

  // These attributes request D3D11 WARP (software rendering fallback) in case
  // hardware-backed D3D11 is unavailable.
  std::vector<EGLint> d3d11_warp_display_attributes = {
      EGL_PLATFORM_ANGLE_TYPE_ANGLE,
      EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE,
      EGL_PLATFORM_ANGLE_ENABLE_AUTOMATIC_TRIM_ANGLE,
      EGL_TRUE,
  };
  AppendMaxFeatureLevel(max_feature_level, d3d11_warp_display_attributes);
  d3d11_warp_display_attributes.push_back(EGL_NONE);

  std::vector<const EGLint*> display_attributes_configs;

  if (luid) {
    // If LUID value is present, obtain an adapter with that luid.
    display_attributes_configs.push_back(
        d3d11_display_attributes_with_luid.data());
  }
  display_attributes_configs.push_back(d3d11_display_attributes.data());
  display_attributes_configs.push_back(d3d11_fl_9_3_display_attributes);
  display_attributes_configs.push_back(d3d11_warp_display_attributes.data());

  PFNEGLGETPLATFORMDISPLAYEXTPROC egl_get_platform_display_EXT =
      reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
          ::eglGetProcAddress("eglGetPlatformDisplayEXT"));
  if (!egl_get_platform_display_EXT) {
    LogEGLError("eglGetPlatformDisplayEXT not available");
    return false;
  }

  // Attempt to initialize ANGLE's renderer in order of: D3D11, D3D11 Feature
  // Level 9_3 and finally D3D11 WARP.
  for (auto config : display_attributes_configs) {
    bool is_last = (config == display_attributes_configs.back());

    display_ = egl_get_platform_display_EXT(EGL_PLATFORM_ANGLE_ANGLE,
                                            EGL_DEFAULT_DISPLAY, config);

    if (display_ == EGL_NO_DISPLAY) {
      if (is_last) {
        LogEGLError("Failed to get a compatible EGLdisplay");
        return false;
      }

      // Try the next config.
      continue;
    }

    if (::eglInitialize(display_, nullptr, nullptr) == EGL_FALSE) {
      if (is_last) {
        LogEGLError("Failed to initialize EGL via ANGLE");
        return false;
      }

      // Try the next config.
      continue;
    }

    const char* extensions = ::eglQueryString(display_, EGL_EXTENSIONS);
    const bool has_surface_orientation =
        extensions != nullptr &&
        HasExtension(extensions, "EGL_ANGLE_surface_orientation");

    // Check what the display uses instead of what was requested. ANGLE caches
    // displays per process without considering the present path, so this can be
    // a display that another manager created with a different present path.
    present_path_fast_ = extensions != nullptr && !has_surface_orientation;

    if (allow_inverted_surface) {
      if (has_surface_orientation) {
        surface_orientation_ = EGL_SURFACE_ORIENTATION_INVERT_Y_ANGLE;
      } else {
        // Rendering stays correct because |surface_origin_is_top_left| will
        // report the default bottom-left origin, but the swapchain blit will
        // go through ANGLE's full-screen shader pass.
        FML_LOG(WARNING) << "EGL_ANGLE_surface_orientation is unavailable. "
                            "Falling back to a bottom-left surface origin.";
      }
    }

    return true;
  }

  FML_UNREACHABLE();
}

bool Manager::InitializeConfig() {
  const EGLint config_attributes[] = {EGL_RED_SIZE,   8, EGL_GREEN_SIZE,   8,
                                      EGL_BLUE_SIZE,  8, EGL_ALPHA_SIZE,   8,
                                      EGL_DEPTH_SIZE, 8, EGL_STENCIL_SIZE, 8,
                                      EGL_NONE};

  EGLint num_config = 0;

  EGLBoolean result =
      ::eglChooseConfig(display_, config_attributes, &config_, 1, &num_config);

  if (result == EGL_TRUE && num_config > 0) {
    return true;
  }

  LogEGLError("Failed to choose EGL config");
  return false;
}

bool Manager::InitializeContexts() {
  const EGLint gles3_context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3,
                                             EGL_NONE};
  const EGLint gles2_context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 2,
                                             EGL_NONE};

  // Attempt to create an OpenGL ES 3.0 context first (which enables UBOs and
  // other modern GLES3 features on ANGLE), falling back to OpenGL ES 2.0.
  const EGLint* context_attributes = gles3_context_attributes;
  EGLContext render_context =
      ::eglCreateContext(display_, config_, EGL_NO_CONTEXT, context_attributes);
  if (render_context == EGL_NO_CONTEXT) {
    // Clear out lingering error.
    ::eglGetError();
    context_attributes = gles2_context_attributes;
    render_context = ::eglCreateContext(display_, config_, EGL_NO_CONTEXT,
                                        context_attributes);
  }

  if (render_context == EGL_NO_CONTEXT) {
    LogEGLError("Failed to create EGL render context");
    return false;
  }

  auto const resource_context =
      ::eglCreateContext(display_, config_, render_context, context_attributes);
  if (resource_context == EGL_NO_CONTEXT) {
    LogEGLError("Failed to create EGL resource context");
    return false;
  }

  render_context_ = std::make_unique<Context>(display_, render_context);
  resource_context_ = std::make_unique<Context>(display_, resource_context);
  return true;
}

bool Manager::InitializeDevice() {
  const auto query_display_attrib_EXT =
      reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(
          ::eglGetProcAddress("eglQueryDisplayAttribEXT"));
  const auto query_device_attrib_EXT =
      reinterpret_cast<PFNEGLQUERYDEVICEATTRIBEXTPROC>(
          ::eglGetProcAddress("eglQueryDeviceAttribEXT"));

  if (query_display_attrib_EXT == nullptr ||
      query_device_attrib_EXT == nullptr) {
    return false;
  }

  EGLAttrib egl_device = 0;
  EGLAttrib angle_device = 0;

  auto result = query_display_attrib_EXT(display_, EGL_DEVICE_EXT, &egl_device);
  if (result != EGL_TRUE) {
    return false;
  }

  result = query_device_attrib_EXT(reinterpret_cast<EGLDeviceEXT>(egl_device),
                                   EGL_D3D11_DEVICE_ANGLE, &angle_device);
  if (result != EGL_TRUE) {
    return false;
  }

  resolved_device_ = reinterpret_cast<ID3D11Device*>(angle_device);
  return true;
}

void Manager::CleanUp() {
  EGLBoolean result = EGL_FALSE;

  // Needs to be reset before destroying the contexts.
  resolved_device_.Reset();

  // Needs to be reset before destroying the EGLDisplay.
  render_context_.reset();
  resource_context_.reset();

  if (display_ != EGL_NO_DISPLAY) {
    // Display is reused between instances so only terminate display
    // if destroying last instance
    if (instance_count_ == 1) {
      ::eglTerminate(display_);
    }
    display_ = EGL_NO_DISPLAY;
  }
}

bool Manager::IsValid() const {
  return is_valid_;
}

bool Manager::surface_origin_is_top_left() const {
  return surface_orientation_ == EGL_SURFACE_ORIENTATION_INVERT_Y_ANGLE;
}

std::unique_ptr<WindowSurface> Manager::CreateWindowSurface(HWND hwnd,
                                                            size_t width,
                                                            size_t height) {
  if (!hwnd || !is_valid_) {
    return nullptr;
  }

  // Disable ANGLE's automatic surface resizing and provide an explicit size.
  // The surface will need to be destroyed and re-created if the HWND is
  // resized.
  std::vector<EGLint> surface_attributes = {
      EGL_FIXED_SIZE_ANGLE,       EGL_TRUE,   EGL_WIDTH,
      static_cast<EGLint>(width), EGL_HEIGHT, static_cast<EGLint>(height),
  };

  if (surface_orientation_ != 0) {
    surface_attributes.push_back(EGL_SURFACE_ORIENTATION_ANGLE);
    surface_attributes.push_back(surface_orientation_);
  }

  surface_attributes.push_back(EGL_NONE);

  auto const surface = ::eglCreateWindowSurface(
      display_, config_, static_cast<EGLNativeWindowType>(hwnd),
      surface_attributes.data());
  if (surface == EGL_NO_SURFACE) {
    LogEGLError("Surface creation failed.");
    return nullptr;
  }

  return std::make_unique<WindowSurface>(display_, render_context_->GetHandle(),
                                         surface, width, height);
}

std::unique_ptr<WindowSurface> Manager::CreateCompositionSurface(
    std::shared_ptr<DirectCompositionTree> tree,
    size_t width,
    size_t height) {
  if (!tree || !is_valid_) {
    return nullptr;
  }

  // ANGLE flips window surfaces as it presents them, unless they are inverted.
  // It does not present wrapped textures, so OpenGL's row 0 is displayed at the
  // top. This is correct for inverted surfaces, and for present path fast as
  // ANGLE then flips while drawing. Otherwise, the content would be upside
  // down. EGL_SURFACE_ORIENTATION_ANGLE is not allowed on wrapped textures.
  if (!surface_origin_is_top_left() && !present_path_fast_) {
    FML_LOG(WARNING) << "Composition surfaces are not supported by this ANGLE "
                        "display.";
    return nullptr;
  }

  Microsoft::WRL::ComPtr<ID3D11Device> device;
  if (!GetDevice(&device)) {
    return nullptr;
  }

  Microsoft::WRL::ComPtr<ID3D10Multithread> multithread;
  Microsoft::WRL::ComPtr<IDXGIDevice> dxgi_device;
  Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
  Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
  if (FAILED(device.As(&multithread)) || FAILED(device.As(&dxgi_device)) ||
      FAILED(dxgi_device->GetAdapter(&adapter)) ||
      FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) {
    FML_LOG(ERROR) << "Failed to get the DXGI factory.";
    return nullptr;
  }

  // ANGLE's lock serializes its own use of the immediate context by the raster
  // and IO threads, but does not cover presents that bypass ANGLE.
  multithread->SetMultithreadProtected(TRUE);

  // Swapchains and textures cannot be empty, but views can.
  const UINT content_width = static_cast<UINT>(std::max<size_t>(width, 1));
  const UINT content_height = static_cast<UINT>(std::max<size_t>(height, 1));
  const EGLint attributes[] = {EGL_NONE};

  if (tree->content_type() == DirectCompositionTree::ContentType::kSurface) {
    auto composition_surface =
        tree->CreateSurface(content_width, content_height);
    if (!composition_surface) {
      return nullptr;
    }

    CD3D11_TEXTURE2D_DESC texture_desc(
        DXGI_FORMAT_B8G8R8A8_UNORM, content_width, content_height,
        /*arraySize=*/1, /*mipLevels=*/1,
        D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    HRESULT texture_result =
        device->CreateTexture2D(&texture_desc, nullptr, &texture);
    if (FAILED(texture_result)) {
      FML_LOG(ERROR) << "Failed to create the composition surface's texture: "
                     << std::hex << texture_result;
      return nullptr;
    }

    EGLSurface surface = CreateSurfaceFromHandle(
        EGL_D3D_TEXTURE_ANGLE, static_cast<EGLClientBuffer>(texture.Get()),
        attributes);
    if (surface == EGL_NO_SURFACE) {
      LogEGLError("Failed to wrap the composition surface's texture");
      return nullptr;
    }
    return std::make_unique<CompositionSurface>(
        display_, render_context_->GetHandle(), surface, std::move(texture),
        std::move(composition_surface), width, height);
  }

  DXGI_SWAP_CHAIN_DESC1 desc = {};
  desc.Width = content_width;
  desc.Height = content_height;
  desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  desc.SampleDesc.Count = 1;
  desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT | DXGI_USAGE_SHADER_INPUT;
  desc.BufferCount = 2;
  desc.Scaling = DXGI_SCALING_STRETCH;
  desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

  Microsoft::WRL::ComPtr<IDXGISwapChain1> swap_chain;
  HRESULT result = factory->CreateSwapChainForComposition(
      device.Get(), &desc, /*pRestrictToOutput=*/nullptr, &swap_chain);
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Failed to create the composition swapchain: " << std::hex
                   << result;
    return nullptr;
  }

  Microsoft::WRL::ComPtr<ID3D11Texture2D> back_buffer;
  result = swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer));
  if (FAILED(result)) {
    FML_LOG(ERROR) << "Failed to get the swapchain's back buffer: " << std::hex
                   << result;
    return nullptr;
  }

  EGLSurface surface = CreateSurfaceFromHandle(
      EGL_D3D_TEXTURE_ANGLE, static_cast<EGLClientBuffer>(back_buffer.Get()),
      attributes);
  if (surface == EGL_NO_SURFACE) {
    LogEGLError("Failed to wrap the composition swapchain's back buffer");
    return nullptr;
  }

  return std::make_unique<CompositionSurface>(
      display_, render_context_->GetHandle(), surface, std::move(swap_chain),
      width, height);
}

bool Manager::HasContextCurrent() {
  return ::eglGetCurrentContext() != EGL_NO_CONTEXT;
}

EGLSurface Manager::CreateSurfaceFromHandle(EGLenum handle_type,
                                            EGLClientBuffer handle,
                                            const EGLint* attributes) const {
  return ::eglCreatePbufferFromClientBuffer(display_, handle_type, handle,
                                            config_, attributes);
}

bool Manager::GetDevice(ID3D11Device** device) {
  if (!resolved_device_) {
    if (!InitializeDevice()) {
      return false;
    }
  }

  resolved_device_.CopyTo(device);
  return (resolved_device_ != nullptr);
}

Context* Manager::render_context() const {
  return render_context_.get();
}

Context* Manager::resource_context() const {
  return resource_context_.get();
}

std::optional<LUID> Manager::GetGpuLuidByPreference(
    DXGI_GPU_PREFERENCE preference) {
  Microsoft::WRL::ComPtr<IDXGIFactory1> factory1;
  HRESULT hr = ::CreateDXGIFactory1(IID_PPV_ARGS(&factory1));
  if (FAILED(hr)) {
    return std::nullopt;
  }

  Microsoft::WRL::ComPtr<IDXGIFactory6> factory6;
  hr = factory1->QueryInterface(IID_PPV_ARGS(&factory6));
  if (FAILED(hr)) {
    // No support for IDXGIFactory6, so we will not use the selected GPU.
    // We will follow with the default ANGLE selection.
    return std::nullopt;
  }

  Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
  hr = factory6->EnumAdapterByGpuPreference(0, preference,
                                            IID_PPV_ARGS(&adapter));
  if (FAILED(hr) || !adapter) {
    return std::nullopt;
  }

  // Get the LUID of the adapter.
  DXGI_ADAPTER_DESC desc;
  hr = adapter->GetDesc(&desc);
  if (FAILED(hr)) {
    return std::nullopt;
  }

  return desc.AdapterLuid;
}

std::optional<LUID> Manager::GetLowPowerGpuLuid() {
  return GetGpuLuidByPreference(DXGI_GPU_PREFERENCE_MINIMUM_POWER);
}

std::optional<LUID> Manager::GetHighPerformanceGpuLuid() {
  return GetGpuLuidByPreference(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE);
}

}  // namespace egl
}  // namespace flutter
