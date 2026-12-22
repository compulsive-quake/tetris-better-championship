#include "champ.h"
#include "hook.h"
#include "menu.h"
#include <stdarg.h>

uint8_t *g_base;
static CRITICAL_SECTION g_log_cs;
wchar_t g_dir[MAX_PATH];
static wchar_t g_log_path[MAX_PATH + 40];

void logf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 3) n = sizeof buf - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
    EnterCriticalSection(&g_log_cs);
    HANDLE h = CreateFileW(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(h, buf, n, &w, nullptr); CloseHandle(h); }
    LeaveCriticalSection(&g_log_cs);
}

// --- xinput1_3 proxy ---------------------------------------------------------------------------
static FARPROC real_proc(const char *name) {
    static HMODULE m;
    if (!m) {
        wchar_t p[MAX_PATH];
        UINT n = GetSystemDirectoryW(p, MAX_PATH);
        if (!n || n > MAX_PATH - 20) return nullptr;
        wcscat(p, L"\\xinput1_3.dll");
        m = LoadLibraryW(p);
        if (!m) { // not installed on every PC: 1_4 has the same functions
            p[n] = 0;
            wcscat(p, L"\\xinput1_4.dll");
            m = LoadLibraryW(p);
        }
        if (!m) return nullptr;
    }
    return GetProcAddress(m, name);
}
#define PROXY(ret, fail, exp, name, params, args) \
    extern "C" ret WINAPI exp params { auto f = (ret(WINAPI *) params)real_proc(name); return f ? f args : fail; }
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_XInputGetState, "XInputGetState", (DWORD a, void *b), (a, b))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_XInputSetState, "XInputSetState", (DWORD a, void *b), (a, b))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_XInputGetCapabilities, "XInputGetCapabilities", (DWORD a, DWORD b, void *c), (a, b, c))
extern "C" void WINAPI px_XInputEnable(BOOL e) { auto f = (void(WINAPI *)(BOOL))real_proc("XInputEnable"); if (f) f(e); }
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_XInputGetDSoundAudioDeviceGuids, "XInputGetDSoundAudioDeviceGuids", (DWORD a, void *b, void *c), (a, b, c))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_XInputGetBatteryInformation, "XInputGetBatteryInformation", (DWORD a, BYTE b, void *c), (a, b, c))
PROXY(DWORD, ERROR_EMPTY, px_XInputGetKeystroke, "XInputGetKeystroke", (DWORD a, DWORD b, void *c), (a, b, c))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_ord100, MAKEINTRESOURCEA(100), (DWORD a, void *b), (a, b))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_ord101, MAKEINTRESOURCEA(101), (DWORD a, DWORD b, void *c), (a, b, c))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_ord102, MAKEINTRESOURCEA(102), (DWORD a), (a))
PROXY(DWORD, ERROR_DEVICE_NOT_CONNECTED, px_ord103, MAKEINTRESOURCEA(103), (DWORD a), (a))

// --- hooks ---------------------------------------------------------------------------------------
static void write_abs_jmp(uint8_t *at, const void *target) {
    at[0] = 0xFF; at[1] = 0x25; memset(at + 2, 0, 4); memcpy(at + 6, &target, 8);
}
void *hook(uint32_t rva, int steal, void *detour) {
    uint8_t *site = RVA(rva), *t = (uint8_t *)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return nullptr;
    memcpy(t, site, steal);
    write_abs_jmp(t + steal, site + steal);
    DWORD old;
    VirtualProtect(site, steal, PAGE_EXECUTE_READWRITE, &old);
    write_abs_jmp(site, detour);
    VirtualProtect(site, steal, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, steal);
    return t;
}
uint8_t *near_alloc(size_t n) {
    uint8_t *t = nullptr;
    for (uint8_t *p = g_base - 0x10000; !t && p > g_base - 0x70000000; p -= 0x10000)
        t = (uint8_t *)VirtualAlloc(p, n, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    return t;
}
void patch_code(uint32_t rva, const void *bytes, int n) {
    DWORD old;
    VirtualProtect(RVA(rva), n, PAGE_EXECUTE_READWRITE, &old);
    memcpy(RVA(rva), bytes, n);
    VirtualProtect(RVA(rva), n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), RVA(rva), n);
}
// For sites with a relative jump soon after the start: steals only `steal` (>= 5) bytes through a stub within 2 GB.
static void *hook_near(uint32_t rva, int steal, void *detour) {
    uint8_t *site = RVA(rva), *t = near_alloc(64);
    if (!t) return nullptr;
    write_abs_jmp(t, detour);
    memcpy(t + 16, site, steal);
    write_abs_jmp(t + 16 + steal, site + steal);
    int32_t rel = (int32_t)(t - (site + 5));
    DWORD old;
    VirtualProtect(site, steal, PAGE_EXECUTE_READWRITE, &old);
    site[0] = 0xE9; memcpy(site + 1, &rel, 4);
    VirtualProtect(site, steal, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, steal);
    return t + 16;
}
static void *patch_ptr(void **slot, void *v) {
    DWORD old;
    VirtualProtect(slot, 8, PAGE_READWRITE, &old);
    void *o = InterlockedExchangePointer(slot, v);
    VirtualProtect(slot, 8, old, &old);
    return o;
}

// Input is read, and withheld from the game while one of our screens is open, where it enters the process:
// XInput for pads, window messages for the keyboard and mouse.
static volatile LONG g_pad_btn[4], g_key_btn; // BTN_* bits
static volatile bool g_pad_last;               // the last button came from a pad, not the keyboard
bool input_is_pad() { return g_pad_last; }
static DWORD g_pad_at[4];
static uint32_t from_xinput(const XINPUT_GAMEPAD &g) {
    static const uint16_t map[][2] = {{XINPUT_GAMEPAD_A, BTN_A}, {XINPUT_GAMEPAD_B, BTN_B}, {XINPUT_GAMEPAD_X, BTN_X}, {XINPUT_GAMEPAD_Y, BTN_Y},
        {XINPUT_GAMEPAD_DPAD_UP, BTN_UP}, {XINPUT_GAMEPAD_DPAD_DOWN, BTN_DOWN}, {XINPUT_GAMEPAD_DPAD_LEFT, BTN_LEFT}, {XINPUT_GAMEPAD_DPAD_RIGHT, BTN_RIGHT},
        {XINPUT_GAMEPAD_LEFT_SHOULDER, BTN_LB}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, BTN_RB}, {XINPUT_GAMEPAD_START, BTN_START}, {XINPUT_GAMEPAD_BACK, BTN_VIEW}};
    uint32_t b = 0;
    for (auto &m : map) if (g.wButtons & m[0]) b |= m[1];
    if (g.sThumbLY > 18000) b |= BTN_UP; else if (g.sThumbLY < -18000) b |= BTN_DOWN;
    else if (g.sThumbLX > 18000) b |= BTN_RIGHT; else if (g.sThumbLX < -18000) b |= BTN_LEFT;
    return b;
}
static uint32_t from_key(WPARAM vk) {
    switch (vk) {
    case VK_UP: return BTN_UP; case VK_DOWN: return BTN_DOWN; case VK_LEFT: return BTN_LEFT; case VK_RIGHT: return BTN_RIGHT;
    case VK_RETURN: return BTN_A; case VK_ESCAPE: case VK_BACK: return BTN_B; case VK_DELETE: case 'X': return BTN_X; case 'S': return BTN_Y;
    case VK_SPACE: return BTN_START; case 'Q': return BTN_LB; case 'E': return BTN_RB;
    }
    return 0;
}
static DWORD(WINAPI *orig_GetState)(DWORD, XINPUT_STATE *);
static DWORD get_state(DWORD i, XINPUT_STATE *s);
static DWORD WINAPI hk_GetState(DWORD i, XINPUT_STATE *s) {
    DWORD r = get_state(i, s);
    if (i < 4) {
        g_pad_btn[i] = r ? 0 : (LONG)from_xinput(s->Gamepad);
        if (g_pad_btn[i]) g_pad_last = true;
        g_pad_at[i] = GetTickCount();
        if (!r && champ_blocks_input()) memset(&s->Gamepad, 0, sizeof s->Gamepad);
    }
    return r;
}
static DWORD get_state(DWORD i, XINPUT_STATE *s) {
#ifdef CHAMP_DEV
    static DWORD pkt;
    if (i < 4 && (g_dev_pad_mask >> i & 1)) { s->dwPacketNumber = ++pkt; s->Gamepad = g_dev_pads[i]; return 0; }
#endif
    return orig_GetState(i, s);
}

// The game reads every menu button (any pad, or the keyboard) through this one function.
static uint32_t *(*orig_ReadInput)(void *self, uint32_t *out, uint32_t player);
static uint32_t *hk_ReadInput(void *self, uint32_t *out, uint32_t player) {
    uint32_t *r = orig_ReadInput(self, out, player);
    if (champ_blocks_input()) { memset(out, 0, 24); memset(out + 7, 0, 0x54 - 28); }
    return r;
}
uint32_t input_held() { // of all players together
    void *self = *(void **)RVA(0x1ed6738);
    if (!self || !orig_ReadInput) return 0;
    uint32_t b[21], all = g_key_btn;
    for (int i = 0; i < 4; i++) {
        all |= *orig_ReadInput(self, b, i) & 0xfff; // whatever else the game supports
        if (GetTickCount() - g_pad_at[i] < 250) all |= g_pad_btn[i];
    }
    return all;
}
static SHORT(WINAPI *orig_KeyState)(int);
static SHORT WINAPI hk_KeyState(int k) { return champ_blocks_input() ? 0 : orig_KeyState(k); } // mouse button

static WNDPROC orig_WndProc;
static LRESULT CALLBACK hk_WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
#ifdef CHAMP_DEV // keep running while the tester uses other windows
    if (m == WM_KILLFOCUS || (m == WM_ACTIVATE && LOWORD(w) == WA_INACTIVE) || (m == WM_ACTIVATEAPP && !w) || (m == WM_NCACTIVATE && !w))
        return m == WM_NCACTIVATE ? TRUE : 0;
#endif
    if (m == WM_KEYUP || m == WM_SYSKEYUP) InterlockedAnd(&g_key_btn, ~(LONG)from_key(w));
    if (m == WM_KEYDOWN) { InterlockedOr(&g_key_btn, (LONG)from_key(w)); g_pad_last = false; }
    if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_RBUTTONDOWN) {
        static LPARAM at;
        if (m != WM_MOUSEMOVE || l != at) g_pad_last = false; // Windows repeats moves without movement
        at = l;
        RECT r;
        if (GetClientRect(h, &r) && r.right > 0 && r.bottom > 0)
            champ_mouse((short)LOWORD(l) * 1920.f / r.right, (short)HIWORD(l) * 1080.f / r.bottom,
                        m == WM_LBUTTONDOWN ? MOUSE_DOWN : m == WM_LBUTTONUP ? MOUSE_UP : m == WM_RBUTTONDOWN ? MOUSE_RIGHT : MOUSE_MOVE);
    }
    if (m == WM_KILLFOCUS) g_key_btn = 0;
    if (champ_blocks_input() && (m == WM_KEYDOWN || m == WM_CHAR)) return 0;
    if (champ_blocks_input() && m >= WM_LBUTTONDOWN && m <= WM_MOUSELAST) return 0;
    return CallWindowProcW(orig_WndProc, h, m, w, l);
}

static void (*orig_SceneTick)(void *);
static void hk_SceneTick(void *a) {
#ifdef CHAMP_DEV
    dev_tick();
    static int last[8];
    int now[8] = {*(int *)RVA(0x1d9e6dc), *(int *)RVA(0x1d9e6e0), *(int *)RVA(0x1d9e6f8), *(int *)RVA(0x1eb1218),
                  *(int *)RVA(0x1d7e6c0), *(int *)RVA(0x1d7e6c4), *(int *)RVA(0x1d7e6c8), *(int *)RVA(0x1d7e6d0)};
    if (memcmp(last, now, sizeof now)) {
        memcpy(last, now, sizeof now);
        logf("%u scene %d req %d next0 %d stack %d | mode %d | cfg %d %d rule %d b10 %x", GetTickCount(), now[0], now[1], now[2],
             *(short *)RVA(0x1d9e6ec), now[3], now[4], now[5], now[6], now[7]);
    }
#endif
    champ_tick();
    orig_SceneTick(a);
}

static HRESULT(WINAPI *orig_Present)(IDXGISwapChain *, UINT, UINT);
#ifdef CHAMP_DEV
static void dev_shot(IDXGISwapChain *sc) {
    ID3D11Texture2D *bb = nullptr, *st = nullptr; ID3D11Device *dev = nullptr; ID3D11DeviceContext *cx = nullptr;
    sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void **)&bb);
    if (!bb) { g_dev_shot[0] = 0; return; }
    bb->GetDevice(&dev); dev->GetImmediateContext(&cx);
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    D3D11_TEXTURE2D_DESC sd = d; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0;
    if (SUCCEEDED(dev->CreateTexture2D(&sd, nullptr, &st))) {
        cx->CopyResource(st, bb);
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(cx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            FILE *f = fopen(g_dev_shot, "wb");
            if (f) {
                uint32_t hdr[4] = {d.Width, d.Height, (uint32_t)d.Format, 0};
                fwrite(hdr, 1, 16, f);
                for (UINT y = 0; y < d.Height; y++) fwrite((uint8_t *)m.pData + y * m.RowPitch, 4, d.Width, f);
                fclose(f);
            }
            cx->Unmap(st, 0);
        }
        st->Release();
    }
    cx->Release(); dev->Release(); bb->Release();
    g_dev_shot[0] = 0;
}
#endif
static HRESULT WINAPI hk_Present(IDXGISwapChain *sc, UINT a, UINT b) {
    if (!orig_WndProc) {
        DXGI_SWAP_CHAIN_DESC d;
        if (SUCCEEDED(sc->GetDesc(&d)) && d.OutputWindow && GetWindowThreadProcessId(d.OutputWindow, nullptr)) {
            orig_WndProc = (WNDPROC)GetWindowLongPtrW(d.OutputWindow, GWLP_WNDPROC);
            SetWindowLongPtrW(d.OutputWindow, GWLP_WNDPROC, (LONG_PTR)hk_WndProc);
            logf("window hooked");
        }
    }
    if (!(b & DXGI_PRESENT_TEST)) overlay_present(sc);
#ifdef CHAMP_DEV
    if (g_dev_shot[0]) dev_shot(sc);
    if (g_speed > 1) a = 0;
#endif
    return orig_Present(sc, a, b);
}

static int hook_present() {
    HWND w = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPED, 0, 0, 8, 8, nullptr, nullptr, nullptr, nullptr);
    DXGI_SWAP_CHAIN_DESC d = {};
    d.BufferCount = 1; d.BufferDesc.Width = d.BufferDesc.Height = 8; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = TRUE;
    ID3D11Device *dev = nullptr; ID3D11DeviceContext *cx = nullptr; IDXGISwapChain *sc = nullptr;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &d, &sc, &dev, nullptr, &cx);
    if (SUCCEEDED(hr)) {
        void **vt = *(void ***)sc;
        orig_Present = (decltype(orig_Present))vt[8]; // set first: another thread may call straight away
        patch_ptr(&vt[8], (void *)hk_Present);
        sc->Release(); cx->Release(); dev->Release();
    } else logf("D3D11 probe failed: %08lx", hr);
    DestroyWindow(w);
    return SUCCEEDED(hr);
}

static DWORD WINAPI init_thread(void *) {
    static const uint8_t expect[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x48, 0x08, 0x55, 0x41, 0x54, 0x48, 0x8d, 0x68, 0xb8};
    DWORD t0 = GetTickCount();
    while (memcmp(RVA(0x461f0), expect, sizeof expect)) {
        if (GetTickCount() - t0 > 60000) { logf("unsupported game version"); return 0; }
        Sleep(1);
    }
    orig_SceneTick = (void (*)(void *))hook(0x461f0, 14, (void *)hk_SceneTick);
    Sleep(500); // imports are resolved by the DRM stub before the entry point; be generous
    orig_GetState = (decltype(orig_GetState))patch_ptr((void **)RVA(0x782a60), (void *)hk_GetState);
    static const uint8_t rd[] = {0x80, 0xb9, 0xe4, 0x02, 0x00, 0x00, 0x00, 0x4c, 0x8b, 0xc9};
    if (memcmp(RVA(0x2b0b80), rd, sizeof rd)) { logf("input code not recognised"); return 0; }
    orig_ReadInput = (decltype(orig_ReadInput))hook_near(0x2b0b80, 10, (void *)hk_ReadInput);
    orig_KeyState = GetAsyncKeyState;
    patch_ptr((void **)RVA(0x7827a0), (void *)hk_KeyState);
    if (!menu_install()) return 0;
    hook_present();
    logf("installed after %lu ms", GetTickCount() - t0);
    return 0;
}

extern "C" BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_log_cs);
        g_base = (uint8_t *)GetModuleHandleW(nullptr);
        GetModuleFileNameW(inst, g_dir, MAX_PATH);
        wchar_t *s = wcsrchr(g_dir, L'\\');
        if (s) s[1] = 0;
        wcscpy(g_log_path, g_dir); wcscat(g_log_path, L"championship.log");
        DeleteFileW(g_log_path);
        logf("championship loaded");
        champ_init();
#ifdef CHAMP_DEV
        dev_start();
#endif
        CloseHandle(CreateThread(nullptr, 0, init_thread, nullptr, 0, nullptr));
    }
    return TRUE;
}
