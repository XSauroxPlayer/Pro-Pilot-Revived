/* Shows the game's 640x480 picture scaled into its window.
   Pro Pilot draws its 3D view and cockpit into a 640x480 DIB section (8 bits, the "GFXCDSSurface" of its window
   mode) and copies it to its window with BitBlt, one to one. Its window is fixed at 640x480: tiny on today's
   monitors. Here the game's BitBlt calls on its main window are caught: the pixels go into our 640x480 frame, and a
   thread of ours shows that frame scaled (aspect kept) with Direct3D 11, or GDI when there is no Direct3D 11.
   The game keeps believing that the client area of its window is 640x480: the user32 functions it reads the window
   and the mouse with are hooked in Flight.exe and answer in its coordinates, and its own moves and resizes of the
   main window are ignored: we place it ourselves, as a normal (resizable) window or borderless over the whole
   monitor (the menu bar stays). The game's own full screen (DirectDraw, a display mode change) is patched out
   (game.c): its menu command "A tutto schermo", Alt+Enter and maximize switch ours. */
#define COBJMACROS
#include "port.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <stdlib.h>
#include <math.h>

#define VW 640
#define VH 480

enum { FILTER_SHARP, FILTER_SMOOTH, FILTER_NEAREST };

static struct {
    double scale;               /* window size in multiples of 640x480; 0 = the largest whole one that fits */
    int filter;
    BOOL gpu;
    BOOL fullscreen;            /* at start; Alt+Enter writes the new state back */
} cfg = { 0, FILTER_SHARP, TRUE, FALSE };

static HWND g_hwnd;                     /* the game's main window (class "Flight") */
static WNDPROC g_game_proc;
static BOOL g_full;                     /* our placement: borderless over the monitor */
static BOOL g_placed;                   /* placed at least once */
static BOOL g_placing;                  /* we are moving the window ourselves */
static RECT g_window_rect;              /* window placement to go back to after full screen */
static RECT g_dst;                      /* picture rect in real client coordinates */
static DWORD g_frame[VW * VH];          /* the game's picture, BGRA */
static CRITICAL_SECTION g_lock;         /* g_frame, g_dst */
static HANDLE g_wake;                   /* set when there is something to show */
static volatile LONG g_dirty, g_blits, g_presents;

static HWND (WINAPI *real_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static LONG (WINAPI *real_SetWindowLongA)(HWND, int, LONG);
static BOOL (WINAPI *real_SetWindowPlacement)(HWND, const WINDOWPLACEMENT *);
static BOOL (WINAPI *real_ShowWindow)(HWND, int);
static BOOL (WINAPI *real_GetClientRect)(HWND, RECT *);
static BOOL (WINAPI *real_ScreenToClient)(HWND, POINT *);
static BOOL (WINAPI *real_ClientToScreen)(HWND, POINT *);
static BOOL (WINAPI *real_InvalidateRect)(HWND, const RECT *, BOOL);
static BOOL (WINAPI *real_RedrawWindow)(HWND, const RECT *, HRGN, UINT);
static HWND (WINAPI *real_FindWindowA)(LPCSTR, LPCSTR);
static BOOL (WINAPI *real_PeekMessageA)(MSG *, HWND, UINT, UINT, UINT);
static BOOL (WINAPI *real_GetMessageA)(MSG *, HWND, UINT, UINT);
static int (WINAPI *real_FillRect)(HDC, const RECT *, HBRUSH);
static BOOL (WINAPI *real_BitBlt)(HDC, int, int, int, int, HDC, int, int, DWORD);
static BOOL (WINAPI *real_StretchBlt)(HDC, int, int, int, int, HDC, int, int, int, int, DWORD);
static BOOL (WINAPI *real_TextOutA)(HDC, int, int, LPCSTR, int);
static BOOL (WINAPI *real_ExtTextOutA)(HDC, int, int, UINT, const RECT *, LPCSTR, UINT, const INT *);
static HBITMAP (WINAPI *real_CreateDIBSection)(HDC, const BITMAPINFO *, UINT, void **, HANDLE, DWORD);

void present_config(void)
{
    InitializeCriticalSection(&g_lock);
    char buf[32];
    GetPrivateProfileStringA("display", "window_scale", "auto", buf, sizeof buf, g_ini);
    cfg.scale = atof(buf);
    if (cfg.scale < 1 || cfg.scale > 16) cfg.scale = 0;
    GetPrivateProfileStringA("display", "filter", "sharp", buf, sizeof buf, g_ini);
    cfg.filter = !lstrcmpiA(buf, "smooth") ? FILTER_SMOOTH : !lstrcmpiA(buf, "nearest") ? FILTER_NEAREST : FILTER_SHARP;
    GetPrivateProfileStringA("display", "renderer", "gpu", buf, sizeof buf, g_ini);
    cfg.gpu = lstrcmpiA(buf, "gdi") != 0;
    cfg.fullscreen = GetPrivateProfileIntA("display", "fullscreen", 0, g_ini) != 0;
    g_full = cfg.fullscreen;
    log_line("display: %s, window scale %s, filter %s, %s", g_full ? "full screen" : "window", cfg.scale ? fmt("%.2f", cfg.scale) : "auto",
             cfg.filter == FILTER_SMOOTH ? "smooth" : cfg.filter == FILTER_NEAREST ? "nearest" : "sharp",
             cfg.gpu ? "Direct3D 11" : "GDI");
}

HWND present_window(void) { return g_hwnd; }

/* ---- geometry ---- */

static void fit_picture(void)
{
    RECT rc;
    real_GetClientRect(g_hwnd, &rc);
    int aw = rc.right, ah = rc.bottom, w, h;
    if (aw * VH > ah * VW) {
        h = ah;
        w = ah * VW / VH;
    } else {
        w = aw;
        h = aw * VH / VW;
    }
    EnterCriticalSection(&g_lock);
    SetRect(&g_dst, (aw - w) / 2, (ah - h) / 2, (aw - w) / 2 + w, (ah - h) / 2 + h);
    LeaveCriticalSection(&g_lock);
}

/* the window size for a client of scale * 640x480, the largest whole scale that fits the work area when 0 */
static void window_size(const RECT *work, DWORD style, BOOL menu, int *w, int *h)
{
    RECT nc = { 0, 0, 0, 0 };
    AdjustWindowRectEx(&nc, style, menu, 0);
    int ncw = nc.right - nc.left, nch = nc.bottom - nc.top;
    int fw = work->right - work->left - ncw, fh = work->bottom - work->top - nch;
    double k = cfg.scale;
    if (!k) {
        k = floor(min((double)fw / VW, (double)fh / VH));
        if (k < 1) k = min((double)fw / VW, (double)fh / VH);
    }
    int cw = (int)(VW * k + 0.5), ch = (int)(VH * k + 0.5);
    if (cw > fw || ch > fh) { /* too big for this monitor: the largest 4:3 that fits */
        double f = min((double)fw / cw, (double)fh / ch);
        cw = (int)(cw * f);
        ch = (int)(ch * f);
    }
    *w = cw + ncw;
    *h = ch + nch;
}

static void place_window(void)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    BOOL menu = GetMenu(g_hwnd) != NULL;
    g_placing = TRUE;
    if (IsZoomed(g_hwnd)) real_ShowWindow(g_hwnd, SW_RESTORE);
    if (g_full) {
        if (g_placed && !IsIconic(g_hwnd)) GetWindowRect(g_hwnd, &g_window_rect);
        RECT m = mi.rcMonitor;
        real_SetWindowLongA(g_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN | WS_SYSMENU | WS_MINIMIZEBOX);
        real_SetWindowLongA(g_hwnd, GWL_EXSTYLE, GetWindowLongA(g_hwnd, GWL_EXSTYLE) &
                            ~(WS_EX_TOPMOST | WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE));
        real_SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top,
                          SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN;
        real_SetWindowLongA(g_hwnd, GWL_STYLE, style);
        real_SetWindowLongA(g_hwnd, GWL_EXSTYLE, GetWindowLongA(g_hwnd, GWL_EXSTYLE) & ~WS_EX_TOPMOST);
        RECT r = g_window_rect;
        if (IsRectEmpty(&r)) {
            RECT work = mi.rcWork;
            int w, h;
            window_size(&work, style, menu, &w, &h);
            SetRect(&r, work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, 0, 0);
            r.right = r.left + w;
            r.bottom = r.top + h;
            g_window_rect = r;
        }
        real_SetWindowPos(g_hwnd, HWND_NOTOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top,
                          SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
    g_placing = FALSE;
    g_placed = TRUE;
    fit_picture();
    RECT rc;
    real_GetClientRect(g_hwnd, &rc);
    log_line("window: %s, client %ldx%ld, picture %s", g_full ? "full screen" : "window", rc.right, rc.bottom, fmt_rect(&g_dst));
}

static void request_show(void);

/* the first placement, once the game has set its window up */
static void place_first(void)
{
    if (g_hwnd && !g_placed) place_window();
}

/* "A tutto schermo", Alt+Enter, maximize: our full screen <-> window; the setting is kept for the next start */
static void toggle_fullscreen(void)
{
    g_full = !g_full;
    log_line("full screen %s", g_full ? "on" : "off");
    place_window();
    WritePrivateProfileStringA("display", "fullscreen", g_full ? "1" : "0", g_ini);
    request_show();
}

static LONG floor_div(LONGLONG a, LONGLONG b) { return (LONG)(a >= 0 ? a / b : -((-a + b - 1) / b)); }

POINT present_to_virtual(POINT c)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT v = { c.x, c.y };
    if (dw > 0 && dh > 0) {
        v.x = floor_div((LONGLONG)(c.x - g_dst.left) * VW, dw);
        v.y = floor_div((LONGLONG)(c.y - g_dst.top) * VH, dh);
    }
    return v;
}

/* the first real pixel that present_to_virtual turns into v */
POINT present_to_real(POINT v)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT c = { v.x, v.y };
    if (dw > 0 && dh > 0) {
        c.x = g_dst.left - floor_div(-(LONGLONG)v.x * dw, VW);
        c.y = g_dst.top - floor_div(-(LONGLONG)v.y * dh, VH);
    }
    return c;
}

/* ---- Direct3D 11 ---- */

static const char shader_src[] =
    "cbuffer c : register(b0) { float2 tex_size; float2 scale; int filter; int3 pad; };\n"
    "Texture2D tex : register(t0);\n"
    "SamplerState smp_linear : register(s0);\n"
    "SamplerState smp_point : register(s1);\n"
    "struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "V vs(uint id : SV_VertexID) {\n"
    "    V o; float2 t = float2(id & 1, id >> 1);\n"
    "    o.pos = float4(t.x * 2 - 1, 1 - t.y * 2, 0, 1); o.uv = t; return o;\n"
    "}\n"
    /* sharp bilinear: each texel stays a flat square, only the border pixels between texels are blended */
    "float4 ps(V i) : SV_Target {\n"
    "    if (filter == 1) return float4(tex.Sample(smp_linear, i.uv).rgb, 1);\n"
    "    if (filter == 2) return float4(tex.Sample(smp_point, i.uv).rgb, 1);\n"
    "    float2 texel = i.uv * tex_size;\n"
    "    float2 d = frac(texel) - 0.5;\n"
    "    float2 range = 0.5 - 0.5 / scale;\n"
    "    float2 f = (d - clamp(d, -range, range)) * scale + 0.5;\n"
    "    return float4(tex.Sample(smp_linear, (floor(texel) + f) / tex_size).rgb, 1);\n"
    "}\n";

typedef struct { float tex_w, tex_h, scale_x, scale_y; int filter, pad[3]; } Consts;

static struct {
    BOOL failed;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGIFactory2 *factory;
    IDXGISwapChain1 *swap;
    ID3D11RenderTargetView *rtv;
    int swap_w, swap_h;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11SamplerState *smp[2];
    ID3D11Buffer *cbuf;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
} gpu;

static ID3DBlob *compile(pD3DCompile fn, const char *entry, const char *profile)
{
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = fn(shader_src, sizeof shader_src - 1, "present.hlsl", NULL, NULL, entry, profile,
                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) log_line("GPU: shader %s does not compile: %s", entry, err ? (char *)ID3D10Blob_GetBufferPointer(err) : "?");
    if (err) ID3D10Blob_Release(err);
    return SUCCEEDED(hr) ? code : NULL;
}

static BOOL gpu_setup(void)
{
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 }, got;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                   ARRAYSIZE(levels), D3D11_SDK_VERSION, &gpu.dev, &got, &gpu.ctx);
    if (FAILED(hr)) {
        log_line("GPU: no Direct3D 11 device (0x%08lx)", (unsigned long)hr);
        return FALSE;
    }
    IDXGIDevice *dxdev = NULL;
    IDXGIAdapter *adapter = NULL;
    DXGI_ADAPTER_DESC ad = { 0 };
    if (SUCCEEDED(ID3D11Device_QueryInterface(gpu.dev, &IID_IDXGIDevice, (void **)&dxdev)) &&
        SUCCEEDED(IDXGIDevice_GetAdapter(dxdev, &adapter))) {
        IDXGIAdapter_GetDesc(adapter, &ad);
        IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&gpu.factory);
    }
    if (adapter) IDXGIAdapter_Release(adapter);
    if (dxdev) IDXGIDevice_Release(dxdev);
    if (!gpu.factory) return FALSE;

    HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
    pD3DCompile fn = m ? (pD3DCompile)(void *)GetProcAddress(m, "D3DCompile") : NULL;
    if (!fn) {
        log_line("GPU: d3dcompiler_47.dll not available");
        return FALSE;
    }
    ID3DBlob *vs = compile(fn, "vs", "vs_4_0"), *ps = compile(fn, "ps", "ps_4_0");
    BOOL ok = vs && ps &&
              SUCCEEDED(ID3D11Device_CreateVertexShader(gpu.dev, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, &gpu.vs)) &&
              SUCCEEDED(ID3D11Device_CreatePixelShader(gpu.dev, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, &gpu.ps));
    if (vs) ID3D10Blob_Release(vs);
    if (ps) ID3D10Blob_Release(ps);
    if (!ok) return FALSE;

    for (int i = 0; i < 2; i++) {
        D3D11_SAMPLER_DESC sd = { i ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP,
                                  D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_NEVER, { 0 }, 0, D3D11_FLOAT32_MAX };
        if (FAILED(ID3D11Device_CreateSamplerState(gpu.dev, &sd, &gpu.smp[i]))) return FALSE;
    }
    D3D11_BUFFER_DESC bd = { sizeof(Consts), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    if (FAILED(ID3D11Device_CreateBuffer(gpu.dev, &bd, NULL, &gpu.cbuf))) return FALSE;
    D3D11_TEXTURE2D_DESC td = { VW, VH, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
    if (FAILED(ID3D11Device_CreateTexture2D(gpu.dev, &td, NULL, &gpu.tex)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(gpu.dev, (ID3D11Resource *)gpu.tex, NULL, &gpu.srv)))
        return FALSE;
    log_line("GPU: %ls, feature level %x", ad.Description, got);
    return TRUE;
}

static BOOL gpu_ready(void)
{
    if (gpu.dev && gpu.srv) return TRUE;
    if (gpu.failed || !cfg.gpu) return FALSE;
    if (!gpu_setup()) {
        log_line("GPU: setup failed: showing frames with GDI");
        gpu.failed = TRUE;
        return FALSE;
    }
    return TRUE;
}

static BOOL swap_ready(int w, int h)
{
    if (!gpu.swap) {
        DXGI_SWAP_CHAIN_DESC1 d = { w, h, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2,
                                    DXGI_SCALING_NONE, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_ALPHA_MODE_IGNORE, 0 };
        HRESULT hr = IDXGIFactory2_CreateSwapChainForHwnd(gpu.factory, (IUnknown *)gpu.dev, g_hwnd, &d, NULL, NULL, &gpu.swap);
        if (FAILED(hr)) {
            log_line("GPU: no swap chain (0x%08lx): showing frames with GDI", (unsigned long)hr);
            gpu.failed = TRUE;
            return FALSE;
        }
        IDXGIFactory2_MakeWindowAssociation(gpu.factory, g_hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    } else if (w != gpu.swap_w || h != gpu.swap_h) {
        if (gpu.rtv) ID3D11RenderTargetView_Release(gpu.rtv);
        gpu.rtv = NULL;
        ID3D11DeviceContext_OMSetRenderTargets(gpu.ctx, 0, NULL, NULL);
        IDXGISwapChain1_ResizeBuffers(gpu.swap, 0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    }
    gpu.swap_w = w;
    gpu.swap_h = h;
    if (!gpu.rtv) {
        ID3D11Texture2D *bb = NULL;
        IDXGISwapChain1_GetBuffer(gpu.swap, 0, &IID_ID3D11Texture2D, (void **)&bb);
        if (bb) {
            ID3D11Device_CreateRenderTargetView(gpu.dev, (ID3D11Resource *)bb, NULL, &gpu.rtv);
            ID3D11Texture2D_Release(bb);
        }
    }
    return gpu.rtv != NULL;
}

static BOOL gpu_show(const RECT *client)
{
    if (!gpu_ready() || !swap_ready(client->right, client->bottom)) return FALSE;
    EnterCriticalSection(&g_lock);
    ID3D11DeviceContext_UpdateSubresource(gpu.ctx, (ID3D11Resource *)gpu.tex, 0, NULL, g_frame, VW * 4, 0);
    RECT dst = g_dst;
    LeaveCriticalSection(&g_lock);
    int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    Consts c = { (float)VW, (float)VH, (float)dw / VW, (float)dh / VH, cfg.filter };
    if (cfg.filter == FILTER_SHARP && (dw < VW || dh < VH)) c.filter = FILTER_SMOOTH; /* shrinking: average */
    ID3D11DeviceContext_UpdateSubresource(gpu.ctx, (ID3D11Resource *)gpu.cbuf, 0, NULL, &c, 0, 0);
    static const float black[4] = { 0, 0, 0, 1 };
    ID3D11DeviceContext_OMSetRenderTargets(gpu.ctx, 1, &gpu.rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(gpu.ctx, gpu.rtv, black);
    D3D11_VIEWPORT vp = { (float)dst.left, (float)dst.top, (float)dw, (float)dh, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(gpu.ctx, 1, &vp);
    ID3D11DeviceContext_IASetPrimitiveTopology(gpu.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_IASetInputLayout(gpu.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gpu.ctx, gpu.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(gpu.ctx, gpu.ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(gpu.ctx, 0, 1, &gpu.cbuf);
    ID3D11DeviceContext_PSSetSamplers(gpu.ctx, 0, 2, gpu.smp);
    ID3D11DeviceContext_PSSetShaderResources(gpu.ctx, 0, 1, &gpu.srv);
    ID3D11DeviceContext_Draw(gpu.ctx, 4, 0);
    HRESULT hr = IDXGISwapChain1_Present(gpu.swap, 1, 0); /* waits for the vsync: on our thread only */
    if (FAILED(hr)) log_once("GPU: Present failed (0x%08lx)", (unsigned long)hr);
    return TRUE;
}

static void gdi_show(const RECT *rc)
{
    HDC dc = GetDCEx(g_hwnd, NULL, DCX_CACHE | DCX_CLIPSIBLINGS);
    if (!dc) return;
    EnterCriticalSection(&g_lock);
    RECT dst = g_dst;
    HBRUSH black = GetStockObject(BLACK_BRUSH);
    RECT bars[4] = {
        { 0, 0, rc->right, dst.top }, { 0, dst.bottom, rc->right, rc->bottom },
        { 0, dst.top, dst.left, dst.bottom }, { dst.right, dst.top, rc->right, dst.bottom },
    };
    for (int i = 0; i < 4; i++) if (!IsRectEmpty(&bars[i])) real_FillRect(dc, &bars[i], black);
    SetStretchBltMode(dc, cfg.filter == FILTER_NEAREST ? COLORONCOLOR : HALFTONE);
    SetBrushOrgEx(dc, 0, 0, NULL);
    BITMAPINFOHEADER bi = { sizeof bi, VW, -VH, 1, 32, BI_RGB };
    StretchDIBits(dc, dst.left, dst.top, dst.right - dst.left, dst.bottom - dst.top, 0, 0, VW, VH, g_frame,
                  (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
    LeaveCriticalSection(&g_lock);
    ReleaseDC(g_hwnd, dc);
}

static void show(void)
{
    if (!g_hwnd || !IsWindow(g_hwnd) || IsIconic(g_hwnd)) return;
    RECT rc;
    real_GetClientRect(g_hwnd, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    static RECT last_client;
    if (!EqualRect(&rc, &last_client)) {
        last_client = rc;
        fit_picture();
    }
    if (!gpu_show(&rc)) gdi_show(&rc);
    g_presents++;
}

static void request_show(void)
{
    InterlockedExchange(&g_dirty, 1);
    if (g_wake) SetEvent(g_wake);
}

/* Tests: with PP_SHOTS=n in the environment, every n seconds the frame is saved as shots\<ms>.bmp next to the game,
   so tests see the game even when its window is covered. */
static void save_shot_if_due(void)
{
    static DWORD every, next;
    if (!every) {
        char v[16];
        every = GetEnvironmentVariableA("PP_SHOTS", v, sizeof v) ? max(1, atoi(v)) * 1000 : MAXDWORD;
        next = GetTickCount() + every;
    }
    if (every == MAXDWORD || GetTickCount() < next) return;
    next = GetTickCount() + every;
    char path[MAX_PATH];
    wsprintfA(path, "%s\\shots", g_game_dir);
    CreateDirectoryA(path, NULL);
    wsprintfA(path + lstrlenA(path), "\\%06lu.bmp", log_ms());
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    BITMAPINFOHEADER ih = { sizeof ih, VW, -VH, 1, 32, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof ih + VW * VH * 4, 0, 0, sizeof fh + sizeof ih };
    DWORD n;
    WriteFile(f, &fh, sizeof fh, &n, NULL);
    WriteFile(f, &ih, sizeof ih, &n, NULL);
    EnterCriticalSection(&g_lock);
    WriteFile(f, g_frame, VW * VH * 4, &n, NULL);
    LeaveCriticalSection(&g_lock);
    CloseHandle(f);
}

static DWORD WINAPI present_thread(void *arg)
{
    LARGE_INTEGER freq, start, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    for (;;) {
        WaitForSingleObject(g_wake, 500);
        if (InterlockedExchange(&g_dirty, 0)) {
            show();
            save_shot_if_due();
        }
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart >= 2 * freq.QuadPart) {
            log_debug("2 s: %ld blits to the window, %ld frames shown", InterlockedExchange(&g_blits, 0),
                      InterlockedExchange(&g_presents, 0));
            start = now;
        }
    }
}

/* ---- the game's drawing on its window ---- */

static BOOL is_game(HWND h) { return g_hwnd && h == g_hwnd; }
static BOOL is_game_dc(HDC dc) { return g_hwnd && dc && WindowFromDC(dc) == g_hwnd; }

/* GetObject does not tell whether a DIB section is top-down (biHeight comes back positive): the game's
   CreateDIBSection calls note the ones that are (the game's 640x480 surfaces are). */
static HBITMAP g_top_down[64];
static LONG g_top_down_next;

static HBITMAP WINAPI my_CreateDIBSection(HDC dc, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE sec, DWORD off)
{
    HBITMAP b = real_CreateDIBSection(dc, bi, usage, bits, sec, off);
    if (b && bi && bi->bmiHeader.biHeight < 0)
        g_top_down[InterlockedIncrement(&g_top_down_next) % ARRAYSIZE(g_top_down)] = b;
    return b;
}

static BOOL is_top_down(HGDIOBJ b)
{
    for (int i = 0; i < ARRAYSIZE(g_top_down); i++)
        if (g_top_down[i] == b) return TRUE;
    return FALSE;
}

/* Copies a rect of the DIB section selected in src (at sx, sy) into the frame at x, y. */
static BOOL copy_from_dib(int x, int y, int w, int h, HDC src, int sx, int sy)
{
    DIBSECTION ds;
    HGDIOBJ bmp = GetCurrentObject(src, OBJ_BITMAP);
    if (!bmp || GetObjectA(bmp, sizeof ds, &ds) != sizeof ds || !ds.dsBm.bmBits) return FALSE;
    int bpp = ds.dsBm.bmBitsPixel, bw = ds.dsBm.bmWidth, bh = ds.dsBm.bmHeight, pitch = ds.dsBm.bmWidthBytes;
    BOOL bottom_up = !is_top_down(bmp);
    /* clip to the source bitmap and to the frame */
    if (sx < 0) { x -= sx; w += sx; sx = 0; }
    if (sy < 0) { y -= sy; h += sy; sy = 0; }
    if (x < 0) { sx -= x; w += x; x = 0; }
    if (y < 0) { sy -= y; h += y; y = 0; }
    w = min(w, min(bw - sx, VW - x));
    h = min(h, min(bh - sy, VH - y));
    if (w <= 0 || h <= 0) return TRUE;
    DWORD lut[256];
    if (bpp <= 8) {
        RGBQUAD q[256];
        UINT n = GetDIBColorTable(src, 0, 256, q);
        for (UINT i = 0; i < 256; i++)
            lut[i] = i < n ? 0xFF000000 | q[i].rgbRed << 16 | q[i].rgbGreen << 8 | q[i].rgbBlue : 0xFF000000;
    }
    for (int row = 0; row < h; row++) {
        int srow = sy + row;
        const BYTE *s = (const BYTE *)ds.dsBm.bmBits + (size_t)(bottom_up ? bh - 1 - srow : srow) * pitch;
        DWORD *d = g_frame + (size_t)(y + row) * VW + x;
        switch (bpp) {
        case 8:
            for (int i = 0; i < w; i++) d[i] = lut[s[sx + i]];
            break;
        case 16: {
            const WORD *p = (const WORD *)s + sx;
            BOOL is565 = ds.dsBmih.biCompression == BI_BITFIELDS && ds.dsBitfields[1] == 0x07E0;
            for (int i = 0; i < w; i++) {
                DWORD v = p[i], r5 = is565 ? v >> 11 : (v >> 10) & 31, g = is565 ? (v >> 5) & 63 : ((v >> 5) & 31) << 1, b5 = v & 31;
                d[i] = 0xFF000000 | (r5 << 19 | (r5 >> 2) << 16) | (g << 10 | (g >> 4) << 8) | (b5 << 3 | b5 >> 2);
            }
            break;
        }
        case 24:
            for (int i = 0; i < w; i++) {
                const BYTE *p = s + (sx + i) * 3;
                d[i] = 0xFF000000 | p[2] << 16 | p[1] << 8 | p[0];
            }
            break;
        case 32:
            for (int i = 0; i < w; i++) d[i] = 0xFF000000 | ((const DWORD *)s)[sx + i];
            break;
        default:
            log_once("present: %d-bit source bitmap not supported", bpp);
            return FALSE;
        }
    }
    return TRUE;
}

static void fill_frame(int x, int y, int w, int h, DWORD color)
{
    RECT r = { x, y, x + w, y + h }, all = { 0, 0, VW, VH };
    if (!IntersectRect(&r, &r, &all)) return;
    for (int row = r.top; row < r.bottom; row++)
        for (int i = r.left; i < r.right; i++) g_frame[row * VW + i] = color;
}

static BOOL WINAPI my_BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop)
{
    if (!is_game_dc(dst)) return real_BitBlt(dst, x, y, w, h, src, sx, sy, rop);
    BOOL ok = TRUE;
    EnterCriticalSection(&g_lock);
    if (rop == BLACKNESS) fill_frame(x, y, w, h, 0xFF000000);
    else if (rop == WHITENESS) fill_frame(x, y, w, h, 0xFFFFFFFF);
    else if (rop == SRCCOPY && src) ok = copy_from_dib(x, y, w, h, src, sx, sy);
    else ok = FALSE;
    LeaveCriticalSection(&g_lock);
    if (!ok) log_once("BitBlt on the game window not shown: rop 0x%lx, source %p (from %s)", rop, src, caller_of(_ReturnAddress()));
    InterlockedIncrement(&g_blits);
    request_show();
    return TRUE;
}

static BOOL WINAPI my_StretchBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, DWORD rop)
{
    if (is_game_dc(dst)) log_once("StretchBlt on the game window %d,%d %dx%d from %dx%d (from %s)", x, y, w, h, sw, sh, caller_of(_ReturnAddress()));
    return real_StretchBlt(dst, x, y, w, h, src, sx, sy, sw, sh, rop);
}

static int WINAPI my_FillRect(HDC dc, const RECT *r, HBRUSH br)
{
    if (!is_game_dc(dc)) return real_FillRect(dc, r, br);
    LOGBRUSH lb;
    DWORD color = 0xFF000000;
    if ((ULONG_PTR)br <= 31) color |= GetSysColor((int)(ULONG_PTR)br - 1);
    else if (GetObjectA(br, sizeof lb, &lb) == sizeof lb) color |= lb.lbColor;
    color = (color & 0xFF00FF00) | (color & 0xFF) << 16 | (color >> 16 & 0xFF); /* COLORREF is 0x00BBGGRR */
    EnterCriticalSection(&g_lock);
    fill_frame(r->left, r->top, r->right - r->left, r->bottom - r->top, color);
    LeaveCriticalSection(&g_lock);
    request_show();
    return 1;
}

static BOOL WINAPI my_TextOutA(HDC dc, int x, int y, LPCSTR s, int n)
{
    if (is_game_dc(dc)) log_once("TextOutA on the game window: \"%.*s\" (from %s)", min(n, 40), s, caller_of(_ReturnAddress()));
    return real_TextOutA(dc, x, y, s, n);
}

static BOOL WINAPI my_ExtTextOutA(HDC dc, int x, int y, UINT o, const RECT *r, LPCSTR s, UINT n, const INT *dx)
{
    if (is_game_dc(dc)) log_once("ExtTextOutA on the game window: \"%.*s\" (from %s)", min((int)n, 40), s ? s : "", caller_of(_ReturnAddress()));
    return real_ExtTextOutA(dc, x, y, o, r, s, n, dx);
}

/* ---- the game window ---- */

static LRESULT CALLBACK game_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
    case WM_GETMINMAXINFO:
        /* the game's own handlers keep its window at 640x480 client: we place it */
        return DefWindowProcA(h, msg, wp, lp);
    case WM_SIZE: {
        if (wp != SIZE_MINIMIZED) {
            if (!g_full && !g_placing && g_placed && !IsIconic(h)) GetWindowRect(h, &g_window_rect);
            fit_picture();
            request_show();
            lp = MAKELPARAM(VW, VH);
        }
        break;
    }
    case WM_EXITSIZEMOVE:
        if (!g_full && !IsIconic(h)) GetWindowRect(h, &g_window_rect);
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        LRESULT r = CallWindowProcA(g_game_proc, h, msg, wp, lp);
        request_show();
        return r;
    }
    case WM_DPICHANGED:
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == CMD_FULLSCREEN) {
            toggle_fullscreen();
            return 0;
        }
        break;
    case WM_SYSCOMMAND:
        if ((wp & 0xFFF0) == SC_MAXIMIZE) {
            if (!g_full) toggle_fullscreen();
            return 0;
        }
        break;
    case WM_INITMENUPOPUP: {
        LRESULT r = CallWindowProcA(g_game_proc, h, msg, wp, lp);
        CheckMenuItem((HMENU)wp, CMD_FULLSCREEN, MF_BYCOMMAND | (g_full ? MF_CHECKED : MF_UNCHECKED));
        return r;
    }
    }
    return CallWindowProcA(g_game_proc, h, msg, wp, lp);
}

static void attach(HWND hwnd)
{
    g_hwnd = hwnd;
    g_game_proc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)game_proc);
    for (int i = 0; i < VW * VH; i++) g_frame[i] = 0xFF000000;
    g_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, present_thread, NULL, 0, NULL));
    log_line("game window %p", hwnd);
}

static HWND WINAPI my_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h,
                                      HWND parent, HMENU menu, HINSTANCE inst, LPVOID param)
{
    HWND r = real_CreateWindowExA(ex, cls, title, style, x, y, w, h, parent, menu, inst, param);
    if (r && !g_hwnd && (ULONG_PTR)cls > 0xFFFF && !lstrcmpiA(cls, "Flight")) attach(r);
    return r;
}

static BOOL WINAPI my_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    if (!is_game(h) || g_placing) return real_SetWindowPos(h, after, x, y, cx, cy, flags);
    log_debug("game SetWindowPos %d,%d %dx%d flags 0x%x: position, size and z-order are ours", x, y, cx, cy, flags);
    place_first();
    flags |= SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER;
    flags &= ~SWP_FRAMECHANGED;
    return real_SetWindowPos(h, after, x, y, cx, cy, flags);
}

static BOOL WINAPI my_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    if (!is_game(h)) return real_MoveWindow(h, x, y, cx, cy, repaint);
    log_debug("game MoveWindow %d,%d %dx%d: the placement is ours", x, y, cx, cy);
    place_first();
    return TRUE;
}

static LONG WINAPI my_SetWindowLongA(HWND h, int i, LONG v)
{
    if (is_game(h) && (i == GWL_STYLE || i == GWL_EXSTYLE)) {
        log_debug("game SetWindowLongA %d 0x%lx: the window style is ours", i, v);
        return GetWindowLongA(h, i);
    }
    return real_SetWindowLongA(h, i, v);
}

static BOOL WINAPI my_SetWindowPlacement(HWND h, const WINDOWPLACEMENT *wp)
{
    if (!is_game(h)) return real_SetWindowPlacement(h, wp);
    log_debug("game SetWindowPlacement show %u: the placement is ours", wp->showCmd);
    return TRUE;
}

static BOOL WINAPI my_ShowWindow(HWND h, int cmd)
{
    if (is_game(h) && (cmd == SW_MAXIMIZE || cmd == SW_SHOWMAXIMIZED)) cmd = SW_SHOWNORMAL;
    BOOL r = real_ShowWindow(h, cmd);
    if (is_game(h) && cmd != SW_HIDE && cmd != SW_MINIMIZE && cmd != SW_SHOWMINIMIZED && cmd != SW_SHOWMINNOACTIVE) place_first();
    return r;
}

/* The game centres its dialogs (FUN_0046ff90, 0x46ff90..0x47011a) on the main window's client rect, moved to the
   screen with ClientToScreen: with the 640x480 rect the dialogs landed off centre in a bigger window. That
   function gets the size of the picture instead, so the dialogs sit in the middle of it. */
static BOOL from_dialog_centring(void *ret)
{
    ULONG_PTR a = (ULONG_PTR)ret;
    return game_known() && a >= 0x46ff90 && a < 0x47011a;
}

static BOOL WINAPI my_GetClientRect(HWND h, RECT *r)
{
    if (!is_game(h)) return real_GetClientRect(h, r);
    if (from_dialog_centring(_ReturnAddress()) && g_dst.right > g_dst.left)
        SetRect(r, 0, 0, g_dst.right - g_dst.left, g_dst.bottom - g_dst.top);
    else
        SetRect(r, 0, 0, VW, VH);
    return TRUE;
}

static BOOL WINAPI my_ScreenToClient(HWND h, POINT *p)
{
    BOOL r = real_ScreenToClient(h, p);
    if (is_game(h)) *p = present_to_virtual(*p);
    return r;
}

static BOOL WINAPI my_ClientToScreen(HWND h, POINT *p)
{
    if (is_game(h)) *p = present_to_real(*p);
    return real_ClientToScreen(h, p);
}

static BOOL WINAPI my_InvalidateRect(HWND h, const RECT *r, BOOL erase)
{
    return real_InvalidateRect(h, is_game(h) ? NULL : r, erase);
}

static BOOL WINAPI my_RedrawWindow(HWND h, const RECT *r, HRGN rgn, UINT flags)
{
    if (is_game(h)) r = NULL, rgn = NULL;
    return real_RedrawWindow(h, r, rgn, flags);
}

/* Full screen hid the taskbar (and a crash left it hidden): the taskbar is never found. */
static HWND WINAPI my_FindWindowA(LPCSTR cls, LPCSTR title)
{
    if ((ULONG_PTR)cls > 0xFFFF && !lstrcmpiA(cls, "Shell_TrayWnd")) return NULL;
    return real_FindWindowA(cls, title);
}

/* Mouse messages of the game window: client coordinates of the real window become the game's 640x480 ones. */
static void fix_message(MSG *m)
{
    if (!is_game(m->hwnd) || m->message < WM_MOUSEFIRST || m->message > WM_MOUSELAST || m->message == WM_MOUSEWHEEL ||
        m->message == WM_MOUSEHWHEEL)
        return;
    POINT v = present_to_virtual((POINT){ (short)LOWORD(m->lParam), (short)HIWORD(m->lParam) });
    m->lParam = MAKELPARAM(v.x, v.y);
}

static BOOL WINAPI my_PeekMessageA(MSG *m, HWND h, UINT mn, UINT mx, UINT rm)
{
    BOOL r = real_PeekMessageA(m, h, mn, mx, rm);
    if (r) fix_message(m);
    return r;
}

static BOOL WINAPI my_GetMessageA(MSG *m, HWND h, UINT mn, UINT mx)
{
    BOOL r = real_GetMessageA(m, h, mn, mx);
    if (r > 0) fix_message(m);
    return r;
}

#define HOOK(dll, fn) hook_iat(mod, dll, #fn, my_##fn, (void **)&real_##fn)

void present_install_hooks(HMODULE mod)
{
    HOOK("user32.dll", CreateWindowExA);
    HOOK("user32.dll", SetWindowPos);
    HOOK("user32.dll", MoveWindow);
    HOOK("user32.dll", SetWindowLongA);
    HOOK("user32.dll", SetWindowPlacement);
    HOOK("user32.dll", ShowWindow);
    HOOK("user32.dll", GetClientRect);
    HOOK("user32.dll", ScreenToClient);
    HOOK("user32.dll", ClientToScreen);
    HOOK("user32.dll", InvalidateRect);
    HOOK("user32.dll", RedrawWindow);
    HOOK("user32.dll", FindWindowA);
    HOOK("user32.dll", PeekMessageA);
    HOOK("user32.dll", GetMessageA);
    HOOK("user32.dll", FillRect);
    HOOK("gdi32.dll", BitBlt);
    HOOK("gdi32.dll", StretchBlt);
    HOOK("gdi32.dll", TextOutA);
    HOOK("gdi32.dll", ExtTextOutA);
    HOOK("gdi32.dll", CreateDIBSection);
    /* the functions we call ourselves */
    HMODULE u = GetModuleHandleA("user32.dll"), g = GetModuleHandleA("gdi32.dll");
#define REAL(m, fn) if (!real_##fn) real_##fn = (void *)GetProcAddress(m, #fn)
    REAL(u, CreateWindowExA); REAL(u, SetWindowPos); REAL(u, MoveWindow); REAL(u, SetWindowLongA);
    REAL(u, SetWindowPlacement); REAL(u, ShowWindow); REAL(u, GetClientRect); REAL(u, ScreenToClient);
    REAL(u, ClientToScreen); REAL(u, InvalidateRect); REAL(u, RedrawWindow); REAL(u, FindWindowA);
    REAL(u, PeekMessageA); REAL(u, GetMessageA); REAL(u, FillRect);
    REAL(g, BitBlt); REAL(g, StretchBlt); REAL(g, TextOutA); REAL(g, ExtTextOutA); REAL(g, CreateDIBSection);
#undef REAL
}
