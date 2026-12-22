// tetris_better_editor.exe: edits the custom controller profiles that the tetris-better-controls mod
// (dinput8.dll) loads into Puyo Puyo Tetris 2. Writes tetris_better_profiles.ini into the game
// folder; the running game picks up changes the next time Options > Gamepad Controls is opened.

#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "profiles.h"

enum {
    ID_LIST = 100, ID_ADD, ID_DUP, ID_DEL, ID_UP, ID_DOWN,
    ID_NAME, ID_HELP, ID_SAVE, ID_REVERT, ID_BROWSE, ID_FOLDER, ID_STATUS,
    ID_COMBO = 200, // + action * 2 + slot
};

static HINSTANCE g_inst;
static HWND g_wnd, g_list, g_name, g_help, g_folder, g_status, g_save;
static HWND g_combo[ACTION_COUNT][BINDS_PER_ACTION];
static HWND g_profile_controls[64];
static int g_profile_control_count;
static HFONT g_font, g_bold;
static int g_dpi = 96;

static ProfileSet g_set;
static int g_sel = -1;
static int g_dirty;
static int g_loading; // suppress change notifications while filling controls
static wchar_t g_game_dir[MAX_PATH];

static int S(int v) { return MulDiv(v, g_dpi, 96); }

// ---------------------------------------------------------------------------------------------
// Game folder
// ---------------------------------------------------------------------------------------------

static int is_game_dir(const wchar_t *dir) {
    wchar_t p[MAX_PATH + 32];
    if (wcslen(dir) >= MAX_PATH) return 0;
    swprintf(p, MAX_PATH + 32, L"%ls\\PuyoPuyoTetris2.exe", dir);
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static int try_dir(const wchar_t *dir) {
    if (!is_game_dir(dir)) return 0;
    wcsncpy(g_game_dir, dir, MAX_PATH - 1);
    return 1;
}

// Looks next to this exe, then in every Steam library listed in libraryfolders.vdf.
static void find_game_dir(void) {
    wchar_t dir[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH);
    wchar_t *slash = (n && n < MAX_PATH) ? wcsrchr(dir, L'\\') : NULL;
    if (slash) { *slash = 0; if (try_dir(dir)) return; }

    wchar_t steam[MAX_PATH] = L"";
    DWORD size = sizeof steam;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, NULL,
                     steam, &size) == ERROR_SUCCESS) {
        for (wchar_t *c = steam; *c; c++) if (*c == L'/') *c = L'\\';
        wchar_t vdf[MAX_PATH + 64];
        swprintf(vdf, MAX_PATH + 64, L"%ls\\steamapps\\libraryfolders.vdf", steam);
        swprintf(dir, MAX_PATH, L"%ls\\steamapps\\common\\PuyoPuyoTetris2", steam);
        if (try_dir(dir)) return;
        FILE *f = _wfopen(vdf, L"rb");
        if (f) {
            char line[1024];
            while (fgets(line, sizeof line, f)) {
                char *k = strstr(line, "\"path\"");
                if (!k) continue;
                char *a = strchr(k + 6, '"');
                char *b = a ? strrchr(a + 1, '"') : NULL;
                if (!a || !b || b <= a + 1) continue;
                *b = 0;
                char path[MAX_PATH];
                size_t j = 0;
                for (char *c = a + 1; *c && j < sizeof path - 1; c++) {
                    if (c[0] == '\\' && c[1] == '\\') c++; // VDF escapes backslashes
                    path[j++] = *c;
                }
                path[j] = 0;
                wchar_t wpath[MAX_PATH];
                MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH);
                swprintf(dir, MAX_PATH, L"%ls\\steamapps\\common\\PuyoPuyoTetris2", wpath);
                if (try_dir(dir)) { fclose(f); return; }
            }
            fclose(f);
        }
    }
    try_dir(L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\PuyoPuyoTetris2");
}

static void profiles_path(wchar_t *out) {
    swprintf(out, MAX_PATH + 40, L"%ls\\%ls", g_game_dir, PROFILES_FILE_NAME);
}

// ---------------------------------------------------------------------------------------------
// UI state
// ---------------------------------------------------------------------------------------------

static void set_status(const wchar_t *fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    vswprintf(buf, 512, fmt, ap);
    va_end(ap);
    SetWindowTextW(g_status, buf);
}

static void update_title(void) {
    SetWindowTextW(g_wnd, g_dirty ? L"tetris-better-controls profile editor *" : L"tetris-better-controls profile editor");
}

static void mark_dirty(void) {
    if (!g_dirty) { g_dirty = 1; update_title(); }
}

// Lists buttons bound to more than one action in the selected profile.
static void check_conflicts(void) {
    if (g_sel < 0) { set_status(L""); return; }
    const Profile *p = &g_set.p[g_sel];
    wchar_t msg[512] = L"";
    for (int b = 0; b < BUTTON_COUNT; b++) {
        int uses = 0;
        for (int a = 0; a < ACTION_COUNT; a++)
            for (int k = 0; k < BINDS_PER_ACTION; k++)
                if (p->bind[a][k] == BUTTONS[b].bit) uses++;
        if (uses > 1) {
            if (!msg[0]) wcscpy(msg, L"Note: used for several actions: ");
            else wcscat(msg, L", ");
            wcscat(msg, BUTTONS[b].label);
        }
    }
    if (!p->bind[ACT_MOVE_LEFT][0] || !p->bind[ACT_MOVE_RIGHT][0])
        wcscat(msg, msg[0] ? L". Move Left/Right are not both bound." : L"Move Left/Right are not both bound.");
    set_status(L"%ls", msg);
}

static void refresh_list(void) {
    g_loading = 1;
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_set.count; i++) {
        wchar_t item[PROFILE_NAME_LEN + 16];
        swprintf(item, PROFILE_NAME_LEN + 16, L"%d. %ls", i + 1, g_set.p[i].name[0] ? g_set.p[i].name : L"(unnamed)");
        SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)item);
    }
    if (g_sel >= g_set.count) g_sel = g_set.count - 1;
    SendMessageW(g_list, LB_SETCURSEL, (WPARAM)g_sel, 0);
    g_loading = 0;
}

static void show_profile(void) {
    g_loading = 1;
    int on = g_sel >= 0;
    for (int i = 0; i < g_profile_control_count; i++) EnableWindow(g_profile_controls[i], on);
    const Profile *p = on ? &g_set.p[g_sel] : NULL;
    SetWindowTextW(g_name, p ? p->name : L"");
    // edit controls want CRLF line breaks
    wchar_t help[PROFILE_HELP_LEN * 2] = L"";
    if (p) {
        size_t j = 0;
        for (size_t i = 0; p->help[i] && j < sizeof help / sizeof help[0] - 2; i++) {
            if (p->help[i] == L'\n') help[j++] = L'\r';
            help[j++] = p->help[i];
        }
        help[j] = 0;
    }
    SetWindowTextW(g_help, help);
    for (int a = 0; a < ACTION_COUNT; a++)
        for (int k = 0; k < BINDS_PER_ACTION; k++) {
            int idx = 0;
            if (p)
                for (int b = 0; b < BUTTON_COUNT; b++)
                    if (BUTTONS[b].bit == p->bind[a][k]) idx = b + 1;
            SendMessageW(g_combo[a][k], CB_SETCURSEL, (WPARAM)idx, 0);
        }
    g_loading = 0;
    check_conflicts();
    EnableWindow(GetDlgItem(g_wnd, ID_ADD), g_set.count < MAX_PROFILES);
    EnableWindow(GetDlgItem(g_wnd, ID_DUP), on && g_set.count < MAX_PROFILES);
    EnableWindow(GetDlgItem(g_wnd, ID_DEL), on);
    EnableWindow(GetDlgItem(g_wnd, ID_UP), on && g_sel > 0);
    EnableWindow(GetDlgItem(g_wnd, ID_DOWN), on && g_sel < g_set.count - 1);
}

static void read_text_fields(void) {
    if (g_sel < 0) return;
    Profile *p = &g_set.p[g_sel];
    GetWindowTextW(g_name, p->name, PROFILE_NAME_LEN);
    wchar_t help[PROFILE_HELP_LEN * 2];
    GetWindowTextW(g_help, help, PROFILE_HELP_LEN * 2);
    size_t j = 0;
    for (size_t i = 0; help[i] && j < PROFILE_HELP_LEN - 1; i++)
        if (help[i] != L'\r') p->help[j++] = help[i];
    p->help[j] = 0;
}

static void read_combo(int a) {
    if (g_sel < 0) return;
    Profile *p = &g_set.p[g_sel];
    uint32_t v[BINDS_PER_ACTION];
    for (int k = 0; k < BINDS_PER_ACTION; k++) {
        LRESULT idx = SendMessageW(g_combo[a][k], CB_GETCURSEL, 0, 0);
        v[k] = (idx > 0 && idx <= BUTTON_COUNT) ? BUTTONS[idx - 1].bit : 0;
    }
    if (!v[0] && v[1]) { v[0] = v[1]; v[1] = 0; } // keep the first slot filled
    if (v[0] == v[1]) v[1] = 0;
    memcpy(p->bind[a], v, sizeof v);
}

static void load_from_disk(void) {
    wchar_t path[MAX_PATH + 40];
    profiles_path(path);
    int r = g_game_dir[0] ? profiles_load_file(path, &g_set) : 0;
    if (r <= 0) {
        memset(&g_set, 0, sizeof g_set);
        g_set.count = 1;
        profile_init_x_hard_drop(&g_set.p[0]);
    }
    g_sel = g_set.count ? 0 : -1;
    g_dirty = 0;
    update_title();
    refresh_list();
    show_profile();
    if (r < 0) set_status(L"Could not read %ls.", path);
    else if (r == 0 && g_game_dir[0]) set_status(L"No profiles file yet: starting from the built-in \"X Hard Drop\".");
}

static void update_folder_label(void) {
    wchar_t buf[MAX_PATH + 32];
    swprintf(buf, MAX_PATH + 32, L"Game folder: %ls", g_game_dir[0] ? g_game_dir : L"(not found - click Browse)");
    SetWindowTextW(g_folder, buf);
    EnableWindow(g_save, g_game_dir[0] != 0);
}

static int save(void) {
    read_text_fields();
    if (!g_game_dir[0]) { set_status(L"Choose the game folder first."); return 0; }
    wchar_t path[MAX_PATH + 40];
    profiles_path(path);
    wchar_t dll[MAX_PATH + 40];
    swprintf(dll, MAX_PATH + 40, L"%ls\\dinput8.dll", g_game_dir);
    if (!profiles_save_file(path, &g_set)) {
        set_status(L"Could not write %ls (error %lu).", path, GetLastError());
        return 0;
    }
    g_dirty = 0;
    update_title();
    if (GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES)
        set_status(L"Saved. Note: the mod (dinput8.dll) is not installed in the game folder.");
    else
        set_status(L"Saved %d profile(s). In game, open Options > Gamepad Controls to pick them (no restart needed).", g_set.count);
    return 1;
}

static void browse(void) {
    BROWSEINFOW bi = {0};
    bi.hwndOwner = g_wnd;
    bi.lpszTitle = L"Select the Puyo Puyo Tetris 2 folder (contains PuyoPuyoTetris2.exe)";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t dir[MAX_PATH];
    if (SHGetPathFromIDListW(pidl, dir)) {
        if (is_game_dir(dir)) {
            wcscpy(g_game_dir, dir);
            update_folder_label();
            if (!g_dirty || MessageBoxW(g_wnd, L"Load the profiles from this folder? Unsaved changes will be lost.",
                                        L"tetris-better-controls", MB_YESNO | MB_ICONQUESTION) == IDYES)
                load_from_disk();
        } else {
            MessageBoxW(g_wnd, L"PuyoPuyoTetris2.exe was not found in that folder.", L"tetris-better-controls", MB_ICONWARNING);
        }
    }
    CoTaskMemFree(pidl);
}

// ---------------------------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------------------------

static HWND make(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id) {
    if (wcscmp(cls, L"STATIC") != 0) style |= WS_TABSTOP;
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), g_wnd,
                             (HMENU)(INT_PTR)id, g_inst, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)g_font, FALSE);
    return c;
}

static HWND profile_control(HWND c) {
    if (g_profile_control_count < (int)(sizeof g_profile_controls / sizeof g_profile_controls[0]))
        g_profile_controls[g_profile_control_count++] = c;
    return c;
}

static void create_controls(void) {
    NONCLIENTMETRICSW ncm;
    memset(&ncm, 0, sizeof ncm);
    ncm.cbSize = sizeof ncm;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -S(13);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    ncm.lfMessageFont.lfWeight = FW_SEMIBOLD;
    g_bold = CreateFontIndirectW(&ncm.lfMessageFont);

    HWND h = make(L"STATIC", L"Profiles", 0, 12, 10, 200, 18, -1);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_bold, FALSE);
    g_list = make(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, 12, 30, 200, 300, ID_LIST);
    make(L"BUTTON", L"New", BS_PUSHBUTTON, 12, 336, 64, 26, ID_ADD);
    make(L"BUTTON", L"Duplicate", BS_PUSHBUTTON, 80, 336, 64, 26, ID_DUP);
    make(L"BUTTON", L"Delete", BS_PUSHBUTTON, 148, 336, 64, 26, ID_DEL);
    make(L"BUTTON", L"Move up", BS_PUSHBUTTON, 12, 366, 98, 26, ID_UP);
    make(L"BUTTON", L"Move down", BS_PUSHBUTTON, 114, 366, 98, 26, ID_DOWN);
    h = make(L"STATIC", L"Up to 7 profiles. They appear after One-Hand, in this order.", 0, 12, 398, 200, 34, -1);

    int x = 232;
    h = make(L"STATIC", L"Name", 0, x, 12, 110, 18, -1);
    g_name = profile_control(make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, x + 110, 9, 346, 24, ID_NAME));
    SendMessageW(g_name, EM_LIMITTEXT, PROFILE_NAME_LEN - 1, 0);
    make(L"STATIC", L"Help text", 0, x, 42, 110, 18, -1);
    g_help = profile_control(make(L"EDIT", L"", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                                  x + 110, 39, 346, 44, ID_HELP));
    SendMessageW(g_help, EM_LIMITTEXT, PROFILE_HELP_LEN - 1, 0);

    h = make(L"STATIC", L"Action", 0, x, 94, 110, 18, -1);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_bold, FALSE);
    h = make(L"STATIC", L"Button", 0, x + 110, 94, 160, 18, -1);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_bold, FALSE);
    h = make(L"STATIC", L"Second button", 0, x + 296, 94, 160, 18, -1);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_bold, FALSE);
    for (int a = 0; a < ACTION_COUNT; a++) {
        int y = 116 + a * 30;
        make(L"STATIC", ACTIONS[a].label, 0, x, y + 4, 110, 18, -1);
        for (int k = 0; k < BINDS_PER_ACTION; k++) {
            HWND c = profile_control(make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, x + 110 + k * 186, y,
                                          160, 300, ID_COMBO + a * 2 + k));
            SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)L"\x2014 (none)");
            for (int b = 0; b < BUTTON_COUNT; b++) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)BUTTONS[b].label);
            g_combo[a][k] = c;
        }
    }

    g_status = make(L"STATIC", L"", SS_LEFT, x, 418, 258, 44, ID_STATUS);
    g_folder = make(L"STATIC", L"", SS_PATHELLIPSIS, 12, 466, 480, 18, ID_FOLDER);
    make(L"BUTTON", L"Browse...", BS_PUSHBUTTON, 500, 462, 80, 26, ID_BROWSE);
    make(L"BUTTON", L"Revert", BS_PUSHBUTTON, 500, 430, 80, 26, ID_REVERT);
    g_save = make(L"BUTTON", L"Save", BS_DEFPUSHBUTTON, 588, 430, 100, 58, ID_SAVE);
}

static void select_profile(int i) {
    read_text_fields();
    g_sel = i;
    refresh_list();
    show_profile();
}

static void on_command(int id, int code) {
    if (g_loading) return;
    if (id == ID_LIST && code == LBN_SELCHANGE) {
        int i = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
        if (i >= 0 && i != g_sel) select_profile(i);
    } else if (id == ID_NAME && code == EN_CHANGE) {
        read_text_fields();
        int keep = g_sel;
        refresh_list();
        g_sel = keep;
        mark_dirty();
    } else if (id == ID_HELP && code == EN_CHANGE) {
        read_text_fields();
        mark_dirty();
    } else if (id >= ID_COMBO && id < ID_COMBO + ACTION_COUNT * 2 && code == CBN_SELCHANGE) {
        read_combo((id - ID_COMBO) / 2);
        show_profile();
        mark_dirty();
    } else if (code == BN_CLICKED) {
        read_text_fields();
        switch (id) {
        case ID_ADD:
        case ID_DUP:
            if (g_set.count >= MAX_PROFILES) break;
            if (id == ID_DUP && g_sel >= 0) {
                g_set.p[g_set.count] = g_set.p[g_sel];
                wchar_t *n = g_set.p[g_set.count].name;
                if (wcslen(n) < PROFILE_NAME_LEN - 8) wcscat(n, L" (copy)");
            } else {
                wchar_t name[32];
                swprintf(name, 32, L"Custom %d", g_set.count + 1);
                profile_init_normal(&g_set.p[g_set.count], name);
            }
            select_profile(g_set.count++);
            mark_dirty();
            SetFocus(g_name);
            SendMessageW(g_name, EM_SETSEL, 0, -1);
            break;
        case ID_DEL:
            if (g_sel < 0) break;
            if (MessageBoxW(g_wnd, L"Delete this profile?\n\nPlayers who picked a later profile will move up "
                                   L"one place, and anyone using a removed slot falls back to Normal.",
                            L"tetris-better-controls", MB_YESNO | MB_ICONQUESTION) != IDYES)
                break;
            memmove(&g_set.p[g_sel], &g_set.p[g_sel + 1], sizeof(Profile) * (size_t)(g_set.count - g_sel - 1));
            g_set.count--;
            if (g_sel >= g_set.count) g_sel = g_set.count - 1;
            refresh_list();
            show_profile();
            mark_dirty();
            break;
        case ID_UP:
        case ID_DOWN: {
            int j = id == ID_UP ? g_sel - 1 : g_sel + 1;
            if (g_sel < 0 || j < 0 || j >= g_set.count) break;
            Profile t = g_set.p[g_sel];
            g_set.p[g_sel] = g_set.p[j];
            g_set.p[j] = t;
            g_sel = j;
            refresh_list();
            show_profile();
            mark_dirty();
            break;
        }
        case ID_SAVE: save(); break;
        case ID_REVERT:
            if (!g_dirty || MessageBoxW(g_wnd, L"Discard unsaved changes?", L"tetris-better-controls",
                                        MB_YESNO | MB_ICONQUESTION) == IDYES)
                load_from_disk();
            break;
        case ID_BROWSE: browse(); break;
        }
    }
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        on_command(LOWORD(wp), HIWORD(wp));
        return 0;
    case WM_CTLCOLORSTATIC:
        SetBkMode((HDC)wp, TRANSPARENT);
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_CLOSE:
        read_text_fields();
        if (g_dirty) {
            int r = MessageBoxW(hwnd, L"Save changes before closing?", L"tetris-better-controls",
                                MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL || (r == IDYES && !save())) return 0;
        }
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev;
    (void)cmd;
    g_inst = inst;
    SetProcessDPIAware();
    HDC dc = GetDC(NULL);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    INITCOMMONCONTROLSEX icc = {sizeof icc, ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"TetrisBetterEditor";
    RegisterClassExW(&wc);

    RECT r = {0, 0, S(700), S(500)};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    g_wnd = CreateWindowExW(0, wc.lpszClassName, L"tetris-better-controls profile editor", style, CW_USEDEFAULT,
                            CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    create_controls();
    find_game_dir();
    update_folder_label();
    load_from_disk();
    ShowWindow(g_wnd, show);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (IsDialogMessageW(g_wnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}
