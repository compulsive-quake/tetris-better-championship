// Developer harness (only in DEV builds): a named pipe that lets a script press simulated pads, peek at
// memory, run code on the game's main thread and take screenshots. Never part of a release build.
#ifdef CHAMP_DEV
#include "game.h"
enum { IAT_FG = 0x782700, IAT_FOCUS = 0x7826d0, IAT_ACTIVE = 0x782810, IAT_QPC = 0x7824e8, IAT_KEY = 0x7827a0 };

volatile LONG g_dev_pad_mask;           // simulated pads that are connected
XINPUT_GAMEPAD g_dev_pads[4];
static volatile LONG g_dev_frames[4];
char g_dev_shot[MAX_PATH];              // non-empty: Present writes a BMP there and clears it
static struct { volatile LONG state; uint32_t rva; uint64_t a[4]; uint64_t ret; } g_call;

typedef int (*StatFn)(...);
static int stat_ok() { return 1; }
static void block_steam_stats() {
    HMODULE m = GetModuleHandleW(L"steam_api64.dll");
    if (!m) return;
    auto user = (int (*)())GetProcAddress(m, "SteamAPI_GetHSteamUser");
    auto find = (void *(*)(int, const char *))GetProcAddress(m, "SteamInternal_FindOrCreateUserInterface");
    void ***p = (user && find) ? (void ***)find(user(), "STEAMUSERSTATS_INTERFACE_VERSION012") : nullptr;
    if (!p) return;
    static int done;
    if (done) return;
    done = 1;
    // SetStat x2, UpdateAvgRateStat, SetAchievement, ClearAchievement, StoreStats, IndicateAchievementProgress
    static const int idx[] = {3, 4, 5, 7, 8, 10, 13};
    void **vt = *p;
    DWORD old;
    VirtualProtect(vt, 14 * 8, PAGE_EXECUTE_READWRITE, &old);
    for (int i : idx) vt[i] = (void *)stat_ok;
    logf("dev: steam stats blocked");
}

static HWND g_hwnd;
static BOOL CALLBACK find_wnd(HWND h, LPARAM) {
    DWORD pid; char c[64] = "";
    GetWindowThreadProcessId(h, &pid); GetWindowTextA(h, c, 64);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && strstr(c, "Puyo")) { g_hwnd = h; return FALSE; }
    return TRUE;
}
static HWND WINAPI fake_wnd() { return g_hwnd; }
volatile LONG g_speed = 1;
static void WINAPI fast_sleep(DWORD ms) { Sleep(g_speed > 1 && ms < 100 ? 0 : ms); }
static DWORD WINAPI fast_sleepex(DWORD ms, BOOL a) { return SleepEx(g_speed > 1 && ms < 100 ? 0 : ms, a); }
static BOOL WINAPI fast_qpc(LARGE_INTEGER *t) { // continuous when the speed changes
    static SRWLOCK l = SRWLOCK_INIT; static LONGLONG last, acc;
    LARGE_INTEGER n; QueryPerformanceCounter(&n);
    AcquireSRWLockExclusive(&l);
    if (!last) last = acc = n.QuadPart;
    acc += (n.QuadPart - last) * g_speed; last = n.QuadPart; t->QuadPart = acc;
    ReleaseSRWLockExclusive(&l);
    return TRUE;
}
static volatile LONG g_mouse_x = -5, g_mouse_y = -5, g_mouse_b; // the test's own pointer, window pixels
static volatile LONG g_held_key;
static SHORT WINAPI no_key(int k) { return (k == VK_LBUTTON && (g_mouse_b & 1)) || (k && k == g_held_key) ? (SHORT)0x8000 : 0; } // the tester may be typing in another window
static BOOL WINAPI fake_cursor(POINT *p) { p->x = g_mouse_x; p->y = g_mouse_y; return ClientToScreen(g_hwnd, p); }
static volatile LONG g_start = -1;
static void iat(uint32_t rva, void *f) { DWORD o; VirtualProtect(RVA(rva), 8, PAGE_READWRITE, &o); *(void **)RVA(rva) = f; }

void dev_tick() { // game main thread
    if (!g_hwnd) {
        EnumWindows(find_wnd, 0);
        if (g_hwnd) { iat(IAT_FG, (void *)fake_wnd); iat(IAT_FOCUS, (void *)fake_wnd); iat(IAT_ACTIVE, (void *)fake_wnd); iat(IAT_QPC, (void *)fast_qpc); iat(IAT_KEY, (void *)no_key); iat(0x782270, (void *)fast_sleep); iat(0x782360, (void *)fast_sleepex);
            void *real = (void *)GetProcAddress(GetModuleHandleW(L"user32"), "GetCursorPos");
            for (uint32_t a = 0x782000; a < 0x783000; a += 8) if (*(void **)RVA(a) == real) { iat(a, (void *)fake_cursor); logf("dev: pointer at %x", a); }
        }
    }
    if (g_start >= 0) { game_start(g_start & 255, g_start >> 8 & 255, g_start >> 16); g_start = -1; }
    block_steam_stats();
    if (g_call.state == 1) {
        typedef uint64_t (*F)(uint64_t, uint64_t, uint64_t, uint64_t);
        g_call.ret = ((F)RVA(g_call.rva))(g_call.a[0], g_call.a[1], g_call.a[2], g_call.a[3]);
        g_call.state = 2;
    }
    for (int i = 0; i < 4; i++)
        if (g_dev_frames[i] > 0 && InterlockedDecrement(&g_dev_frames[i]) == 0) memset(&g_dev_pads[i], 0, sizeof g_dev_pads[i]);
}

static int readable(const void *p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (uint8_t *)p + n <= (uint8_t *)mi.BaseAddress + mi.RegionSize;
}

static DWORD WINAPI pipe_thread(void *) {
    static char in[65536], out[262144];
    for (;;) {
        HANDLE h = CreateNamedPipeA("\\\\.\\pipe\\ppt2champ", PIPE_ACCESS_DUPLEX, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE, 1,
                                    sizeof out, sizeof in, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return 0;
        ConnectNamedPipe(h, nullptr);
        DWORD n, w;
        while (ReadFile(h, in, sizeof in - 1, &n, nullptr)) {
            in[n] = 0;
            strcpy(out, "ok");
            unsigned long long a[6] = {0};
            char s[300] = "";
            if (sscanf(in, "r %llx %llu", &a[0], &a[1]) == 2) { // absolute, or RVA when small
                uint8_t *p = a[0] < 0x4000000 ? RVA(a[0]) : (uint8_t *)a[0];
                if (a[1] > 100000) a[1] = 100000;
                if (readable(p, a[1])) for (unsigned i = 0; i < a[1]; i++) sprintf(out + 2 * i, "%02x", p[i]);
                else strcpy(out, "bad");
            } else if (sscanf(in, "w %llx %299s", &a[0], s) == 2) {
                uint8_t *p = a[0] < 0x4000000 ? RVA(a[0]) : (uint8_t *)a[0];
                size_t k = strlen(s) / 2;
                DWORD old;
                VirtualProtect(p, k, PAGE_EXECUTE_READWRITE, &old);
                for (size_t i = 0; i < k; i++) { unsigned b; sscanf(s + 2 * i, "%2x", &b); p[i] = (uint8_t)b; }
            } else if (sscanf(in, "conn %llx", &a[0]) == 1) g_dev_pad_mask = (LONG)a[0];
            else if (sscanf(in, "pad %llu %llx %llu", &a[0], &a[1], &a[2]) == 3 && a[0] < 4) {
                g_dev_pads[a[0]].wButtons = (WORD)a[1];
                g_dev_frames[a[0]] = (LONG)a[2];
            } else if (sscanf(in, "call %llx %llx %llx %llx %llx", &a[0], &a[1], &a[2], &a[3], &a[4]) >= 1) {
                g_call.rva = (uint32_t)a[0];
                memcpy(g_call.a, a + 1, 32);
                g_call.state = 1;
                for (int i = 0; i < 300 && g_call.state != 2; i++) Sleep(10);
                sprintf(out, g_call.state == 2 ? "%llx" : "timeout", (unsigned long long)g_call.ret);
                g_call.state = 0;
            } else if (sscanf(in, "start %llu %llu %llu", &a[0], &a[1], &a[2]) == 3) g_start = (LONG)(a[0] | a[1] << 8 | a[2] << 16);
            else if (sscanf(in, "mouse %llu %llu %llu", &a[0], &a[1], &a[2]) == 3) { g_mouse_x = (LONG)a[0]; g_mouse_y = (LONG)a[1]; g_mouse_b = (LONG)a[2]; }
            else if (sscanf(in, "key %llu", &a[0]) == 1) g_held_key = (LONG)a[0];
            else if (sscanf(in, "speed %llu", &a[0]) == 1) g_speed = (LONG)a[0];
            else if (sscanf(in, "shot %259[^\n]", s) == 1) {
                strcpy(g_dev_shot, s);
                for (int i = 0; i < 200 && g_dev_shot[0]; i++) Sleep(10);
                if (g_dev_shot[0]) strcpy(out, "timeout");
            } else if (!strncmp(in, "base", 4)) sprintf(out, "%p", (void *)g_base);
            else strcpy(out, "?");
            if (!WriteFile(h, out, (DWORD)strlen(out), &w, nullptr)) break;
        }
        DisconnectNamedPipe(h);
        CloseHandle(h);
    }
}
static LONG CALLBACK on_crash(EXCEPTION_POINTERS *e) { // where did it go wrong?
    static volatile LONG n;
    DWORD c = e->ExceptionRecord->ExceptionCode;
    if ((c != 0xc0000005 && c != 0xc00000fd && c != 0xc0000374 && c != 0xc000001d && c != 0xc0000409) || InterlockedIncrement(&n) > 3) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE me = nullptr;
    GetModuleHandleExW(6, (LPCWSTR)(void *)on_crash, &me);
    CONTEXT *x = e->ContextRecord;
    logf("CRASH %08lx at %p (exe+%llx, mod+%llx) address %llx | rax %llx rcx %llx rdx %llx r8 %llx rbx %llx rdi %llx rsi %llx", c, (void *)x->Rip, x->Rip - (uint64_t)g_base, x->Rip - (uint64_t)me,
         (uint64_t)e->ExceptionRecord->ExceptionInformation[1], x->Rax, x->Rcx, x->Rdx, x->R8, x->Rbx, x->Rdi, x->Rsi);
    uint64_t *sp = (uint64_t *)x->Rsp;
    for (int i = 0, k = 0; i < 400 && k < 24 && readable(sp + i, 8); i++) {
        HMODULE m = nullptr; wchar_t f[MAX_PATH] = L"";
        if (sp[i] < 0x10000 || !GetModuleHandleExW(6, (LPCWSTR)sp[i], &m) || !m) continue;
        GetModuleFileNameW(m, f, MAX_PATH);
        const wchar_t *b = wcsrchr(f, L'\\');
        logf("  +%x %ls+%llx", i * 8, b ? b + 1 : f, sp[i] - (uint64_t)m); k++;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
// Test runs stay in the background: in this process nothing may activate a window or touch the real pointer.
static LRESULT CALLBACK no_activate(int code, WPARAM w, LPARAM l) { return code == HCBT_ACTIVATE || code == HCBT_SETFOCUS ? 1 : CallNextHookEx(nullptr, code, w, l); }
static BOOL WINAPI show_quietly(HWND h, int how) {
    if (how == SW_HIDE) return ShowWindowAsync(h, how);
    return SetWindowPos(h, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
static void stub(const char *name, const void *code, int n) {
    void *f = (void *)GetProcAddress(GetModuleHandleW(L"user32"), name);
    DWORD old;
    if (!f || !VirtualProtect(f, n, PAGE_EXECUTE_READWRITE, &old)) { logf("dev: %s not stubbed", name); return; }
    memcpy(f, code, n); VirtualProtect(f, n, old, &old); FlushInstructionCache(GetCurrentProcess(), f, n);
}
static void stay_in_background() { // called on the main thread, before the game's own code runs
    SetWindowsHookExW(WH_CBT, no_activate, nullptr, GetCurrentThreadId());
    static const char *const off[] = {"SetForegroundWindow", "BringWindowToTop", "SetActiveWindow", "SetFocus", "SetCapture", "SetCursorPos", "ClipCursor", "SwitchToThisWindow"};
    for (auto n : off) stub(n, "\xb8\x01\x00\x00\x00\xc3", 6); // return 1
    uint8_t j[14] = {0xff, 0x25, 0, 0, 0, 0}; void *to = (void *)show_quietly; memcpy(j + 6, &to, 8);
    stub("ShowWindow", j, 14);
}
void dev_start() { stay_in_background(); AddVectoredExceptionHandler(1, on_crash); CloseHandle(CreateThread(nullptr, 0, pipe_thread, nullptr, 0, nullptr)); }
#endif
