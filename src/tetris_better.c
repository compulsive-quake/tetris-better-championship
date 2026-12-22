// tetris-better-controls: custom gamepad control presets for Puyo Puyo Tetris 2 (Steam, patch 1.34).
//
// Up to 7 custom presets are read from tetris_better_profiles.ini in the game folder (written by
// tetris_better_editor.exe) and appear after "One-Hand" in Options > Gamepad Controls and in the
// per-player Controls setting on character select. The file is re-read whenever it changes.
// Without a file, a single built-in preset "X Hard Drop" is provided.
//
// Built as a proxy dinput8.dll placed next to PuyoPuyoTetris2.exe. The exe is protected by
// SteamStub, so its code is only decrypted after our DllMain runs: a worker thread waits for the
// expected bytes to appear, verifies every patch site, and only then installs the hooks.
// See NOTES.md for how each address was found.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include "profiles.h"

// ---------------------------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------------------------

static CRITICAL_SECTION g_log_cs;
static wchar_t g_dir[MAX_PATH];           // folder of this DLL (= game folder), with trailing '\'
static wchar_t g_log_path[MAX_PATH + 32];
static wchar_t g_profiles_path[MAX_PATH + 32];

static void logf(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
    buf[n++] = '\r';
    buf[n++] = '\n';
    EnterCriticalSection(&g_log_cs);
    HANDLE h = CreateFileW(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(h, buf, (DWORD)n, &w, NULL);
        CloseHandle(h);
    }
    LeaveCriticalSection(&g_log_cs);
}

// ---------------------------------------------------------------------------------------------
// dinput8.dll proxy exports (forwarded to the real system DLL)
// ---------------------------------------------------------------------------------------------

static HMODULE g_real_dinput8;

static FARPROC real_proc(const char *name) {
    if (!g_real_dinput8) {
        wchar_t path[MAX_PATH];
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        if (n == 0 || n > MAX_PATH - 16) return NULL;
        wcscat(path, L"\\dinput8.dll");
        g_real_dinput8 = LoadLibraryW(path);
        if (!g_real_dinput8) return NULL;
    }
    return GetProcAddress(g_real_dinput8, name);
}

typedef HRESULT(WINAPI *DirectInput8Create_t)(HINSTANCE, DWORD, const void *, void **, void *);
typedef HRESULT(WINAPI *DllGetClassObject_t)(const void *, const void *, void **);
typedef HRESULT(WINAPI *HresultVoid_t)(void);
typedef const void *(WINAPI *GetdfDIJoystick_t)(void);

HRESULT WINAPI proxy_DirectInput8Create(HINSTANCE inst, DWORD ver, const void *riid, void **out, void *outer) {
    DirectInput8Create_t f = (DirectInput8Create_t)real_proc("DirectInput8Create");
    return f ? f(inst, ver, riid, out, outer) : E_FAIL;
}
HRESULT WINAPI proxy_DllCanUnloadNow(void) {
    HresultVoid_t f = (HresultVoid_t)real_proc("DllCanUnloadNow");
    return f ? f() : S_FALSE;
}
HRESULT WINAPI proxy_DllGetClassObject(const void *clsid, const void *iid, void **out) {
    DllGetClassObject_t f = (DllGetClassObject_t)real_proc("DllGetClassObject");
    return f ? f(clsid, iid, out) : E_FAIL;
}
HRESULT WINAPI proxy_DllRegisterServer(void) {
    HresultVoid_t f = (HresultVoid_t)real_proc("DllRegisterServer");
    return f ? f() : E_FAIL;
}
HRESULT WINAPI proxy_DllUnregisterServer(void) {
    HresultVoid_t f = (HresultVoid_t)real_proc("DllUnregisterServer");
    return f ? f() : E_FAIL;
}
const void *WINAPI proxy_GetdfDIJoystick(void) {
    GetdfDIJoystick_t f = (GetdfDIJoystick_t)real_proc("GetdfDIJoystick");
    return f ? f() : NULL;
}

// ---------------------------------------------------------------------------------------------
// Game addresses (RVAs into PuyoPuyoTetris2.exe, Steam build "patch1_34")
// ---------------------------------------------------------------------------------------------

static uint8_t *g_base;
#define RVA(x) (g_base + (x))

enum {
    RVA_GET_KEY_MASK      = 0x0b8850, // u32 (this, preset, action, dirmask): reads rfl key_config
    RVA_TEXT_LOOKUP       = 0x424180, // entry* (key, lang): global UI text lookup
    RVA_TEXT_LOOKUP_IMPL  = 0x422930, // entry* (db, key, lang)
    RVA_TEXT_DB           = 0x1ed7ad0, // text database pointer
    RVA_KC_DIAGRAM        = 0x1e93a0, // KeyConfigTab: controller diagram + action labels
    RVA_KC_ANIM           = 0x1e9230, // KeyConfigTab: play per-preset layout animation
    RVA_KC_NAME           = 0x1eaf00, // KeyConfigTab: preset name panel
    RVA_KC_HELP           = 0x1ead90, // KeyConfigTab: preset help message
    RVA_KC_ANIM_INDEX     = 0x1e89a0, // int (this, int* value): cursor value -> animation index
    RVA_SKILL_GLYPHS      = 0x05e960, // const u32[3]* (preset, device): skill button glyphs
    RVA_GLYPHS_TABLE      = 0x7ba8b0, // u32[9][3]
    RVA_GLYPHS_TABLE_ALT  = 0x7ba920, // u32[9][3] (devices 7/8)
    RVA_PRESET_ROW        = 0x1d2e9b0, // static option-row descriptor {.., min=9, max=17, cur=9}
    RVA_SCENE_CONTROL     = 0x1d2f2e0, // char* "control"
    RVA_SCENE_CONTROL_LST = 0x1d2f2f0, // char* "control_list"
    RVA_PLAYER_PICKER     = 0x2e24f1, // character select: per-player control type, wraps 0..8
    RVA_GET_UI_OWNER      = 0x180d10, // obj* (obj*): owner that holds the UI layer at +0x50
    RVA_GET_SCENE_NAME    = 0x6c8a50, // const char* (obj*)
    RVA_SET_TEXT          = 0x387bb0, // void (layer, scene, cast, text_key)
};

#define PRESET_COUNT_ORIG 9         // custom profile i is preset 9 + i (save data: 4 bits)
#define ROW_FIRST_VALUE   9         // option-row value for preset 0
#define LAYOUT_ROW_VALUE  15        // "Expert" preset: its layout labels every button

// ---------------------------------------------------------------------------------------------
// Profiles (immutable once published; replaced as a whole when the file changes)
// ---------------------------------------------------------------------------------------------

typedef struct {
    uint8_t raw[0x40];
} TextEntry;

typedef struct {
    ProfileSet set;
    uint32_t glyphs[MAX_PROFILES][3];
    TextEntry *text[MAX_PROFILES][2][64]; // lazily built [profile][name/help][lang + 1]
} Profiles;

static Profiles *volatile g_profiles; // never freed: old sets may still be in use by the game
static CRITICAL_SECTION g_text_cs;

static const Profile *profile_for_preset(const Profiles *ps, int preset) {
    int i = preset - PRESET_COUNT_ORIG;
    return (ps && i >= 0 && i < ps->set.count) ? &ps->set.p[i] : NULL;
}

// Skill HUD glyph id for a button bit
static uint32_t glyph_for(uint32_t bit, uint32_t fallback) {
    switch (bit) {
    case BTN_LEFT: return 0;
    case BTN_RIGHT: return 1;
    case BTN_DOWN: return 2;
    case BTN_UP: return 3;
    case BTN_B: return 4;
    case BTN_A: return 5;
    case BTN_X: return 6;
    case BTN_Y: return 7;
    case BTN_LB: return 8;
    case BTN_RB: return 9;
    case BTN_LT: return 10;
    case BTN_RT: return 11;
    default: return fallback;
    }
}

static Profiles *build_profiles(const ProfileSet *set) {
    Profiles *ps = (Profiles *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *ps);
    if (!ps) return NULL;
    ps->set = *set;
    static const uint32_t normal_glyphs[3] = {6, 7, 11};
    for (int i = 0; i < set->count; i++)
        for (int s = 0; s < 3; s++)
            ps->glyphs[i][s] = glyph_for(set->p[i].bind[ACT_SKILL1 + s][0], normal_glyphs[s]);
    return ps;
}

// ---------------------------------------------------------------------------------------------
// Game function types
// ---------------------------------------------------------------------------------------------

typedef uint32_t (*GetKeyMask_t)(void *self, int preset, int action, uint32_t dirmask);
typedef void *(*TextLookupImpl_t)(void *db, const char *key, int lang);
typedef void (*ThisFn_t)(void *self);
typedef void *(*GetUiOwner_t)(void *obj);
typedef const char *(*GetSceneName_t)(void *obj);
typedef void (*SetText_t)(void *layer, const char *scene, const char *cast, const char *key);

static GetKeyMask_t orig_GetKeyMask;
static ThisFn_t orig_KcDiagram, orig_KcAnim, orig_KcName, orig_KcHelp;

static int *row_value(void *tab) {
    uint8_t *rows = *(uint8_t **)((uint8_t *)tab + 0x20);
    return (int *)(rows + 0x18);
}

static void *ui_layer(void *tab) {
    void *owner = ((GetUiOwner_t)RVA(RVA_GET_UI_OWNER))(*(void **)((uint8_t *)tab + 0x10));
    return *(void **)((uint8_t *)owner + 0x50);
}

static void set_text(void *layer, const char *scene, const char *cast, const char *key) {
    ((SetText_t)RVA(RVA_SET_TEXT))(layer, scene, cast, key);
}

// Option-row value of the Controls tab -> preset index
static int tab_preset(void *tab) { return *row_value(tab) - ROW_FIRST_VALUE; }

// ---------------------------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------------------------

// Gameplay: buttons bound to `action` in `preset`. Same evaluation as the original.
static uint32_t hk_GetKeyMask(void *self, int preset, int action, uint32_t dirmask) {
    if (preset < PRESET_COUNT_ORIG) return orig_GetKeyMask(self, preset, action, dirmask);
    const Profile *p = profile_for_preset(g_profiles, preset);
    if (!p) return orig_GetKeyMask(self, 0, action, dirmask); // stale choice: behave like Normal
    if ((unsigned)action >= ACTION_COUNT) return 0;
    uint32_t mask = 0;
    for (int i = 0; i < BINDS_PER_ACTION; i++) {
        uint32_t key = p->bind[action][i], dir = button_dir(key);
        if (!key) continue;
        if (dir != 0 && (dirmask & dir) == 0) continue;
        if (dir != 0 && !(dir & 4)) mask |= key;
        else mask |= (dirmask & 4) ? (key << 16) : key;
    }
    return mask;
}

// Text: "mydata_keyconfig_textNN" / "mydata_keyconfig_helpNN" for NN >= 09.
static void *make_entry(Profiles *ps, int idx, int which, int lang) {
    int slot = lang + 1; // lang is -1 ("current language") for UI text casts
    if (slot < 0 || slot >= 64) return NULL;
    const Profile *p = &ps->set.p[idx];
    EnterCriticalSection(&g_text_cs);
    TextEntry *e = ps->text[idx][which][slot];
    if (!e) {
        void *db = *(void **)RVA(RVA_TEXT_DB);
        const char *tmpl_key = which ? "mydata_keyconfig_help00" : "mydata_keyconfig_text00";
        uint8_t *tmpl = db ? ((TextLookupImpl_t)RVA(RVA_TEXT_LOOKUP_IMPL))(db, tmpl_key, lang) : NULL;
        if (tmpl) {
            e = (TextEntry *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *e);
            if (e) {
                memcpy(e->raw, tmpl, 0x28);
                const wchar_t *text = which ? p->help : p->name;
                if (!text[0]) text = which ? L"Custom controls." : L"Custom";
                const wchar_t *tmpl_text = *(const wchar_t **)(tmpl + 0x18);
                int tmpl_len = *(int *)(tmpl + 0x20);
                int tmpl_wlen = tmpl_text ? (int)wcslen(tmpl_text) : -1;
                int len = (int)wcslen(text) + (tmpl_len == tmpl_wlen + 1 ? 1 : 0);
                *(const wchar_t **)(e->raw + 0x18) = text;
                *(int *)(e->raw + 0x20) = len;
                ps->text[idx][which][slot] = e;
            }
        } else {
            logf("no template text entry for lang %d", lang);
        }
    }
    LeaveCriticalSection(&g_text_cs);
    return e;
}

static void *hk_TextLookup(const char *key, int lang) {
    void *db = *(void **)RVA(RVA_TEXT_DB);
    if (!db) return NULL;
    if (key && key[0] == 'm' && strncmp(key, "mydata_keyconfig_", 17) == 0) {
        const char *rest = key + 17;
        int which = -1;
        if (strncmp(rest, "text", 4) == 0) which = 0;
        else if (strncmp(rest, "help", 4) == 0) which = 1;
        const char *d = rest + 4;
        if (which >= 0 && d[0] >= '0' && d[0] <= '9' && d[1] >= '0' && d[1] <= '9' && d[2] == 0) {
            int preset = (d[0] - '0') * 10 + (d[1] - '0');
            Profiles *ps = g_profiles;
            if (profile_for_preset(ps, preset)) return make_entry(ps, preset - PRESET_COUNT_ORIG, which, lang);
        }
    }
    return ((TextLookupImpl_t)RVA(RVA_TEXT_LOOKUP_IMPL))(db, key, lang);
}

// Expert layout slots: (button, picture label, list row)
static const struct { uint32_t bit; const char *pic, *row; } SLOTS[] = {
    {BTN_UP, "sysf_btn_l_base_drop02", "sysf_list01"},
    {BTN_LEFT, "sysf_btn_l_base_move02", "sysf_list02"},
    {BTN_RIGHT, "sysf_btn_l_base_move01", "sysf_list03"},
    {BTN_DOWN, "sysf_btn_l_base_drop03", "sysf_list04"},
    {BTN_LB, "sysf_btn_LR_base_hold01", "sysf_list05"},
    {BTN_LT, "sysf_btn_LR_base_skill02", "sysf_list06"},
    {BTN_X, "sysf_btn_r_base_turn_01", "sysf_list07"},
    {BTN_Y, "sysf_btn_r_base_drop01", "sysf_list08"},
    {BTN_B, "sysf_btn_r_base_turn_02", "sysf_list09"},
    {BTN_A, "sysf_btn_r_base_drop02", "sysf_list10"},
    {BTN_RB, "sysf_btn_LR_base_drop01", "sysf_list11"},
    {BTN_RT, "sysf_btn_LR_base_skill01", NULL},
};

static const char *const ACTION_TEXT_KEYS[ACTION_COUNT] = {
    "mydata_keyconfig_moveleft", "mydata_keyconfig_moveright", "keyconfig_harddrop",
    "keyconfig_softdrop", "keyconfig_turnleft", "keyconfig_turnright", "keyconfig_hold",
    "keyconfig_skill_1", "keyconfig_skill_2", "keyconfig_skill_3",
};

static const char *label_for(const Profile *p, uint32_t bit) {
    for (int a = 0; a < ACTION_COUNT; a++)
        for (int k = 0; k < BINDS_PER_ACTION; k++)
            if (p->bind[a][k] == bit) return ACTION_TEXT_KEYS[a];
    return "keyconfig_null";
}

// Options > Gamepad Controls: draw the Expert layout, then relabel it from the profile.
static void hk_KcDiagram(void *tab) {
    int preset = tab_preset(tab);
    if (preset < PRESET_COUNT_ORIG) { orig_KcDiagram(tab); return; }
    const Profile *p = profile_for_preset(g_profiles, preset);
    int *v = row_value(tab), saved = *v;
    *v = p ? LAYOUT_ROW_VALUE : ROW_FIRST_VALUE;
    orig_KcDiagram(tab);
    *v = saved;
    if (!p) return;

    void *layer = ui_layer(tab);
    const char *ctl = *(const char **)RVA(RVA_SCENE_CONTROL);
    const char *lst = *(const char **)RVA(RVA_SCENE_CONTROL_LST);
    for (size_t i = 0; i < sizeof SLOTS / sizeof SLOTS[0]; i++) {
        const char *key = label_for(p, SLOTS[i].bit);
        set_text(layer, ctl, SLOTS[i].pic, key);
        if (SLOTS[i].row) set_text(layer, lst, SLOTS[i].row, key);
    }
}

static void hk_KcAnim(void *tab) {
    if (tab_preset(tab) < PRESET_COUNT_ORIG) { orig_KcAnim(tab); return; }
    int *v = row_value(tab), saved = *v;
    *v = LAYOUT_ROW_VALUE;
    orig_KcAnim(tab);
    *v = saved;
}

static void key_for(char *buf, size_t n, const char *kind, int preset) {
    snprintf(buf, n, "mydata_keyconfig_%s%02d", kind, preset);
}

static void hk_KcName(void *tab) {
    orig_KcName(tab);
    int preset = tab_preset(tab);
    if (preset < PRESET_COUNT_ORIG) return;
    char key[40];
    key_for(key, sizeof key, "text", preset);
    void *layer = ui_layer(tab);
    void *holder = **(void ***)((uint8_t *)tab + 0x48);
    const char *scene = ((GetSceneName_t)RVA(RVA_GET_SCENE_NAME))((uint8_t *)holder + 0x30);
    set_text(layer, scene, "sysf_panel_deco", key);
    scene = ((GetSceneName_t)RVA(RVA_GET_SCENE_NAME))((uint8_t *)holder + 0x30);
    set_text(layer, scene, "sysf_panel_base", key);
}

static void hk_KcHelp(void *tab) {
    orig_KcHelp(tab);
    int preset = tab_preset(tab);
    if (preset < PRESET_COUNT_ORIG) return;
    char key[40];
    key_for(key, sizeof key, "help", preset);
    set_text(ui_layer(tab), "message_window", "sysf_mess", key);
}

// Replaces a small leaf function: option-row value -> layout animation index.
static int hk_KcAnimIndex(void *tab, const int *value) {
    (void)tab;
    int v = *value;
    if (v >= ROW_FIRST_VALUE + PRESET_COUNT_ORIG) v = LAYOUT_ROW_VALUE;
    if (v >= ROW_FIRST_VALUE && v < ROW_FIRST_VALUE + PRESET_COUNT_ORIG) return v - ROW_FIRST_VALUE + 3;
    return 3;
}

// Replaces a small leaf function: skill glyphs for the HUD.
static const uint32_t *hk_SkillGlyphs(int preset, int device) {
    int alt = (unsigned)(device - 7) <= 1;
    if (preset >= PRESET_COUNT_ORIG) {
        Profiles *ps = g_profiles;
        if (!alt && profile_for_preset(ps, preset)) return ps->glyphs[preset - PRESET_COUNT_ORIG];
        preset = alt ? 6 : 0;
    }
    return (const uint32_t *)RVA(alt ? RVA_GLYPHS_TABLE_ALT : RVA_GLYPHS_TABLE) + (intptr_t)preset * 3;
}

// ---------------------------------------------------------------------------------------------
// Patching
// ---------------------------------------------------------------------------------------------

typedef struct {
    const char *name;
    uint32_t rva;
    const char *expect_hex; // bytes that must be present before patching
    int steal;              // prologue bytes relocated into a trampoline (0 = replace function)
    void *detour;
    void **orig;
} Hook;

static Hook g_hooks[] = {
    {"GetKeyMask", RVA_GET_KEY_MASK, "48895c240848896c2410488974241848", 15, (void *)hk_GetKeyMask, (void **)&orig_GetKeyMask},
    {"TextLookup", RVA_TEXT_LOOKUP, "488bc1488b0d4639ab014885c9740b44", 0, (void *)hk_TextLookup, NULL},
    {"KcDiagram", RVA_KC_DIAGRAM, "48895c24104889742418574883ec50488bd9488b", 15, (void *)hk_KcDiagram, (void **)&orig_KcDiagram},
    {"KcAnim", RVA_KC_ANIM, "48895c240848896c2410488974241848897c2420", 15, (void *)hk_KcAnim, (void **)&orig_KcAnim},
    {"KcName", RVA_KC_NAME, "48895c240848896c24104889742418574881ecc0", 15, (void *)hk_KcName, (void **)&orig_KcName},
    {"KcHelp", RVA_KC_HELP, "48895c24084889742410574881ecc0000000488b", 18, (void *)hk_KcHelp, (void **)&orig_KcHelp},
    {"KcAnimIndex", RVA_KC_ANIM_INDEX, "8b0283c0f783f8087743488d154f76e1", 0, (void *)hk_KcAnimIndex, NULL},
    {"SkillGlyphs", RVA_SKILL_GLYPHS, "83f9097d278d42f983f8014863c1488d", 0, (void *)hk_SkillGlyphs, NULL},
};

// Character select's per-player "Controls" picker (used by every player in local multiplayer):
//   2e24f1: b0 08        mov al, 8      (below 0 -> last preset)
//   2e24fa: 83 fa 08     cmp edx, 8     (above last preset -> 0)
// The two immediates are set to the last preset index (8 + number of custom profiles).
#define PICKER_EXPECT "b008eb0b33c90fb6c283fa08"
#define PICKER_IMM1 1
#define PICKER_IMM2 11

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static int bytes_match(const uint8_t *p, const char *hex) {
    for (size_t i = 0; hex[2 * i]; i++) {
        int b = (hexval(hex[2 * i]) << 4) | hexval(hex[2 * i + 1]);
        if (p[i] != (uint8_t)b) return 0;
    }
    return 1;
}

static void write_abs_jmp(uint8_t *at, const void *target) {
    at[0] = 0xFF; at[1] = 0x25;          // jmp qword ptr [rip+0]
    memset(at + 2, 0, 4);
    memcpy(at + 6, &target, 8);
}

static int install_hook(Hook *h) {
    uint8_t *site = RVA(h->rva);
    if (h->steal) {
        uint8_t *tramp = (uint8_t *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!tramp) return 0;
        memcpy(tramp, site, (size_t)h->steal);
        write_abs_jmp(tramp + h->steal, site + h->steal);
        FlushInstructionCache(GetCurrentProcess(), tramp, 64);
        *h->orig = tramp;
    }
    DWORD old;
    int len = h->steal > 14 ? h->steal : 14;
    if (!VirtualProtect(site, (SIZE_T)len, PAGE_EXECUTE_READWRITE, &old)) return 0;
    write_abs_jmp(site, h->detour);
    for (int i = 14; i < len; i++) site[i] = 0xCC;
    VirtualProtect(site, (SIZE_T)len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, (SIZE_T)len);
    return 1;
}

static int all_sites_ready(void) {
    for (size_t i = 0; i < sizeof g_hooks / sizeof g_hooks[0]; i++)
        if (!bytes_match(RVA(g_hooks[i].rva), g_hooks[i].expect_hex)) return 0;
    return bytes_match(RVA(RVA_PLAYER_PICKER), PICKER_EXPECT);
}

// Makes the Options selector and the character-select picker cover `count` custom presets.
static void apply_preset_count(int count) {
    int last = PRESET_COUNT_ORIG - 1 + count;
    ((int32_t *)RVA(RVA_PRESET_ROW + 0x10))[1] = ROW_FIRST_VALUE + last; // row max
    uint8_t *site = RVA(RVA_PLAYER_PICKER);
    DWORD old;
    if (VirtualProtect(site, 12, PAGE_EXECUTE_READWRITE, &old)) {
        site[PICKER_IMM1] = (uint8_t)last;
        site[PICKER_IMM2] = (uint8_t)last;
        VirtualProtect(site, 12, old, &old);
        FlushInstructionCache(GetCurrentProcess(), site, 12);
    }
}

// Reads the profiles file (or the built-in default) and publishes it.
static void load_profiles(void) {
    ProfileSet set;
    int r = profiles_load_file(g_profiles_path, &set);
    if (r == 0) {
        memset(&set, 0, sizeof set);
        set.count = 1;
        profile_init_x_hard_drop(&set.p[0]);
        logf("no %ls: using built-in \"X Hard Drop\"", PROFILES_FILE_NAME);
    } else if (r < 0) {
        logf("could not read %ls; keeping current profiles", PROFILES_FILE_NAME);
        return;
    } else {
        logf("loaded %d custom profile(s)", set.count);
    }
    Profiles *ps = build_profiles(&set);
    if (!ps) return;
    g_profiles = ps;
    apply_preset_count(set.count);
}

static int file_stamp(FILETIME *ft) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(g_profiles_path, GetFileExInfoStandard, &d)) {
        memset(ft, 0, sizeof *ft);
        return 0;
    }
    *ft = d.ftLastWriteTime;
    return 1;
}

static DWORD WINAPI patch_thread(void *arg) {
    (void)arg;
    // SteamStub decrypts .text after DLL initialisation; wait for the real code.
    DWORD start = GetTickCount();
    while (!all_sites_ready()) {
        if (GetTickCount() - start > 60000) {
            for (size_t i = 0; i < sizeof g_hooks / sizeof g_hooks[0]; i++)
                if (!bytes_match(RVA(g_hooks[i].rva), g_hooks[i].expect_hex))
                    logf("site %s (rva 0x%x) does not match", g_hooks[i].name, g_hooks[i].rva);
            if (!bytes_match(RVA(RVA_PLAYER_PICKER), PICKER_EXPECT))
                logf("site PlayerPicker (rva 0x%x) does not match", RVA_PLAYER_PICKER);
            logf("unsupported game version: mod disabled, nothing was patched");
            return 0;
        }
        Sleep(1);
    }

    int32_t *row = (int32_t *)RVA(RVA_PRESET_ROW + 0x10); // {min, max, cur}
    if (row[0] != ROW_FIRST_VALUE || row[1] != ROW_FIRST_VALUE + PRESET_COUNT_ORIG - 1) {
        logf("preset row descriptor unexpected (%d..%d): mod disabled", row[0], row[1]);
        return 0;
    }

    FILETIME stamp;
    file_stamp(&stamp);
    load_profiles();

    for (size_t i = 0; i < sizeof g_hooks / sizeof g_hooks[0]; i++) {
        if (!install_hook(&g_hooks[i])) {
            logf("failed to install hook %s", g_hooks[i].name);
            return 0;
        }
    }
    logf("installed (%u ms after load)", (unsigned)(GetTickCount() - start));

    // Pick up edits from the profile editor while the game runs.
    for (;;) {
        Sleep(1000);
        FILETIME now;
        file_stamp(&now);
        if (CompareFileTime(&now, &stamp) != 0) {
            stamp = now;
            Sleep(100); // let the writer finish
            load_profiles();
        }
    }
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_log_cs);
        InitializeCriticalSection(&g_text_cs);
        g_base = (uint8_t *)GetModuleHandleW(NULL);
        DWORD n = GetModuleFileNameW(inst, g_dir, MAX_PATH);
        wchar_t *slash = (n && n < MAX_PATH) ? wcsrchr(g_dir, L'\\') : NULL;
        if (slash) slash[1] = 0;
        else g_dir[0] = 0;
        wcscpy(g_log_path, g_dir);
        wcscat(g_log_path, L"tetris_better.log");
        wcscpy(g_profiles_path, g_dir);
        wcscat(g_profiles_path, PROFILES_FILE_NAME);
        DeleteFileW(g_log_path);
        logf("tetris-better-controls loaded, exe base %p", (void *)g_base);
        HANDLE t = CreateThread(NULL, 0, patch_thread, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
