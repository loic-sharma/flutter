#include "webview_platform_view.h"

#include <WebView2.h>
#include <wrl.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {

std::wstring Env(const wchar_t* name) {
  wchar_t value[2048];
  DWORD length = ::GetEnvironmentVariableW(name, value, 2048);
  return length > 0 && length < 2048 ? std::wstring(value, length) : L"";
}

void Log(const char* what, HRESULT result) {
  fprintf(stderr, "webview: %s 0x%08lx\n", what, result);
  fflush(stderr);
}

// The sync and webview scripts look for magenta.
const wchar_t kMagentaPage[] =
    LR"(<!doctype html><style>
html,body{margin:0;height:100%;background:#f0f;font:16px sans-serif;overflow:hidden}
#t{position:absolute;left:210px;top:20px}
#s{position:absolute;left:225px;top:80px;width:50px;height:50px;background:#fff;animation:r 1s linear infinite}
@keyframes r{to{transform:rotate(360deg)}}</style>
<div id=t>WebView2</div><div id=s></div>)";

// Reports input events. The input script looks for these.
const wchar_t kPage[] =
    LR"(<!doctype html><style>
body{margin:0;font:16px sans-serif;background:#eef;height:2000px}
#b{position:absolute;left:20px;top:20px;width:120px;height:40px}
#i{position:absolute;left:160px;top:20px;width:200px;height:34px;font-size:16px}
#d{position:absolute;left:20px;top:80px;width:120px;height:60px;background:#fc8;cursor:move}
#h{position:absolute;left:160px;top:80px;width:120px;height:60px;background:#8cf}
#h:hover{background:#c33}
#o{position:absolute;left:20px;top:160px;white-space:pre}</style>
<button id=b>Click me</button><input id=i placeholder="Type here"><div id=d>Drag me</div><div id=h>Hover me</div><div id=o>Scroll the page with the wheel</div>
<script>
const log=m=>{window.chrome.webview.postMessage(m);o.textContent=m};
b.onclick=()=>log('click');i.oninput=()=>log('input '+i.value);
b.ondblclick=()=>log('dblclick');
i.onfocus=()=>log('inputfocus');i.onblur=()=>log('inputblur');
let s=null;d.onmousedown=e=>{s=e.clientX};onmouseup=e=>{if(s!==null){log('drag '+(e.clientX-s));s=null}};
h.onmouseenter=()=>log('hover');h.onmouseleave=()=>log('unhover');
oncontextmenu=e=>{log('contextmenu');e.preventDefault()};
onscroll=()=>log('page '+Math.round(scrollY));onresize=()=>log('size '+innerWidth+'x'+innerHeight);
onkeydown=e=>{if(e.key.length>1)log('key '+e.key)};
log('ready '+innerWidth+'x'+innerHeight)</script>)";

std::map<PlatformViewId, class WebView*> g_views;

void LogFile(const std::string& message) {
  std::wstring path = Env(L"DEMO_LOG");
  if (path.empty()) return;
  FILE* file = nullptr;
  if (_wfopen_s(&file, path.c_str(), L"a") == 0) {
    fprintf(file, "%s\n", message.c_str());
    fclose(file);
  }
}

struct Context {
  FlutterDesktopEngineRef engine;
  FlutterDesktopViewControllerRef* controller;
} g_context;

class WebView : public std::enable_shared_from_this<WebView> {
 public:
  WebView(PlatformViewId id, const wchar_t* page, HWND parent, IUnknown* visual,
          FlutterDesktopViewControllerRef* controller)
      : id_(id),
        page_(page),
        parent_(parent),
        visual_(visual),
        flutter_(controller) {
    g_views[id] = this;
  }
  ~WebView() { g_views.erase(id_); }

  void Create() {
    // Callbacks can run after Flutter destroys the platform view.
    std::weak_ptr<WebView> weak = weak_from_this();
    const std::wstring data = Env(L"WV_DATA");
    HRESULT result = ::CreateCoreWebView2EnvironmentWithOptions(
        nullptr, data.empty() ? nullptr : data.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [weak](HRESULT result, ICoreWebView2Environment* environment) {
              if (auto self = weak.lock())
                self->OnEnvironment(result, environment);
              return S_OK;
            })
            .Get());
    if (FAILED(result)) Log("environment", result);
  }

  void Resize(int width, int height) {
    bounds_ = {0, 0, width, height};
    if (controller_) controller_->put_Bounds(bounds_);
  }

  void Focus(int direction) {
    // The web view may not have been created yet.
    pending_focus_ = !controller_;
    if (controller_)
      controller_->MoveFocus(
          static_cast<COREWEBVIEW2_MOVE_FOCUS_REASON>(direction));
  }

  void SendMouse(int kind, int keys, int data, POINT point) {
    if (!composition_) return;
    hovered_ = kind != WM_MOUSELEAVE;
    composition_->SendMouseInput(
        static_cast<COREWEBVIEW2_MOUSE_EVENT_KIND>(kind),
        static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(keys),
        static_cast<UINT32>(data), point);
    if (kind == WM_LBUTTONDOWN || kind == WM_RBUTTONDOWN ||
        kind == WM_MBUTTONDOWN)
      Focus(0);
    if (kind == WM_MOUSEMOVE) UpdateCursor();
  }

  void UpdateCursor() {
    HCURSOR cursor = nullptr;
    if (hovered_ && SUCCEEDED(composition_->get_Cursor(&cursor)) && cursor)
      ::SetCursor(cursor);
  }

  void Close() {
    if (composition_) composition_->put_RootVisualTarget(nullptr);
    if (controller_) controller_->Close();
    composition_.Reset();
    controller_.Reset();
  }

 private:
  void OnEnvironment(HRESULT result, ICoreWebView2Environment* environment) {
    ComPtr<ICoreWebView2Environment3> environment3;
    if (SUCCEEDED(result))
      result = environment->QueryInterface(IID_PPV_ARGS(&environment3));
    if (FAILED(result)) return Log("environment", result);
    std::weak_ptr<WebView> weak = weak_from_this();
    result = environment3->CreateCoreWebView2CompositionController(
        parent_,
        Callback<
            ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
            [weak](HRESULT result,
                   ICoreWebView2CompositionController* composition) {
              auto self = weak.lock();
              if (self) {
                self->OnController(result, composition);
              } else if (composition) {
                ComPtr<ICoreWebView2Controller> controller;
                if (SUCCEEDED(
                        composition->QueryInterface(IID_PPV_ARGS(&controller))))
                  controller->Close();
              }
              return S_OK;
            })
            .Get());
    if (FAILED(result)) Log("controller", result);
  }

  void OnController(HRESULT result,
                    ICoreWebView2CompositionController* composition) {
    if (FAILED(result)) return Log("controller", result);
    composition_ = composition;
    result = composition_.As(&controller_);
    if (SUCCEEDED(result))
      result = composition_->put_RootVisualTarget(visual_.Get());
    if (SUCCEEDED(result)) result = controller_->put_Bounds(bounds_);
    ComPtr<ICoreWebView2> webview;
    if (SUCCEEDED(result)) result = controller_->get_CoreWebView2(&webview);
    if (SUCCEEDED(result)) {
      std::weak_ptr<WebView> weak = weak_from_this();
      EventRegistrationToken token;
      composition_->add_CursorChanged(
          Callback<ICoreWebView2CursorChangedEventHandler>(
              [weak](ICoreWebView2CompositionController*, IUnknown*) {
                auto self = weak.lock();
                if (self && self->composition_) self->UpdateCursor();
                return S_OK;
              })
              .Get(),
          &token);
      auto on_focus = [weak](bool focused) {
        return Callback<ICoreWebView2FocusChangedEventHandler>(
            [weak, focused](ICoreWebView2Controller*, IUnknown*) {
              if (auto self = weak.lock()) {
                LogFile(std::string(focused ? "gotfocus " : "lostfocus ") +
                        std::to_string(self->id_));
                FlutterDesktopEngineOnPlatformViewFocusChanged(
                    g_context.engine, self->id_, focused);
              }
              return S_OK;
            });
      };
      controller_->add_GotFocus(on_focus(true).Get(), &token);
      controller_->add_LostFocus(on_focus(false).Get(), &token);
      webview->add_WebMessageReceived(
          Callback<ICoreWebView2WebMessageReceivedEventHandler>(
              [id = id_](ICoreWebView2*,
                         ICoreWebView2WebMessageReceivedEventArgs* args) {
                LPWSTR text = nullptr;
                if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
                  std::string out;
                  for (LPWSTR c = text; *c; ++c)
                    out += *c < 128 ? static_cast<char>(*c) : '?';
                  LogFile("web" + std::to_string(id) + " " + out);
                  ::CoTaskMemFree(text);
                }
                return S_OK;
              })
              .Get(),
          &token);
      if (pending_focus_) Focus(0);
      std::wstring url = Env(L"WV_URL");
      result = url.empty() ? webview->NavigateToString(page_)
                           : webview->Navigate(url.c_str());
    }
    Log("created", result);
    // The visual changed outside of a frame.
    if (*flutter_) FlutterDesktopViewControllerForceRedraw(*flutter_);
  }

  PlatformViewId id_;
  const wchar_t* page_;
  bool hovered_ = false;
  bool pending_focus_ = false;
  HWND parent_;
  ComPtr<IUnknown> visual_;
  FlutterDesktopViewControllerRef* flutter_;
  RECT bounds_ = {};
  ComPtr<ICoreWebView2CompositionController> composition_;
  ComPtr<ICoreWebView2Controller> controller_;
};

using Holder = std::shared_ptr<WebView>;

bool CreateWebView(const FlutterPlatformViewCreationParameters* parameters,
                   FlutterPlatformViewInstance* instance) {
  auto holder = new Holder(std::make_shared<WebView>(
      parameters->platform_view_id,
      strcmp(parameters->platform_view_type, "webview-magenta") == 0
          ? kMagentaPage
          : kPage,
      parameters->parent_window, parameters->visual,
      static_cast<FlutterDesktopViewControllerRef*>(parameters->user_data)));
  (*holder)->Create();
  instance->user_data = holder;
  instance->resize = [](void* data, int width, int height) {
    (*static_cast<Holder*>(data))->Resize(width, height);
  };
  instance->focus = [](void* data,
                       FlutterDesktopPlatformViewFocusDirection direction) {
    (*static_cast<Holder*>(data))->Focus(direction);
  };
  instance->destroy = [](void* data) {
    auto holder = static_cast<Holder*>(data);
    (*holder)->Close();
    delete holder;
  };
  return true;
}

}  // namespace

void RegisterWebView(FlutterDesktopEngineRef engine,
                     FlutterDesktopViewControllerRef* controller) {
  for (const char* type : {"webview", "webview-magenta"}) {
    FlutterDesktopEngineRegisterPlatformViewType(
        engine, type,
        {sizeof(FlutterPlatformViewTypeEntry), CreateWebView, controller});
  }
  g_context = {engine, controller};
  FlutterDesktopMessengerSetCallback(
      FlutterDesktopEngineGetMessenger(engine), "demo/mouse",
      [](FlutterDesktopMessengerRef messenger,
         const FlutterDesktopMessage* message, void*) {
        int32_t v[6];
        if (message->message_size == sizeof(v)) {
          memcpy(v, message->message, sizeof(v));
          auto view = g_views.find(v[0]);
          if (view != g_views.end())
            view->second->SendMouse(v[1], v[2], v[3], POINT{v[4], v[5]});
        }
        FlutterDesktopMessengerSendResponse(messenger, message->response_handle,
                                            nullptr, 0);
      },
      nullptr);
}
