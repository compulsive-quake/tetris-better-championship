// 2D drawing for our screens in the game's own look: Direct2D into a DIB, the menu font read from the installed game.
#include "champ.h"
#include "overlay.h"
#include <d2d1.h>
#include <dwrite_3.h>
#include <math.h>
#include <stdlib.h>

template <class T> static void drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

static ID2D1Factory *g_d2d;
static IDWriteFactory *g_dw;
static ID2D1DCRenderTarget *g_rt;
static ID2D1SolidColorBrush *g_brush;
static ID2D1BitmapBrush *g_dots;
static ID2D1StrokeStyle *g_round, *g_dash;
static IDWriteFontFace *g_face;
static DWRITE_FONT_METRICS g_fm;
static HDC g_dc;
static HBITMAP g_bmp;
uint8_t *g_px;
int g_w, g_h;
static D2D1_MATRIX_3X2_F g_base_m = {{{1, 0, 0, 1, 0, 0}}};

static D2D1_COLOR_F col(uint32_t c) {
    D2D1_COLOR_F f = {(c >> 16 & 255) / 255.f, (c >> 8 & 255) / 255.f, (c & 255) / 255.f, (c >> 24) / 255.f};
    return f;
}
static ID2D1Brush *solid(uint32_t c) { D2D1_COLOR_F f = col(c); g_brush->SetColor(&f); return g_brush; }
static ID2D1Brush *gradient(float y0, float y1, uint32_t top, uint32_t bottom) { // caller releases
    D2D1_GRADIENT_STOP s[2] = {{0, col(top)}, {1, col(bottom)}};
    ID2D1GradientStopCollection *c = nullptr;
    ID2D1LinearGradientBrush *b = nullptr;
    if (FAILED(g_rt->CreateGradientStopCollection(s, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &c))) return nullptr;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES p = {{0, y0}, {0, y1}};
    g_rt->CreateLinearGradientBrush(&p, nullptr, c, &b);
    c->Release();
    return b;
}
static D2D1_MATRIX_3X2_F mul(const D2D1_MATRIX_3X2_F &a, const D2D1_MATRIX_3X2_F &b) {
    D2D1_MATRIX_3X2_F r;
    r._11 = a._11 * b._11 + a._12 * b._21; r._12 = a._11 * b._12 + a._12 * b._22;
    r._21 = a._21 * b._11 + a._22 * b._21; r._22 = a._21 * b._12 + a._22 * b._22;
    r._31 = a._31 * b._11 + a._32 * b._21 + b._31; r._32 = a._31 * b._12 + a._32 * b._22 + b._32;
    return r;
}
void cv_tilt(float deg, float cx, float cy) {
    float a = deg * 3.14159265f / 180, c = cosf(a), s = sinf(a);
    D2D1_MATRIX_3X2_F m;
    m._11 = c; m._12 = s; m._21 = -s; m._22 = c; m._31 = cx - cx * c + cy * s; m._32 = cy - cx * s - cy * c;
    m = mul(m, g_base_m);
    g_rt->SetTransform(&m);
}
void cv_level() { g_rt->SetTransform(&g_base_m); }

void cv_clear(uint32_t c) { D2D1_COLOR_F f = col(c); g_rt->Clear(&f); }
void cv_rect(float x, float y, float w, float h, uint32_t c, float r) {
    D2D1_ROUNDED_RECT q = {{x, y, x + w, y + h}, r, r};
    g_rt->FillRoundedRectangle(&q, solid(c));
}
void cv_grad(float x, float y, float w, float h, uint32_t top, uint32_t bottom, float r) {
    D2D1_ROUNDED_RECT q = {{x, y, x + w, y + h}, r, r};
    if (ID2D1Brush *b = gradient(y, y + h, top, bottom)) { g_rt->FillRoundedRectangle(&q, b); b->Release(); }
}
void cv_dots(float x, float y, float w, float h, float opacity) {
    D2D1_RECT_F q = {x, y, x + w, y + h};
    if (g_dots) { g_dots->SetOpacity(opacity); g_rt->FillRectangle(&q, g_dots); }
}
void cv_frame(float x, float y, float w, float h, uint32_t c, float r, float t, bool dashed) {
    D2D1_ROUNDED_RECT q = {{x, y, x + w, y + h}, r, r};
    g_rt->DrawRoundedRectangle(&q, solid(c), t, dashed ? g_dash : nullptr);
}

// --- paths: "M x y L x y H x V y C x y x y x y Z", absolute coordinates ---------------------------
static ID2D1PathGeometry *path(const char *s, float ox, float oy, float k) {
    ID2D1PathGeometry *g = nullptr;
    ID2D1GeometrySink *o = nullptr;
    if (FAILED(g_d2d->CreatePathGeometry(&g))) return nullptr;
    if (FAILED(g->Open(&o))) { g->Release(); return nullptr; }
    o->SetFillMode(D2D1_FILL_MODE_WINDING);
    char cmd = 0;
    bool open = false;
    float cx = 0, cy = 0;
    auto num = [&]() { char *e; float v = strtof(s, &e); s = e; return v; };
    auto pt = [&](float x, float y) { D2D1_POINT_2F p = {ox + x * k, oy + y * k}; return p; };
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        if (*s >= 'A' && *s <= 'Z') cmd = *s++;
        if (cmd == 'Z') { if (open) o->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; continue; }
        if (cmd == 'M') { if (open) o->EndFigure(D2D1_FIGURE_END_OPEN); cx = num(); cy = num(); o->BeginFigure(pt(cx, cy), D2D1_FIGURE_BEGIN_FILLED); open = true; cmd = 'L'; }
        else if (cmd == 'L') { cx = num(); cy = num(); o->AddLine(pt(cx, cy)); }
        else if (cmd == 'H') { cx = num(); o->AddLine(pt(cx, cy)); }
        else if (cmd == 'V') { cy = num(); o->AddLine(pt(cx, cy)); }
        else if (cmd == 'C') {
            float a = num(), b = num(), c = num(), d = num(); cx = num(); cy = num();
            D2D1_BEZIER_SEGMENT z = {pt(a, b), pt(c, d), pt(cx, cy)};
            o->AddBezier(&z);
        } else break;
    }
    if (open) o->EndFigure(D2D1_FIGURE_END_OPEN);
    o->Close(); o->Release();
    return g;
}
void cv_path(const char *svg, float x, float y, float k, uint32_t top, uint32_t bottom, uint32_t stroke, float width) {
    ID2D1PathGeometry *g = path(svg, x, y, k);
    if (!g) return;
    if (stroke) g_rt->DrawGeometry(g, solid(stroke), width * k, g_round);
    if (top) {
        D2D1_RECT_F b = {};
        g->GetBounds(nullptr, &b);
        if (ID2D1Brush *q = top == bottom ? nullptr : gradient(b.top, b.bottom, top, bottom)) { g_rt->FillGeometry(g, q, nullptr); q->Release(); }
        else g_rt->FillGeometry(g, solid(top), nullptr);
    }
    g->Release();
}

// --- trophies -------------------------------------------------------------------------------------
static const char CUP[] = "M25 10 H75 C76 38 68 57 50 59 C32 57 24 38 25 10 Z";
static const char HANDLES[] = "M27 17 H9 C8 36 18 47 34 48 L31 40 C22 38 17 33 17 25 H27 Z M73 17 H91 C92 36 82 47 66 48 L69 40 C78 38 83 33 83 25 H73 Z";
static const char STEM[] = "M45 57 H55 L59 72 H41 Z";
static const char FOOT[] = "M31 71 H69 L74 78 V89 H26 V78 Z";
static const char STAR[] = "M50 18 L54.5 28 L65 29 L57 36 L59.5 46.5 L50 41 L40.5 46.5 L43 36 L35 29 L45.5 28 Z";
static const char POOP[] = "M52 7 C54 15 67 18 64 31 C76 33 80 45 73 52 C90 54 95 76 80 85 C62 91 38 91 20 85 C5 76 10 54 27 52 C20 45 25 34 38 33 C33 22 48 19 52 7 Z";
static const char CROWN[] = "M10 28 L31 47 L50 14 L69 47 L90 28 L81 82 H19 Z";

void cv_sprite(Sprite s, float x, float y, float size, float op) {
    float k = size / 100;
    uint32_t a = (uint32_t)(op * 255) << 24, ink = a | 0x8a0039, white = a | 0xffffff;
    if (s == SPR_POOP) {
        cv_path(POOP, x, y, k, 0, 0, white, 16); cv_path(POOP, x, y, k, a | 0xd08a4c, a | 0x8d4f22, a | 0x5a2a10, 9);
        cv_path("M27 57 C40 63 60 63 74 56 M37 37 C46 42 56 41 63 36", x, y, k, 0, 0, a | 0x74401c, 4);
        for (int i = 0; i < 2; i++) {
            float ex = x + (38 + i * 24) * k, ey = y + 62 * k;
            cv_ellipse(ex, ey, 9 * k, 10 * k, white); cv_ellipse(ex + (i ? -2 : 2) * k, ey + 1 * k, 4.5f * k, 5.5f * k, a | 0x2a1208);
        }
        cv_path("M42 76 C47 81 53 81 58 76", x, y, k, 0, 0, a | 0x5a2a10, 4);
        return;
    }
    if (s == SPR_SAD) {
        cv_ellipse(x + 50 * k, y + 50 * k, 48 * k, 48 * k, white); cv_ellipse(x + 50 * k, y + 50 * k, 43 * k, 43 * k, a | 0x7a3c00);
        cv_path("M50 11.5 C71.3 11.5 88.5 28.7 88.5 50 C88.5 71.3 71.3 88.5 50 88.5 C28.7 88.5 11.5 71.3 11.5 50 C11.5 28.7 28.7 11.5 50 11.5 Z", x, y, k, a | 0xffe95a, a | 0xffab1e, 0, 0);
        cv_path("M25 35 L39 29 M75 35 L61 29", x, y, k, 0, 0, a | 0x5a2a10, 5);
        for (int i = 0; i < 2; i++) {
            cv_ellipse(x + (35 + i * 30) * k, y + 47 * k, 6 * k, 8 * k, a | 0x3c1a08);
            cv_ellipse(x + (37 + i * 30) * k, y + 44 * k, 2 * k, 2.6f * k, white);
        }
        cv_path("M34 74 C41 62 59 62 66 74", x, y, k, 0, 0, a | 0x5a2a10, 5.5f);
        cv_path("M74 54 C79 62 82 66 81 71 C80 77 69 77 68 71 C67 66 70 62 74 54 Z", x, y, k, a | 0xa8e8ff, a | 0x2f9df0, a | 0x1460a8, 2.5f);
        return;
    }
    if (s == SPR_CROWN) {
        cv_path(CROWN, x, y, k, 0, 0, white, 19); cv_path(CROWN, x, y, k, a | 0xfff04a, a | 0xff9a00, ink, 9);
        cv_path("M20 72 H80 L79 80 H21 Z", x, y, k, a | 0xff4d7c, a | 0xe0144e, 0, 0);
        static const float ball[3][2] = {{10, 26}, {50, 12}, {90, 26}};
        for (auto &b : ball) { cv_ellipse(x + b[0] * k, y + b[1] * k, 9 * k, 9 * k, ink); cv_ellipse(x + b[0] * k, y + b[1] * k, 5.5f * k, 5.5f * k, a | 0xff5a86); }
        return;
    }
    static const uint32_t top[3] = {0xfff357, 0xffffff, 0xffc99a}, bot[3] = {0xff9a00, 0x94aac8, 0xb95a24}, star[3] = {0xfffbd0, 0xe8f1fb, 0xffe3c6};
    static const char *const part[4] = {HANDLES, STEM, CUP, FOOT};
    for (auto p : part) cv_path(p, x, y, k, 0, 0, white, 18);
    for (auto p : part) cv_path(p, x, y, k, 0, 0, ink, 9);
    cv_path(HANDLES, x, y, k, a | bot[s], a | bot[s], 0, 0);
    cv_path(STEM, x, y, k, a | bot[s], a | bot[s], 0, 0);
    cv_path(CUP, x, y, k, a | top[s], a | bot[s], 0, 0);
    cv_path(FOOT, x, y, k, a | 0xff6a92, a | 0xc8104a, 0, 0);
    cv_path(STAR, x, y, k, a | star[s], a | star[s], 0, 0);
    cv_path("M31 16 C31 32 34 42 40 49", x, y, k, 0, 0, (uint32_t)(op * 200) << 24 | 0xffffff, 4.5f);
}
void cv_ellipse(float cx, float cy, float rx, float ry, uint32_t c) {
    D2D1_ELLIPSE e = {{cx, cy}, rx, ry};
    g_rt->FillEllipse(&e, solid(c));
}

// --- text -----------------------------------------------------------------------------------------
// The menu font as outlines, so that borders can be as fat as the game's. Names it has no glyphs for use Segoe UI.
static bool text_outline(const wchar_t *s, float x, float y, float w, float h, float size, uint32_t c, Align al, uint32_t ink, float iw, uint32_t halo, float hw) {
    enum { MAX = 160 };
    UINT32 cp[MAX]; UINT16 gi[MAX]; DWRITE_GLYPH_METRICS gm[MAX]; FLOAT adv[MAX];
    int n = (int)wcslen(s);
    if (!g_face || !n || n > MAX) return false;
    for (int i = 0; i < n; i++) cp[i] = s[i];
    if (FAILED(g_face->GetGlyphIndices(cp, n, gi)) || FAILED(g_face->GetDesignGlyphMetrics(gi, n, gm, FALSE))) return false;
    float tw = 0, em = g_fm.designUnitsPerEm;
    for (int i = 0; i < n; i++) { if (!gi[i]) return false; tw += gm[i].advanceWidth; }
    float room = w - (hw > iw ? hw : iw);
    if (tw * size / em > room && room > 0) { float f = room / (tw * size / em); size *= f; iw *= f; hw *= f; }
    for (int i = 0; i < n; i++) adv[i] = gm[i].advanceWidth * size / em;
    tw *= size / em;
    ID2D1PathGeometry *g = nullptr; ID2D1GeometrySink *o = nullptr; ID2D1TransformedGeometry *t = nullptr;
    if (FAILED(g_d2d->CreatePathGeometry(&g))) return false;
    if (SUCCEEDED(g->Open(&o))) {
        g_face->GetGlyphRunOutline(size, gi, adv, nullptr, n, FALSE, FALSE, o);
        o->Close(); o->Release();
    }
    float bx = al == LEFT ? x : al == CENTER ? x + (w - tw) / 2 : x + w - tw;
    float by = y + h / 2 + g_fm.capHeight * size / em / 2;
    D2D1_MATRIX_3X2_F m = {{{1, 0, 0, 1, bx, by}}};
    if (SUCCEEDED(g_d2d->CreateTransformedGeometry(g, &m, &t))) {
        if (halo) g_rt->DrawGeometry(t, solid(halo), hw, g_round);
        if (ink) g_rt->DrawGeometry(t, solid(ink), iw, g_round);
        g_rt->FillGeometry(t, solid(c), nullptr);
        t->Release();
    }
    g->Release();
    return true;
}
void cv_text(const wchar_t *s, float x, float y, float w, float h, float size, uint32_t c, Align al, uint32_t ink, float iw, uint32_t halo, float hw) {
    if (ink && !iw) iw = size * 0.2f + 2;
    if (text_outline(s, x, y, w, h, size, c, al, ink, iw, halo, hw)) return;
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
        if (ink) {
            float o = iw / 2;
            for (int i = 0; i < 16; i++) { D2D1_POINT_2F p = {x + cosf(i * .3927f) * o, y + sinf(i * .3927f) * o}; g_rt->DrawTextLayout(p, l, solid(ink), D2D1_DRAW_TEXT_OPTIONS_NONE); }
        }
        D2D1_POINT_2F p = {x, y};
        g_rt->DrawTextLayout(p, l, solid(c), D2D1_DRAW_TEXT_OPTIONS_NONE);
        l->Release();
    }
    f->Release();
}
float cv_text_width(const wchar_t *s, float size) {
    float t = 0;
    for (; g_face && *s; s++) { UINT32 c = *s; UINT16 g; DWRITE_GLYPH_METRICS m; if (SUCCEEDED(g_face->GetGlyphIndices(&c, 1, &g)) && SUCCEEDED(g_face->GetDesignGlyphMetrics(&g, 1, &m, FALSE))) t += m.advanceWidth * size / g_fm.designUnitsPerEm; }
    return t;
}

// --- the game's font ------------------------------------------------------------------------------
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static bool lz4(const uint8_t *s, size_t n, uint8_t *d, size_t cap) {
    size_t i = 0, o = 0;
    while (i < n) {
        uint8_t t = s[i++];
        size_t l = t >> 4, m = t & 15;
        if (l == 15) for (uint8_t b = 255; b == 255 && i < n;) l += b = s[i++];
        if (l > n - i || l > cap - o) return false;
        memcpy(d + o, s + i, l); i += l; o += l;
        if (i >= n) break;
        if (n - i < 2) return false;
        size_t back = s[i] | s[i + 1] << 8; i += 2;
        if (m == 15) for (uint8_t b = 255; b == 255 && i < n;) m += b = s[i++];
        m += 4;
        if (!back || back > o || m > cap - o) return false;
        for (; m; m--, o++) d[o] = d[o - back];
    }
    return o == cap;
}
static uint8_t *unpack(const uint8_t *d, size_t n, size_t *out_n) { // PACx403: LZ4 chunks around the resource
    if (n < 0x40 || memcmp(d, "PACx403L", 8)) return nullptr;
    size_t at = rd32(d + 0x10), total = rd32(d + 0x18), t = 0x30 + (size_t)rd32(d + 0x20);
    if (t + 4 > n || total > 64u << 20) return nullptr;
    uint32_t cnt = rd32(d + t);
    if (cnt > 4096 || t + 4 + cnt * 8 > n) return nullptr;
    uint8_t *o = (uint8_t *)malloc(total);
    size_t k = 0;
    for (uint32_t i = 0; o && i < cnt; i++) {
        size_t c = rd32(d + t + 4 + i * 8), u = rd32(d + t + 8 + i * 8);
        bool ok = c <= n && at <= n - c && u <= total - k;
        if (ok && c == u) memcpy(o + k, d + at, u); else ok = ok && lz4(d + at, c, o + k, u);
        if (!ok) { free(o); return nullptr; }
        at += c; k += u;
    }
    *out_n = k;
    return o;
}
static void load_face() {
    wchar_t p[MAX_PATH + 64];
    wcscpy(p, g_dir); wcscat(p, L"image\\x64\\raw\\scalablefont\\MikadoBold.pac");
    HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { logf("menu font not found"); return; }
    DWORD n = GetFileSize(h, nullptr), got = 0;
    uint8_t *raw = n < 32u << 20 ? (uint8_t *)malloc(n) : nullptr, *res = nullptr;
    size_t rn = 0;
    if (raw && ReadFile(h, raw, n, &got, nullptr) && got == n) res = unpack(raw, n, &rn);
    CloseHandle(h); free(raw);
    size_t at = 0;
    for (size_t i = 0x40; res && !at && i + 12 < rn; i += 4) { // sfnt header: version, table count, matching search range
        int tables = res[i + 4] << 8 | res[i + 5], r = 16;
        bool sig = !memcmp(res + i, "OTTO", 4) || !memcmp(res + i, "\0\1\0\0", 4);
        while (r * 2 <= tables * 16) r *= 2;
        if (sig && tables >= 8 && tables < 40 && (res[i + 6] << 8 | res[i + 7]) == r) at = i;
    }
    IDWriteFactory5 *f5 = nullptr; IDWriteInMemoryFontFileLoader *ld = nullptr; IDWriteFontFile *file = nullptr;
    if (at && SUCCEEDED(g_dw->QueryInterface(__uuidof(IDWriteFactory5), (void **)&f5)) && SUCCEEDED(f5->CreateInMemoryFontFileLoader(&ld)) &&
        SUCCEEDED(f5->RegisterFontFileLoader(ld)) && SUCCEEDED(ld->CreateInMemoryFontFileReference(f5, res + at, (UINT32)(rn - at), nullptr, &file))) {
        WINBOOL ok = FALSE; DWRITE_FONT_FILE_TYPE ft; DWRITE_FONT_FACE_TYPE fc; UINT32 faces;
        if (SUCCEEDED(file->Analyze(&ok, &ft, &fc, &faces)) && ok) g_dw->CreateFontFace(fc, 1, &file, 0, DWRITE_FONT_SIMULATIONS_NONE, &g_face);
    }
    if (g_face) g_face->GetMetrics(&g_fm); else logf("menu font not usable, using Segoe UI");
    drop(file); drop(ld); drop(f5); // the loader stays registered with the shared factory
    free(res);
}

// --- set-up ---------------------------------------------------------------------------------------
bool canvas_size(int w, int h) { // DIB of w x h selected in g_dc and bound to g_rt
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
bool canvas_init() {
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
    if (!canvas_size(16, 16)) return false;
    D2D1_STROKE_STYLE_PROPERTIES sp = {D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_SOLID, 0};
    g_d2d->CreateStrokeStyle(&sp, nullptr, 0, &g_round);
    static const float dash[2] = {4, 2.5f};
    sp.startCap = sp.endCap = sp.dashCap = D2D1_CAP_STYLE_FLAT; sp.dashStyle = D2D1_DASH_STYLE_CUSTOM;
    g_d2d->CreateStrokeStyle(&sp, dash, 2, &g_dash);
    enum { T = 32 }; // halftone tile: two dots on the diagonal, drawn 2x for smooth edges
    static uint32_t tile[T * T];
    for (int i = 0; i < T * T; i++) {
        float d = 99, x = i % T + .5f, y = i / T + .5f;
        static const float c[5][2] = {{8, 8}, {24, 24}, {8, 40}, {40, 8}, {-8, 24}};
        for (auto &q : c) { float u = x - q[0], v = y - q[1], e = sqrtf(u * u + v * v); // not hypotf: Zig rounds a constant in it differently per machine, and builds must be identical
            if (e < d) d = e; }
        float a = 5.5f - d; a = a < 0 ? 0 : a > 1 ? 1 : a;
        uint32_t v = (uint32_t)(a * 255);
        tile[i] = v << 24 | (v * 0xb0 / 255) << 16 | 0 << 8 | v * 0x3c / 255;
    }
    D2D1_BITMAP_PROPERTIES bp = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED}, 96, 96};
    D2D1_SIZE_U sz = {T, T};
    ID2D1Bitmap *bm = nullptr;
    if (SUCCEEDED(g_rt->CreateBitmap(sz, tile, T * 4, &bp, &bm))) {
        D2D1_BITMAP_BRUSH_PROPERTIES q = {D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR};
        D2D1_BRUSH_PROPERTIES o = {1, {{{.5f, 0, 0, .5f, 0, 0}}}};
        g_rt->CreateBitmapBrush(bm, &q, &o, &g_dots);
        bm->Release();
    }
    load_face();
    D2D1_COLOR_F w = {1, 1, 1, 1};
    if (FAILED(g_rt->CreateSolidColorBrush(&w, nullptr, &g_brush))) return false;
    failed = false;
    return true;
}
void canvas_draw(void (*f)(), float unit_w, float unit_h) {
    D2D1_MATRIX_3X2_F id = {{{1, 0, 0, 1, 0, 0}}};
    g_base_m = id; g_base_m._11 = g_w / unit_w; g_base_m._22 = g_h / unit_h;
    g_rt->BeginDraw();
    cv_level();
    f();
    g_rt->SetTransform(&id);
    g_rt->EndDraw();
    GdiFlush();
}
