// Draws our screens over the game: Direct2D/DirectWrite paint a bitmap (only when something changed), and one
// textured quad puts it on the back buffer inside Present.
#include "champ.h"
#include "overlay.h"
#include <d3d11_1.h>
#include <d2d1.h>
#include <dwrite.h>

template <class T> static void drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

// --- canvas --------------------------------------------------------------------------------------
static ID2D1Factory *g_d2d;
static IDWriteFactory *g_dw;
static ID2D1DCRenderTarget *g_rt;
static ID2D1SolidColorBrush *g_brush;
static ID2D1Bitmap *g_spr[SPR_COUNT];
static HDC g_dc;
static HBITMAP g_bmp;
static uint8_t *g_px;
static int g_w, g_h;

static D2D1_COLOR_F col(uint32_t c) {
    D2D1_COLOR_F f = {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, (c >> 24) / 255.f};
    return f;
}
void cv_clear(uint32_t c) { D2D1_COLOR_F f = col(c); g_rt->Clear(&f); }
void cv_rect(float x, float y, float w, float h, uint32_t c, float r) {
    g_brush->SetColor(col(c));
    D2D1_ROUNDED_RECT q = {{x, y, x + w, y + h}, r, r};
    g_rt->FillRoundedRectangle(&q, g_brush);
}
void cv_frame(float x, float y, float w, float h, uint32_t c, float r, float t) {
    g_brush->SetColor(col(c));
    D2D1_ROUNDED_RECT q = {{x, y, x + w, y + h}, r, r};
    g_rt->DrawRoundedRectangle(&q, g_brush, t, nullptr);
}
void cv_text(const wchar_t *s, float x, float y, float w, float h, float size, uint32_t c, Align al, uint32_t outline) {
    IDWriteTextFormat *f = nullptr;
    if (FAILED(g_dw->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_BLACK, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f))) return;
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    f->SetTextAlignment(al == LEFT ? DWRITE_TEXT_ALIGNMENT_LEADING : al == CENTER ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    IDWriteTextLayout *l = nullptr;
    if (SUCCEEDED(g_dw->CreateTextLayout(s, (UINT32)wcslen(s), f, w, h, &l))) {
        DWRITE_TEXT_METRICS m;
        if (SUCCEEDED(l->GetMetrics(&m)) && m.width > w && m.width > 0) { // long names shrink to fit
            DWRITE_TEXT_RANGE all = {0, (UINT32)wcslen(s)};
            l->SetFontSize(size * w / m.width * 0.98f, all);
        }
        if (outline) {
            float o = size / 14 + 1;
            static const float d[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {.7f, .7f}, {-.7f, .7f}, {.7f, -.7f}, {-.7f, -.7f}};
            g_brush->SetColor(col(outline));
            for (auto &q : d) { D2D1_POINT_2F p = {x + q[0] * o, y + q[1] * o}; g_rt->DrawTextLayout(p, l, g_brush, D2D1_DRAW_TEXT_OPTIONS_NONE); }
        }
        g_brush->SetColor(col(c));
        D2D1_POINT_2F p = {x, y};
        g_rt->DrawTextLayout(p, l, g_brush, D2D1_DRAW_TEXT_OPTIONS_NONE);
        l->Release();
    }
    f->Release();
}
void cv_sprite(Sprite s, float x, float y, float size, float op) {
    if (!g_spr[s]) return;
    D2D1_RECT_F r = {x, y, x + size, y + size};
    g_rt->DrawBitmap(g_spr[s], &r, op, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, nullptr);
}

static bool surface(int w, int h) { // DIB of w x h selected in g_dc and bound to g_rt
    if (!g_dc) g_dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void *px;
    HBITMAP b = CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    if (!b) return false;
    SelectObject(g_dc, b);
    if (g_bmp) DeleteObject(g_bmp);
    g_bmp = b; g_px = (uint8_t *)px; g_w = w; g_h = h;
    RECT r = {0, 0, w, h};
    return SUCCEEDED(g_rt->BindDC(g_dc, &r));
}

static void make_sprite(int id, const wchar_t *emoji, int tr, int tg, int tb) { // tr < 0: keep the emoji's colours
    enum { N = 256 };
    static uint32_t px[N * N];
    IDWriteTextFormat *f = nullptr;
    if (FAILED(g_dw->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 180, L"en-us", &f))) return;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    g_rt->BeginDraw();
    cv_clear(0);
    g_brush->SetColor(col(0xffffffff));
    D2D1_RECT_F r = {0, 0, N, N};
    g_rt->DrawText(emoji, (UINT32)wcslen(emoji), f, &r, g_brush, (D2D1_DRAW_TEXT_OPTIONS)4 /* ENABLE_COLOR_FONT */, DWRITE_MEASURING_MODE_NATURAL);
    g_rt->EndDraw();
    f->Release();
    GdiFlush();
    memcpy(px, g_px, sizeof px);
    if (tr >= 0) for (uint32_t &p : px) { // premultiplied: brightness times the tint keeps the shading
        int b = p & 255, g = p >> 8 & 255, q = p >> 16 & 255, a = p >> 24;
        int l = (q * 5 + g * 4 + b) / 10;
        auto t = [&](int c) { int v = l * c / 200; return v > a ? a : v; };
        p = (uint32_t)a << 24 | t(tr) << 16 | t(tg) << 8 | t(tb);
    }
    D2D1_BITMAP_PROPERTIES bp = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96};
    D2D1_SIZE_U sz = {N, N};
    g_rt->CreateBitmap(sz, px, N * 4, &bp, &g_spr[id]);
}

static bool canvas_init() {
    if (g_brush) return true;
    static bool failed;
    if (failed) return false;
    failed = true; // until proven otherwise
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, __uuidof(ID2D1Factory), nullptr, (void **)&g_d2d))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown **)&g_dw))) return false;
    D2D1_RENDER_TARGET_PROPERTIES p = {D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96,
                                       D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT};
    if (FAILED(g_d2d->CreateDCRenderTarget(&p, &g_rt))) return false;
    g_rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    if (!surface(256, 256)) return false;
    D2D1_COLOR_F w = {1, 1, 1, 1};
    if (FAILED(g_rt->CreateSolidColorBrush(&w, nullptr, &g_brush))) return false;
    make_sprite(SPR_GOLD, L"\U0001F3C6", 262, 214, 40);
    make_sprite(SPR_SILVER, L"\U0001F3C6", 232, 240, 255);
    make_sprite(SPR_BRONZE, L"\U0001F3C6", 206, 112, 62);
    make_sprite(SPR_POOP, L"\U0001F4A9", -1, 0, 0);
    make_sprite(SPR_CROWN, L"\U0001F451", -1, 0, 0);
    failed = false;
    return true;
}

// --- quad ----------------------------------------------------------------------------------------
static ID3D11Device *g_dev;
static ID3D11DeviceContext1 *g_cx;
static ID3DDeviceContextState *g_state;
static ID3D11Texture2D *g_tex;
static ID3D11ShaderResourceView *g_srv;

static void gpu_drop() { drop(g_srv); drop(g_tex); drop(g_state); drop(g_cx); drop(g_dev); }

static bool gpu_init(ID3D11Device *dev) { // everything we bind lives in our own context state; the game's is untouched
    gpu_drop();
    ID3D11Device1 *d1 = nullptr; ID3D11DeviceContext *cx = nullptr;
    dev->GetImmediateContext(&cx);
    bool ok = SUCCEEDED(dev->QueryInterface(__uuidof(ID3D11Device1), (void **)&d1)) && SUCCEEDED(cx->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&g_cx));
    drop(cx);
    D3D_FEATURE_LEVEL fl = dev->GetFeatureLevel(), out;
    UINT fg = dev->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0;
    ok = ok && SUCCEEDED(d1->CreateDeviceContextState(fg, &fl, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), &out, &g_state));
    drop(d1);
    static const char src[] =
        "Texture2D t:register(t0);SamplerState s:register(s0);"
        "struct V{float4 p:SV_Position;float2 u:TEXCOORD;};"
        "V vs(uint i:SV_VertexID){V o;o.u=float2(i&1,i>>1);o.p=float4(o.u.x*2-1,1-o.u.y*2,0,1);return o;}"
        "float4 ps(V v):SV_Target{return t.Sample(s,v.u);}";
    typedef HRESULT(WINAPI * Compile)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);
    HMODULE m = ok ? LoadLibraryW(L"d3dcompiler_47.dll") : nullptr;
    Compile cc = m ? (Compile)GetProcAddress(m, "D3DCompile") : nullptr;
    ID3DBlob *vb = nullptr, *pb = nullptr; ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr;
    ID3D11BlendState *bl = nullptr; ID3D11RasterizerState *rs = nullptr; ID3D11DepthStencilState *ds = nullptr;
    ok = cc && SUCCEEDED(cc(src, sizeof src - 1, "", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vb, nullptr)) &&
         SUCCEEDED(cc(src, sizeof src - 1, "", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &pb, nullptr)) &&
         SUCCEEDED(dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs)) &&
         SUCCEEDED(dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps));
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = 15;
    D3D11_RASTERIZER_DESC rd = {}; rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    ok = ok && SUCCEEDED(dev->CreateBlendState(&bd, &bl)) && SUCCEEDED(dev->CreateRasterizerState(&rd, &rs)) && SUCCEEDED(dev->CreateDepthStencilState(&dd, &ds));
    if (ok) {
        ID3DDeviceContextState *old = nullptr;
        g_cx->SwapDeviceContextState(g_state, &old);
        g_cx->VSSetShader(vs, nullptr, 0); g_cx->PSSetShader(ps, nullptr, 0);
        g_cx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        g_cx->OMSetBlendState(bl, nullptr, ~0u); g_cx->RSSetState(rs); g_cx->OMSetDepthStencilState(ds, 0);
        g_cx->SwapDeviceContextState(old, nullptr);
        drop(old);
    }
    drop(vb); drop(pb); drop(vs); drop(ps); drop(bl); drop(rs); drop(ds);
    if (ok) { g_dev = dev; dev->AddRef(); logf("overlay ready"); } else { gpu_drop(); logf("overlay: Direct3D set-up failed"); }
    return ok;
}

void overlay_present(IDXGISwapChain *sc) {
    static bool broken;
    if (broken || !champ_visible()) return;
    ID3D11Texture2D *bb = nullptr; ID3D11Device *dev = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb))) return;
    bb->GetDevice(&dev);
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    if ((dev != g_dev && !gpu_init(dev)) || !canvas_init()) { broken = true; logf("overlay disabled"); drop(dev); drop(bb); return; }
    bool redraw = champ_take_dirty();
    if (!g_tex || g_w != (int)d.Width || g_h != (int)d.Height) {
        drop(g_srv); drop(g_tex);
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = d.Width; td.Height = d.Height; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (!surface(d.Width, d.Height) || FAILED(dev->CreateTexture2D(&td, nullptr, &g_tex)) || FAILED(dev->CreateShaderResourceView(g_tex, nullptr, &g_srv))) {
            drop(g_tex); drop(dev); drop(bb); return;
        }
        redraw = true;
    }
    if (redraw) {
        D2D1_MATRIX_3X2_F m = {};
        m._11 = d.Width / 1920.f; m._22 = d.Height / 1080.f;
        g_rt->BeginDraw();
        g_rt->SetTransform(&m);
        champ_draw();
        D2D1_MATRIX_3X2_F id = {}; id._11 = id._22 = 1;
        g_rt->SetTransform(&id);
        g_rt->EndDraw();
        GdiFlush();
        g_cx->UpdateSubresource(g_tex, 0, nullptr, g_px, g_w * 4, 0);
    }
    ID3D11RenderTargetView *rtv = nullptr;
    if (SUCCEEDED(dev->CreateRenderTargetView(bb, nullptr, &rtv))) {
        ID3DDeviceContextState *old = nullptr;
        g_cx->SwapDeviceContextState(g_state, &old);
        D3D11_VIEWPORT vp = {0, 0, (float)d.Width, (float)d.Height, 0, 1};
        g_cx->RSSetViewports(1, &vp);
        g_cx->OMSetRenderTargets(1, &rtv, nullptr);
        g_cx->PSSetShaderResources(0, 1, &g_srv);
        g_cx->Draw(4, 0);
        ID3D11RenderTargetView *none = nullptr;
        g_cx->OMSetRenderTargets(1, &none, nullptr); // the game may resize the swap chain
        g_cx->SwapDeviceContextState(old, nullptr);
        drop(old); drop(rtv);
    }
    drop(dev); drop(bb);
}
