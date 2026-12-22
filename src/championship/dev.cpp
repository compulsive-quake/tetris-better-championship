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
static SHORT WINAPI no_key(int) { return 0; } // the tester may be typing in another window
static volatile LONG g_start = -1;
static void iat(uint32_t rva, void *f) { DWORD o; VirtualProtect(RVA(rva), 8, PAGE_READWRITE, &o); *(void **)RVA(rva) = f; }

void dev_tick() { // game main thread
    if (!g_hwnd) {
        EnumWindows(find_wnd, 0);
        if (g_hwnd) { iat(IAT_FG, (void *)fake_wnd); iat(IAT_FOCUS, (void *)fake_wnd); iat(IAT_ACTIVE, (void *)fake_wnd); iat(IAT_QPC, (void *)fast_qpc); iat(IAT_KEY, (void *)no_key); iat(0x782270, (void *)fast_sleep); iat(0x782360, (void *)fast_sleepex); }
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
void dev_start() { CloseHandle(CreateThread(nullptr, 0, pipe_thread, nullptr, 0, nullptr)); }
#endif
