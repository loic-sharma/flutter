// Shows full-screen frames from a flip-model swapchain on the window or through
// DirectComposition, or from an IDCompositionSurface. See
// scripts/fullscreen_control.ps1.
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
using Microsoft::WRL::ComPtr;
int WINAPI WinMain(HINSTANCE i, HINSTANCE, LPSTR a, int) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const int sw = GetSystemMetrics(SM_CXSCREEN),
            sh = GetSystemMetrics(SM_CYSCREEN);
  bool dc = strstr(a, "dcomp") != nullptr;
  WNDCLASSW c{};
  c.lpfnWndProc = DefWindowProcW;
  c.hInstance = i;
  c.lpszClassName = L"ctl";
  RegisterClassW(&c);
  HWND h = CreateWindowExW(dc ? WS_EX_NOREDIRECTIONBITMAP : 0, L"ctl", L"ctl",
                           WS_POPUP | WS_VISIBLE, 0, 0, sw, sh, 0, 0, i, 0);
  SetForegroundWindow(h);
  auto has = [&](const char* k) { return strstr(a, k) != nullptr; };
  HWND top = h;
  if (has("child")) {
    h = CreateWindowExW(0, L"ctl", L"c", WS_CHILD | WS_VISIBLE, 0, 0, sw, sh,
                        top, 0, i, 0);
  }
  ComPtr<ID3D11Device> d;
  ComPtr<ID3D11DeviceContext> x;
  if (FAILED(D3D11CreateDevice(0, D3D_DRIVER_TYPE_HARDWARE, 0,
                               D3D11_CREATE_DEVICE_BGRA_SUPPORT, 0, 0,
                               D3D11_SDK_VERSION, &d, 0, &x)))
    return 1;
  ComPtr<IDXGIDevice> g;
  d.As(&g);
  ComPtr<IDXGIAdapter> ad;
  g->GetAdapter(&ad);
  ComPtr<IDXGIFactory2> f;
  ad->GetParent(IID_PPV_ARGS(&f));
  DXGI_SWAP_CHAIN_DESC1 s{};
  s.Width = sw;
  s.Height = sh;
  s.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  s.SampleDesc.Count = 1;
  s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  s.BufferCount = 2;
  s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
  s.AlphaMode =
      has("premul") ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
  ComPtr<IDXGISwapChain1> sc;
  ComPtr<IDCompositionDevice> dd;
  ComPtr<IDCompositionTarget> t;
  ComPtr<IDCompositionVisual> v;
  if (dc) {
    if (FAILED(f->CreateSwapChainForComposition(d.Get(), &s, 0, &sc))) return 2;
    DCompositionCreateDevice(g.Get(), IID_PPV_ARGS(&dd));
    dd->CreateTargetForHwnd(h, TRUE, &t);
    dd->CreateVisual(&v);
    v->SetContent(sc.Get());
    if (has("tree")) {
      ComPtr<IDCompositionVisual> root;
      dd->CreateVisual(&root);
      root->AddVisual(v.Get(), TRUE, 0);
      t->SetRoot(root.Get());
    } else
      t->SetRoot(v.Get());
    dd->Commit();
  } else if (FAILED(f->CreateSwapChainForHwnd(d.Get(), h, &s, 0, 0, &sc)))
    return 3;
  ComPtr<IDCompositionSurface> sf;
  if (has("surface")) {
    dd->CreateSurface(sw, sh, DXGI_FORMAT_B8G8R8A8_UNORM,
                      DXGI_ALPHA_MODE_IGNORE, &sf);
    v->SetContent(sf.Get());
    dd->Commit();
  }
  ComPtr<IDXGIOutput> out;
  ad->EnumOutputs(0, &out);
  LARGE_INTEGER q, fr;
  QueryPerformanceFrequency(&fr);
  std::map<UINT, LONGLONG> sent, shown;
  auto now = [&] {
    QueryPerformanceCounter(&q);
    return q.QuadPart;
  };
  LONGLONG t0 = now();
  for (int n = 0; now() - t0 < 9 * fr.QuadPart; n++) {
    MSG m;
    while (PeekMessage(&m, 0, 0, 0, PM_REMOVE)) DispatchMessage(&m);
    out->WaitForVBlank();
    LONGLONG w = now();
    while (now() - w < fr.QuadPart * 6 / 1000) {
    }
    float k[4] = {0.5f + 0.2f * sinf(n / 60.f), 0.5f, 0.5f, 1};
    ComPtr<ID3D11Texture2D> b;
    ComPtr<ID3D11RenderTargetView> r;
    POINT off;
    if (sf) {
      if (FAILED(sf->BeginDraw(0, IID_PPV_ARGS(&b), &off))) return 5;
      d->CreateRenderTargetView(b.Get(), 0, &r);
      x->ClearRenderTargetView(r.Get(), k);
      r.Reset();
      b.Reset();
      sf->EndDraw();
      dd->Commit();
      continue;
    }
    sc->GetBuffer(0, IID_PPV_ARGS(&b));
    d->CreateRenderTargetView(b.Get(), 0, &r);
    x->ClearRenderTargetView(r.Get(), k);
    LONGLONG p = now();
    sc->Present(0, 0);
    UINT c = 0;
    sc->GetLastPresentCount(&c);
    sent[c] = p;
    DXGI_FRAME_STATISTICS st{};
    if (SUCCEEDED(sc->GetFrameStatistics(&st)) && st.SyncQPCTime.QuadPart &&
        !shown.count(st.PresentCount))
      shown[st.PresentCount] = st.SyncQPCTime.QuadPart;
  }
  std::vector<double> l;
  for (auto& e : shown)
    if (sent.count(e.first))
      l.push_back((e.second - sent[e.first]) * 1000.0 / fr.QuadPart);
  std::sort(l.begin(), l.end());
  FILE* o = fopen("lat.txt", "w");
  if (l.size())
    fprintf(
        o,
        "present to screen: median %.1f ms, 5%% %.1f, 95%% %.1f, n %zu of %zu",
        l[l.size() / 2], l[l.size() / 20], l[l.size() * 19 / 20], l.size(),
        sent.size());
  else
    fprintf(o, "no frame statistics");
  fclose(o);
  return 0;
}
