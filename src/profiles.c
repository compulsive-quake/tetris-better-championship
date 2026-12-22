#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "profiles.h"

const ButtonInfo BUTTONS[BUTTON_COUNT] = {
    {"Up", L"D-Pad Up", BTN_UP},       {"Down", L"D-Pad Down", BTN_DOWN},
    {"Left", L"D-Pad Left", BTN_LEFT}, {"Right", L"D-Pad Right", BTN_RIGHT},
    {"A", L"A", BTN_A},                {"B", L"B", BTN_B},
    {"X", L"X", BTN_X},                {"Y", L"Y", BTN_Y},
    {"LB", L"LB", BTN_LB},             {"RB", L"RB", BTN_RB},
    {"LT", L"LT", BTN_LT},             {"RT", L"RT", BTN_RT},
};

const ActionInfo ACTIONS[ACTION_COUNT] = {
    {"move_left", L"Move Left"},
    {"move_right", L"Move Right"},
    {"hard_drop", L"Quick/Hard Drop"},
    {"soft_drop", L"Fast/Soft Drop"},
    {"rotate_left", L"Rotate Left"},
    {"rotate_right", L"Rotate Right"},
    {"hold", L"Hold"},
    {"skill1", L"Skill 1"},
    {"skill2", L"Skill 2"},
    {"skill3", L"Skill 3"},
};

uint32_t button_dir(uint32_t bit) {
    return (bit & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)) ? 3 : 0;
}

const ButtonInfo *button_by_bit(uint32_t bit) {
    for (int i = 0; i < BUTTON_COUNT; i++)
        if (BUTTONS[i].bit == bit) return &BUTTONS[i];
    return NULL;
}

static void set_binds(Profile *p, const uint32_t (*b)[BINDS_PER_ACTION]) {
    memcpy(p->bind, b, sizeof p->bind);
}

void profile_init_x_hard_drop(Profile *p) {
    static const uint32_t b[ACTION_COUNT][BINDS_PER_ACTION] = {
        {BTN_LEFT}, {BTN_RIGHT}, {BTN_X}, {BTN_Y}, {BTN_A}, {BTN_B},
        {BTN_RB, BTN_LB}, {BTN_Y}, {BTN_LT}, {BTN_RT},
    };
    memset(p, 0, sizeof *p);
    wcscpy(p->name, L"X Hard Drop");
    wcscpy(p->help, L"D-Pad Up/Down are not used.\n* X: Quick/Hard Drop. Y: Fast/Soft Drop.");
    set_binds(p, b);
}

void profile_init_normal(Profile *p, const wchar_t *name) {
    static const uint32_t b[ACTION_COUNT][BINDS_PER_ACTION] = {
        {BTN_LEFT}, {BTN_RIGHT}, {BTN_UP}, {BTN_DOWN}, {BTN_A}, {BTN_B},
        {BTN_RB, BTN_LB}, {BTN_X}, {BTN_Y}, {BTN_RT},
    };
    memset(p, 0, sizeof *p);
    wcsncpy(p->name, name, PROFILE_NAME_LEN - 1);
    wcscpy(p->help, L"Custom controls.");
    set_binds(p, b);
}

// ---------------------------------------------------------------------------------------------

static void utf8_to_wide(const char *s, size_t n, wchar_t *out, int cap) {
    int w = MultiByteToWideChar(CP_UTF8, 0, s, (int)n, out, cap - 1);
    out[w > 0 ? w : 0] = 0;
}

// "\n" -> newline, "\\" -> backslash
static void unescape(wchar_t *s) {
    wchar_t *d = s;
    for (; *s; s++) {
        if (s[0] == L'\\' && s[1] == L'n') { *d++ = L'\n'; s++; }
        else if (s[0] == L'\\' && s[1] == L'\\') { *d++ = L'\\'; s++; }
        else *d++ = *s;
    }
    *d = 0;
}

static int ieq(const char *a, size_t an, const char *b) {
    size_t bn = strlen(b);
    if (an != bn) return 0;
    for (size_t i = 0; i < an; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

static void trim(const char **s, size_t *n) {
    while (*n && (**s == ' ' || **s == '\t')) { (*s)++; (*n)--; }
    while (*n && ((*s)[*n - 1] == ' ' || (*s)[*n - 1] == '\t' || (*s)[*n - 1] == '\r')) (*n)--;
}

static void parse_binds(const char *v, size_t n, uint32_t out[BINDS_PER_ACTION]) {
    int k = 0;
    memset(out, 0, sizeof(uint32_t) * BINDS_PER_ACTION);
    while (n && k < BINDS_PER_ACTION) {
        size_t m = 0;
        while (m < n && v[m] != ',') m++;
        const char *t = v;
        size_t tn = m;
        trim(&t, &tn);
        for (int i = 0; i < BUTTON_COUNT; i++)
            if (ieq(t, tn, BUTTONS[i].ini)) {
                if (k == 0 || out[0] != BUTTONS[i].bit) out[k++] = BUTTONS[i].bit;
                break;
            }
        if (m == n) break;
        v += m + 1;
        n -= m + 1;
    }
}

int profiles_parse(const char *text, size_t len, ProfileSet *out) {
    memset(out, 0, sizeof *out);
    if (len >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) {
        text += 3;
        len -= 3;
    }
    Profile *cur = NULL;
    size_t pos = 0;
    while (pos < len) {
        size_t end = pos;
        while (end < len && text[end] != '\n') end++;
        const char *line = text + pos;
        size_t n = end - pos;
        pos = end + 1;
        trim(&line, &n);
        if (n == 0 || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            cur = NULL;
            if (ieq(line, n, "[profile]") && out->count < MAX_PROFILES) {
                cur = &out->p[out->count++];
                memset(cur, 0, sizeof *cur);
                swprintf(cur->name, PROFILE_NAME_LEN, L"Custom %d", out->count);
            }
            continue;
        }
        if (!cur) continue;
        size_t eq = 0;
        while (eq < n && line[eq] != '=') eq++;
        if (eq == n) continue;
        const char *k = line, *v = line + eq + 1;
        size_t kn = eq, vn = n - eq - 1;
        trim(&k, &kn);
        trim(&v, &vn);
        if (ieq(k, kn, "name")) {
            utf8_to_wide(v, vn, cur->name, PROFILE_NAME_LEN);
        } else if (ieq(k, kn, "help")) {
            utf8_to_wide(v, vn, cur->help, PROFILE_HELP_LEN);
            unescape(cur->help);
        } else {
            for (int a = 0; a < ACTION_COUNT; a++)
                if (ieq(k, kn, ACTIONS[a].ini)) parse_binds(v, vn, cur->bind[a]);
        }
    }
    return out->count;
}

int profiles_load_file(const wchar_t *path, ProfileSet *out) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : -1;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart > (1 << 20)) {
        CloseHandle(h);
        return -1;
    }
    DWORD n = (DWORD)size.QuadPart, got = 0;
    char *buf = (char *)HeapAlloc(GetProcessHeap(), 0, n + 1);
    if (!buf) { CloseHandle(h); return -1; }
    BOOL ok = ReadFile(h, buf, n, &got, NULL);
    CloseHandle(h);
    if (!ok) { HeapFree(GetProcessHeap(), 0, buf); return -1; }
    profiles_parse(buf, got, out);
    HeapFree(GetProcessHeap(), 0, buf);
    return 1;
}

// ---------------------------------------------------------------------------------------------

typedef struct {
    char *p;
    size_t n, cap;
} Buf;

static void put(Buf *b, const char *s, size_t n) {
    if (b->n + n > b->cap) {
        size_t cap = (b->cap ? b->cap * 2 : 4096) + n;
        char *np = b->p ? (char *)HeapReAlloc(GetProcessHeap(), 0, b->p, cap)
                        : (char *)HeapAlloc(GetProcessHeap(), 0, cap);
        if (!np) return;
        b->p = np;
        b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
}
static void puts_(Buf *b, const char *s) { put(b, s, strlen(s)); }

static void put_wide(Buf *b, const wchar_t *w, int escape) {
    wchar_t tmp[PROFILE_HELP_LEN * 2];
    size_t j = 0;
    for (size_t i = 0; w[i] && j < sizeof tmp / sizeof tmp[0] - 2; i++) {
        if (escape && w[i] == L'\\') { tmp[j++] = L'\\'; tmp[j++] = L'\\'; }
        else if (escape && w[i] == L'\n') { tmp[j++] = L'\\'; tmp[j++] = L'n'; }
        else if (w[i] == L'\r' || w[i] == L'\n') continue;
        else tmp[j++] = w[i];
    }
    tmp[j] = 0;
    char out[PROFILE_HELP_LEN * 8];
    int n = WideCharToMultiByte(CP_UTF8, 0, tmp, -1, out, sizeof out, NULL, NULL);
    if (n > 1) put(b, out, (size_t)n - 1);
}

int profiles_save_file(const wchar_t *path, const ProfileSet *set) {
    Buf b = {0};
    puts_(&b, "; tetris-better-controls custom controller profiles (edit with tetris_better_editor.exe).\r\n"
              "; Buttons: Up Down Left Right A B X Y LB RB LT RT. Up to two per action, comma separated.\r\n"
              "; Up to 7 profiles. They appear after One-Hand in Options > Gamepad Controls.\r\n");
    for (int i = 0; i < set->count; i++) {
        const Profile *p = &set->p[i];
        puts_(&b, "\r\n[profile]\r\nname=");
        put_wide(&b, p->name, 0);
        puts_(&b, "\r\nhelp=");
        put_wide(&b, p->help, 1);
        puts_(&b, "\r\n");
        for (int a = 0; a < ACTION_COUNT; a++) {
            puts_(&b, ACTIONS[a].ini);
            puts_(&b, "=");
            int first = 1;
            for (int k = 0; k < BINDS_PER_ACTION; k++) {
                const ButtonInfo *bi = button_by_bit(p->bind[a][k]);
                if (!bi) continue;
                if (!first) puts_(&b, ",");
                puts_(&b, bi->ini);
                first = 0;
            }
            puts_(&b, "\r\n");
        }
    }
    if (!b.p) return 0;

    // Write to a temp file, then replace, so the game never reads a half-written file.
    wchar_t tmp[MAX_PATH + 8];
    if (wcslen(path) >= MAX_PATH) { HeapFree(GetProcessHeap(), 0, b.p); return 0; }
    wcscpy(tmp, path);
    wcscat(tmp, L".tmp");
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    int ok = 0;
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        ok = WriteFile(h, b.p, (DWORD)b.n, &w, NULL) && w == b.n;
        CloseHandle(h);
        if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!ok) DeleteFileW(tmp);
    }
    HeapFree(GetProcessHeap(), 0, b.p);
    return ok;
}
