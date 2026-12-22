// Puts our screens on top of the game inside Present: the canvas is a texture on one quad, updated when it changed.
// Also makes the picture texture of the extended Multiplayer menu.
#include "champ.h"
#include "overlay.h"
#include "menu.h"
#include <d3d11_1.h>

template <class T> static void drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

// --- quad ----------------------------------------------------------------------------------------
static ID3D11Device *g_dev;
static ID3D11DeviceContext1 *g_cx;
static ID3DDeviceContextState *g_state;
static ID3D11Texture2D *g_tex;
static ID3D11ShaderResourceView *g_srv;

static bool shaders(ID3D11Device *dev, const char *src, ID3D11VertexShader **vs, ID3D11PixelShader **ps) {
    typedef HRESULT(WINAPI * Compile)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);
    HMODULE m = LoadLibraryW(L"d3dcompiler_47.dll");
    Compile cc = m ? (Compile)(void *)GetProcAddress(m, "D3DCompile") : nullptr;
    ID3DBlob *vb = nullptr, *pb = nullptr;
    bool ok = cc && SUCCEEDED(cc(src, strlen(src), "", nullptr, nullptr, "vs", "vs_4_0", 0, 0, &vb, nullptr)) &&
              SUCCEEDED(cc(src, strlen(src), "", nullptr, nullptr, "ps", "ps_4_0", 0, 0, &pb, nullptr)) &&
              SUCCEEDED(dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, vs)) &&
              SUCCEEDED(dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, ps));
    drop(vb); drop(pb);
    return ok;
}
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
    ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr;
    ID3D11BlendState *bl = nullptr; ID3D11RasterizerState *rs = nullptr; ID3D11DepthStencilState *ds = nullptr;
    ok = ok && shaders(dev, src, &vs, &ps);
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
    drop(vs); drop(ps); drop(bl); drop(rs); drop(ds);
    if (ok) { g_dev = dev; dev->AddRef(); logf("overlay ready"); } else { gpu_drop(); logf("overlay: Direct3D set-up failed"); }
    return ok;
}

// --- menu pictures --------------------------------------------------------------------------------
// A copy of the game's picture texture with new cells for the upper row: cut out of the old pictures with the outline
// of the panel below, plus our drawing. Everything comes from the player's own game files at run time.
static ID3D11ShaderResourceView *make_atlas(ID3D11ShaderResourceView *old) {
    enum { W = 1400, H = 1024, S = 2 };
    static const char src[] =
        "Texture2D t:register(t0);Texture2D a:register(t1);SamplerState s:register(s0);"
        "cbuffer C:register(b0){float4 cell[4];float4 from[4];}"
        "struct V{float4 p:SV_Position;float2 u:TEXCOORD;};"
        "V vs(uint i:SV_VertexID){V o;o.u=float2(i&1,i>>1);o.p=float4(o.u.x*2-1,1-o.u.y*2,0,1);return o;}"
        "float4 ps(V v):SV_Target{float2 z=float2(1400,1024),p=v.p.xy;"
        "for(int i=0;i<4;i++){float2 q=p-cell[i].xy;"
        "if(all(q>=0)&&all(q<cell[i].zw)){float al=t.SampleLevel(s,(from[i].xy+q)/z,0).a;"
        "float3 c=i==0?a.SampleLevel(s,q/cell[i].zw,0).rgb:t.SampleLevel(s,(float2(from[i].z,floor(from[i].w))+q*frac(from[i].w)*2)/z,0).rgb;"
        "return float4(c,al);}}"
        "return t.SampleLevel(s,p/z,0);}";
    if (!canvas_size(398 * S, 248 * S)) return nullptr;
    canvas_draw(champ_draw_panel, 398, 248);
    ID3D11Texture2D *art = nullptr, *out = nullptr; ID3D11ShaderResourceView *art_v = nullptr, *v = nullptr; ID3D11RenderTargetView *rt = nullptr;
    ID3D11Buffer *cb = nullptr; ID3D11VertexShader *vs = nullptr; ID3D11PixelShader *ps = nullptr; ID3D11BlendState *bl = nullptr; ID3D11SamplerState *sm = nullptr;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = g_w; td.Height = g_h; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = {g_px, (UINT)g_w * 4, 0};
    bool ok = SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &art)) && SUCCEEDED(g_dev->CreateShaderResourceView(art, nullptr, &art_v));
    canvas_size(16, 16); // the next redraw picks the right size again
    D3D11_SHADER_RESOURCE_VIEW_DESC od; old->GetDesc(&od);
    td.Width = W; td.Height = H; td.Format = od.Format == DXGI_FORMAT_BC7_UNORM_SRGB ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    float c[8][4];
    for (int i = 0; i < 4; i++) {
        const float *q = MENU_CELL[i];
        c[i][0] = q[0]; c[i][1] = q[1]; c[i][2] = q[2]; c[i][3] = q[3];
        c[4 + i][0] = q[4]; c[4 + i][1] = q[5]; c[4 + i][2] = q[6]; c[4 + i][3] = q[7] + q[8] / 2; // zoom < 2 in the fraction
    }
    D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = sizeof c; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA cd = {c, 0, 0};
    D3D11_BLEND_DESC nb = {}; nb.RenderTarget[0].RenderTargetWriteMask = 15;
    D3D11_SAMPLER_DESC smd = {}; smd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; smd.AddressU = smd.AddressV = smd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; smd.MaxLOD = D3D11_FLOAT32_MAX;
    ok = ok && SUCCEEDED(g_dev->CreateTexture2D(&td, nullptr, &out)) && SUCCEEDED(g_dev->CreateShaderResourceView(out, nullptr, &v)) && SUCCEEDED(g_dev->CreateRenderTargetView(out, nullptr, &rt)) &&
         SUCCEEDED(g_dev->CreateBuffer(&bd, &cd, &cb)) && SUCCEEDED(g_dev->CreateBlendState(&nb, &bl)) && SUCCEEDED(g_dev->CreateSamplerState(&smd, &sm)) && shaders(g_dev, src, &vs, &ps);
    if (ok) {
        ID3DDeviceContextState *game = nullptr, *mine = nullptr;
        g_cx->SwapDeviceContextState(g_state, &game);
        ID3D11VertexShader *vs0; ID3D11PixelShader *ps0; ID3D11BlendState *bl0; float bf[4]; UINT mask; ID3D11SamplerState *sm0;
        g_cx->VSGetShader(&vs0, nullptr, nullptr); g_cx->PSGetShader(&ps0, nullptr, nullptr); g_cx->OMGetBlendState(&bl0, bf, &mask); g_cx->PSGetSamplers(0, 1, &sm0);
        D3D11_VIEWPORT vp = {0, 0, W, H, 0, 1};
        ID3D11ShaderResourceView *in[2] = {old, art_v}, *none[2] = {};
        g_cx->VSSetShader(vs, nullptr, 0); g_cx->PSSetShader(ps, nullptr, 0); g_cx->OMSetBlendState(bl, nullptr, ~0u);
        g_cx->PSSetConstantBuffers(0, 1, &cb); g_cx->PSSetSamplers(0, 1, &sm); g_cx->RSSetViewports(1, &vp);
        g_cx->OMSetRenderTargets(1, &rt, nullptr); g_cx->PSSetShaderResources(0, 2, in);
        g_cx->Draw(4, 0);
        ID3D11RenderTargetView *no = nullptr;
        g_cx->OMSetRenderTargets(1, &no, nullptr); g_cx->PSSetShaderResources(0, 2, none);
        g_cx->VSSetShader(vs0, nullptr, 0); g_cx->PSSetShader(ps0, nullptr, 0); g_cx->OMSetBlendState(bl0, bf, mask); g_cx->PSSetSamplers(0, 1, &sm0);
        drop(vs0); drop(ps0); drop(bl0); drop(sm0);
        g_cx->SwapDeviceContextState(game, &mine);
        drop(game); drop(mine);
    }
    drop(art); drop(art_v); drop(out); drop(rt); drop(cb); drop(vs); drop(ps); drop(bl); drop(sm);
    if (!ok) drop(v);
    return v;
}

void overlay_present(IDXGISwapChain *sc) {
    static bool broken;
    if (broken || (!champ_visible() && !menu_atlas_wanted())) return;
    ID3D11Texture2D *bb = nullptr; ID3D11Device *dev = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb))) return;
    bb->GetDevice(&dev);
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    if ((dev != g_dev && !gpu_init(dev)) || !canvas_init()) { broken = true; logf("overlay disabled"); drop(dev); drop(bb); return; }
    if (menu_atlas_wanted()) menu_atlas_make(make_atlas);
    if (!champ_visible()) { drop(dev); drop(bb); return; }
    bool redraw = champ_take_dirty();
    if (!g_tex || g_w != (int)d.Width || g_h != (int)d.Height) {
        drop(g_srv); drop(g_tex);
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = d.Width; td.Height = d.Height; td.MipLevels = td.ArraySize = 1; td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (!canvas_size(d.Width, d.Height) || FAILED(dev->CreateTexture2D(&td, nullptr, &g_tex)) || FAILED(dev->CreateShaderResourceView(g_tex, nullptr, &g_srv))) {
            drop(g_tex); drop(dev); drop(bb); return;
        }
        redraw = true;
    }
    if (redraw) {
        canvas_draw(champ_draw, 1920, 1080);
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
