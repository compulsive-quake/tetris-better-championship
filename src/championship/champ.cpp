// The championship itself: playlist builder, match sequence, trophies and the screens that show them.
#include "champ.h"
#include "overlay.h"
#include <wchar.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>

enum { MAX_GAMES = 20 };
enum Screen { NONE, BUILDER, PAUSED, WALL, CROWN };
static const int AWARD[5] = {0, 3, 2, 1, 0};
static const uint32_t PCOL[4] = {0xff1e9be8, 0xfff0466e, 0xff3cae34, 0xffeb9a10}, PDARK[4] = {0xff0a4a8c, 0xff8a0039, 0xff145a14, 0xff7a3c00};

static CRITICAL_SECTION g_cs; // game thread (tick) against the thread that presents
struct Lock { Lock() { EnterCriticalSection(&g_cs); } ~Lock() { LeaveCriticalSection(&g_cs); } };

static Screen g_screen;
static bool g_hud, g_banner, g_dirty;
static volatile bool g_block;
static wchar_t g_ini[MAX_PATH + 32];

static int g_list[MAX_GAMES], g_count, g_players = 4, g_cpus;
static int g_side, g_row, g_pick; // builder cursor: 0 = modes, 1 = playlist
static bool g_grab, g_drag;                 // moving an entry; with the mouse button held
static bool g_settings;                     // the settings window is open on top of the set-up screen
enum Fourth { FOURTH_POOP, FOURTH_SAD, FOURTH_NONE, FOURTH_COUNT };
static const wchar_t *const FOURTH_KEY[FOURTH_COUNT] = {L"poop", L"sad", L"none"}; // in championship.ini
static int g_fourth = FOURTH_POOP;          // trophy for the last of four
static int g_setup = SETUP_CANCEL;          // for the Multiplayer menu
static float g_mx = -1, g_my = -1;          // pointer; negative = not in use
static volatile LONG g_mouse_btn;           // clicks turned into buttons for the next tick

static bool g_running;
static int g_game;                       // index of the match being played
static int g_rank[MAX_GAMES][4];
static wchar_t g_name[4][32];
static bool g_live, g_scored;            // a match was seen running / its result is in
static DWORD g_since;                    // when the current wait or reveal began
static int g_reveal;

static void show(Screen s) { g_screen = s; g_dirty = true; g_since = GetTickCount(); g_reveal = 0; g_grab = false; }

static void save_list() {
    wchar_t b[MAX_GAMES * 4] = L"", t[16];
    for (int i = 0; i < g_count; i++) { swprintf(t, 16, L"%hs%d", i ? "," : "", MODES[g_list[i]].rule); wcscat(b, t); }
    WritePrivateProfileStringW(L"Championship", L"Modes", b, g_ini);
}
static void save_settings() { WritePrivateProfileStringW(L"Championship", L"FourthPlace", FOURTH_KEY[g_fourth], g_ini); }
static void load_list() {
    wchar_t b[256];
    GetPrivateProfileStringW(L"Championship", L"FourthPlace", L"", b, 256, g_ini);
    for (int i = 0; i < FOURTH_COUNT; i++) if (!_wcsicmp(b, FOURTH_KEY[i])) g_fourth = i;
    GetPrivateProfileStringW(L"Championship", L"Modes", L"", b, 256, g_ini);
    for (wchar_t *p = b; *p && g_count < MAX_GAMES;) {
        wchar_t *e;
        long v = wcstol(p, &e, 10);
        if (e == p) break;
        for (int m = 0; m < MODE_COUNT; m++) if (MODES[m].rule == v) g_list[g_count++] = m;
        p = *e ? e + 1 : e;
    }
}
void champ_init() {
    InitializeCriticalSection(&g_cs);
    wcscpy(g_ini, g_mod_dir); wcscat(g_ini, L"championship.ini");
    load_list();
}

struct Total { int points, medal[5]; };
static Total total(int p, int games) {
    Total t = {};
    for (int g = 0; g < games; g++) { int r = g_rank[g][p]; t.points += AWARD[r]; t.medal[r]++; }
    return t;
}
static bool beats(const Total &a, const Total &b) { // points, then more golds, then more silvers
    if (a.points != b.points) return a.points > b.points;
    if (a.medal[1] != b.medal[1]) return a.medal[1] > b.medal[1];
    return a.medal[2] > b.medal[2];
}
static int overall(int p, int games) {
    int r = 1;
    for (int q = 0; q < g_players; q++) r += beats(total(q, games), total(p, games));
    return r;
}

static void start_game() {
    g_live = g_scored = false;
    show(NONE);
    logf("game %d of %d: %s", g_game + 1, g_count, MODES[g_list[g_game]].name);
    game_start(g_list[g_game], g_players, g_cpus);
}

void champ_setup_open() { Lock l; g_setup = SETUP_OPEN; g_side = g_row = 0; g_drag = g_settings = false; g_mx = -1; g_mouse_btn = 0; show(BUILDER); }
int champ_setup_result() { Lock l; return g_setup; }
bool champ_running() { Lock l; return g_running; }
static void close_setup(int result) { save_list(); g_setup = result; show(NONE); }
void champ_start(int players, int cpus) {
    Lock l;
    g_players = players < 2 ? 2 : players > 4 ? 4 : players;
    g_cpus = cpus < 0 ? 0 : cpus >= g_players ? g_players - 1 : cpus;
    if (!g_count) return;
    g_running = true; g_game = 0; memset(g_rank, 0, sizeof g_rank);
    start_game();
}

// Geometry of the set-up screen, for drawing and for the mouse
struct Box { float x, y, w, h; bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; } };
static Box mode_box(int i) { return {92, 326 + i * 52.f, 496, 48}; }
static Box item_box(int i) { return {692 + (i / 10) * 570.f, 326 + (i % 10) * 48.f, 556, 44}; }
static const Box PLAY = {1106, 818, 300, 82}, SETTINGS = {1586, 826, 244, 66};
static const Box DONE = {830, 716, 260, 78};
static Box tile_box(int i) { return {514 + i * 304.f, 420, 284, 262}; }
static int hit_mode(float x, float y) { for (int i = 0; i < MODE_COUNT; i++) if (mode_box(i).has(x, y)) return i; return -1; }
static int hit_item(float x, float y) { for (int i = 0; i < g_count; i++) if (item_box(i).has(x, y)) return i; return -1; }

static void remove_item(int at) {
    for (int i = at; i + 1 < g_count; i++) g_list[i] = g_list[i + 1];
    g_count--; g_grab = false;
    if (g_pick >= g_count) g_pick = g_count ? g_count - 1 : 0;
    if (!g_count) g_side = 0;
}
void champ_mouse(float x, float y, Mouse what) { // window thread
    Lock l;
    if (g_screen == NONE) return;
    if (what == MOUSE_MOVE && x == g_mx && y == g_my) return;
    g_mx = x; g_my = y; g_dirty = true;
    if (g_screen != BUILDER) { if (what == MOUSE_DOWN) InterlockedOr(&g_mouse_btn, BTN_A); return; }
    if (g_settings) {
        if (what == MOUSE_RIGHT || (what == MOUSE_DOWN && DONE.has(x, y))) InterlockedOr(&g_mouse_btn, BTN_B);
        if (what == MOUSE_DOWN) for (int i = 0; i < FOURTH_COUNT; i++) if (tile_box(i).has(x, y) && i != g_fourth) { g_fourth = i; save_settings(); }
        return;
    }
    int m = hit_mode(x, y), it = hit_item(x, y);
    if (what == MOUSE_UP) { g_drag = g_grab = false; return; }
    if (g_drag) { // drag an entry through the list
        if (it < 0 && y > item_box(0).y && item_box(g_count - 1).x <= x && y > item_box(g_count - 1).y) it = g_count - 1; // below the last one
        if (it >= 0 && it != g_pick) {
            int v = g_list[g_pick], d = it > g_pick ? 1 : -1;
            for (int i = g_pick; i != it; i += d) g_list[i] = g_list[i + d];
            g_list[it] = v; g_pick = it;
        }
        return;
    }
    if (what == MOUSE_MOVE && g_grab) return;
    if (m >= 0) { g_side = 0; g_row = m; g_grab = false; } else if (it >= 0) { g_side = 1; g_pick = it; }
    if (what == MOUSE_DOWN) {
        if (m >= 0) InterlockedOr(&g_mouse_btn, BTN_A);
        else if (it >= 0) {
            Box b = item_box(it);
            if (x > b.x + b.w - 52) InterlockedOr(&g_mouse_btn, BTN_X); else g_drag = g_grab = true;
        } else if (PLAY.has(x, y)) InterlockedOr(&g_mouse_btn, BTN_START);
        else if (SETTINGS.has(x, y)) InterlockedOr(&g_mouse_btn, BTN_Y);
    } else if (what == MOUSE_RIGHT) InterlockedOr(&g_mouse_btn, it >= 0 ? BTN_X : BTN_B);
}

static void settings_input(uint32_t k) {
    if (k & (BTN_LEFT | BTN_RIGHT)) {
        g_fourth = (g_fourth + (k & BTN_LEFT ? FOURTH_COUNT - 1 : 1)) % FOURTH_COUNT;
        save_settings(); game_sound("se_sys05_cursor");
    } else if (k & (BTN_A | BTN_B | BTN_START | BTN_Y)) { g_settings = false; game_sound(k & BTN_B ? "se_sys03_cancel" : "se_sys02_decide"); }
    g_dirty = true;
}
static void builder_input(uint32_t k) {
    if (g_settings) { settings_input(k); return; }
    if (k & BTN_Y) { g_settings = true; g_grab = g_drag = false; g_dirty = true; game_sound("se_sys02_decide"); return; }
    const char *snd = nullptr;
    bool full = false;
    if (k & (BTN_UP | BTN_DOWN)) {
        int d = k & BTN_UP ? -1 : 1;
        if (!g_side) g_row = (g_row + d + MODE_COUNT) % MODE_COUNT;
        else if (g_grab) {
            int to = g_pick + d;
            if (to >= 0 && to < g_count) { int t = g_list[to]; g_list[to] = g_list[g_pick]; g_list[g_pick] = t; g_pick = to; }
        } else if (g_count) g_pick = (g_pick + d + g_count) % g_count;
        snd = "se_sys05_cursor";
    }
    if (k & (BTN_LEFT | BTN_RIGHT)) {
        g_side = k & BTN_RIGHT && g_count ? 1 : 0; g_grab = false;
        if (g_pick >= g_count) g_pick = g_count ? g_count - 1 : 0;
        snd = "se_sys05_cursor";
    }
    if (k & BTN_A) {
        if (g_side) g_grab = !g_grab;
        else if (g_count < MAX_GAMES) { g_list[g_count++] = g_row; g_pick = g_count - 1; }
        else full = true;
        snd = full ? "se_sys09_bubu" : "se_sys02_decide";
    }
    if (k & BTN_X && g_count) { // the selected entry, or the last one from the mode side
        remove_item(g_side ? g_pick : g_count - 1);
        snd = "se_sys03_cancel";
    }
    if (k & BTN_B) {
        if (g_grab) g_grab = false;
        else if (g_side) g_side = 0;
        else close_setup(SETUP_CANCEL);
        snd = "se_sys03_cancel";
    }
    if (k & BTN_START) {
        if (g_count) {
            game_sound("se_sys00_decide2");
            close_setup(SETUP_PLAY);
            return;
        }
        snd = "se_sys09_bubu";
    }
    if (snd) { game_sound(snd); g_dirty = true; }
}

static uint32_t pressed_buttons(uint32_t held) { // new presses, and auto-repeat for the directions
    static uint32_t last;
    static DWORD next;
    uint32_t k = held & ~last, dirs = held & (BTN_UP | BTN_DOWN);
    DWORD now = GetTickCount();
    if (k & dirs) next = now + 350;
    else if (dirs && (int)(now - next) >= 0) { k |= dirs; next = now + 90; }
    last = held;
    return k;
}

void champ_tick() {
    Lock l;
    int scene = game_scene();
    uint32_t held = input_held(), k = pressed_buttons(held);
    k |= (uint32_t)InterlockedExchange(&g_mouse_btn, 0);
    DWORD waited = GetTickCount() - g_since;
    void *m = game_match();
    int st = m ? game_match_state(m) : 0;
    static Screen last_screen;
    if (g_screen != last_screen) { k = 0; last_screen = g_screen; } // the press that opened a screen must not act in it

    switch (g_screen) {
    case BUILDER:
        if (scene != 5) close_setup(SETUP_CANCEL);
        else if (k) builder_input(k);
        break;
    case PAUSED:
        if (scene != 5) show(NONE);
        else if (k & (BTN_A | BTN_START)) { game_sound("se_sys02_decide"); start_game(); }
        else if (k & BTN_X) { game_sound("se_sys03_cancel"); g_running = false; show(NONE); logf("ended early"); }
        break;
    case WALL: case CROWN: {
        int steps = g_screen == WALL ? g_players : 1, r = (int)(waited / 600);
        if (r > steps) r = steps;
        if (r != g_reveal) { g_reveal = r; g_dirty = true; game_sound(r == steps ? "se_sys06_chime" : "se_sys05_cursor"); }
        if (waited < (DWORD)steps * 600 + 900 || !(k & (BTN_A | BTN_START))) break;
        game_sound("se_sys02_decide");
        if (g_screen == CROWN) { g_running = false; show(NONE); game_leave(); }
        else if (g_game + 1 >= g_count) show(CROWN);
        else { g_game++; start_game(); }
        break;
    }
    case NONE:
        if (!g_running) break;
        if (scene == 5 && waited > 1000) show(PAUSED); // somebody backed out or quit the match
        else if (scene == 3) { g_running = false; show(NONE); }
        else if (m && (st == 1 || st == 2) && !g_scored) g_live = true;
        else if (m && g_live && game_match_over(m)) {
            if (!g_scored) {
                g_scored = true; g_since = GetTickCount();
                Standing s = game_standing(m, g_players);
                for (int i = 0; i < g_players; i++) { g_rank[g_game][i] = s.rank[i]; game_player_name(i, g_players - g_cpus, g_name[i]); }
                g_dirty = true;
            } else if (waited > 3000) show(WALL); // let the winner celebrate (and the game save) first
        }
        break;
    }

    bool banner = g_running && scene == 8 && g_screen == NONE;
    bool hud = g_running && m && st >= 1 && g_screen == NONE && (scene != 5 && scene != 8 && scene != 12);
    if (hud != g_hud || banner != g_banner) { g_hud = hud; g_banner = banner; g_dirty = true; }

    static bool pad;
    if (g_screen != NONE && pad != input_is_pad()) { pad = !pad; g_dirty = true; } // other button names
    if (g_screen != NONE && k && pad) g_mx = -1;

    static bool was; // after closing, stay deaf until the buttons are up
    bool open = g_screen != NONE || (g_running && g_live && g_scored);
    was = open || (was && held);
    g_block = was;
}
bool champ_blocks_input() { return g_block; }
bool champ_visible() { Lock l; return g_screen != NONE || g_hud || g_banner; }
bool champ_take_dirty() { Lock l; bool d = g_dirty; g_dirty = false; return d; }

// --- screens --------------------------------------------------------------------------------------
// The menus' look: maroon ink around white Mikado, pink halftone windows with a white edge, yellow for the selection.
enum : uint32_t { INK = 0xff8a0039, WHITE = 0xffffffff, YELLOW = 0xffffff00, PINK = 0xffff5a88, DEEP = 0xfff52c62, MAROON = 0xff5e0a26, GREY = 0xff4a4046 };
static void trophy(int rank, float x, float y, float size) {
    static const Sprite s[4] = {SPR_GOLD, SPR_GOLD, SPR_SILVER, SPR_BRONZE};
    if (rank < 4) cv_sprite(s[rank], x, y, size);
    else if (g_fourth != FOURTH_NONE) cv_sprite(g_fourth == FOURTH_SAD ? SPR_SAD : SPR_POOP, x, y, size);
}
static const wchar_t *ORD[5] = {L"", L"1st", L"2nd", L"3rd", L"4th"};

static void caption(const wchar_t *s, float x, float y, float w, float h, float size, uint32_t c = WHITE, Align al = CENTER) {
    cv_text(s, x, y, w, h, size, c, al, INK, size * 0.24f + 2);
}
static void window(float x, float y, float w, float h) { // like "How Many Players?"
    cv_rect(x + 10, y + 12, w, h, 0x50400018);
    cv_rect(x, y, w, h, WHITE);
    cv_rect(x + 7, y + 7, w - 14, h - 14, INK);
    cv_grad(x + 10, y + 10, w - 20, h - 20, PINK, 0xffff3064);
    cv_dots(x + 10, y + 10, w - 20, h - 20, 0.16f);
}
static void row(const Box &b, bool on, uint32_t fill) {
    cv_rect(b.x, b.y, b.w, b.h, WHITE);
    if (on) { cv_grad(b.x + 3, b.y + 3, b.w - 6, b.h - 6, 0xffff86ae, 0xfff0336e); cv_dots(b.x + 3, b.y + 3, b.w - 6, b.h - 6, 0.35f); }
    else cv_rect(b.x + 3, b.y + 3, b.w - 6, b.h - 6, fill);
}
static void button(const Box &b, const wchar_t *s, bool hot, bool usable, float size = 54) { // like the OK button
    cv_rect(b.x + 6, b.y + 7, b.w, b.h, 0x60400018);
    cv_rect(b.x, b.y, b.w, b.h, WHITE); cv_rect(b.x + 5, b.y + 5, b.w - 10, b.h - 10, INK);
    cv_grad(b.x + 8, b.y + 8, b.w - 16, b.h - 16, usable ? 0xffff8cb2 : 0xffc09aa6, usable ? (hot ? 0xffff2c74 : 0xfff04a7c) : 0xffa07c88);
    cv_dots(b.x + 8, b.y + 8, b.w - 16, b.h - 16, 0.3f);
    caption(s, b.x, b.y, b.w, b.h, size, usable ? YELLOW : 0xffe8d8de);
}
static void sunburst(float cx, float cy, uint32_t a, uint32_t b, float w, float h) {
    cv_grad(0, 0, w, h, a, b);
    for (int i = 0; i < 16; i++) {
        float t = i * 0.3927f, u = t + 0.196f, r = w + h;
        char p[160];
        snprintf(p, sizeof p, "M%d %d L%d %d L%d %d Z", (int)cx, (int)cy, (int)(cx + r * cosf(t)), (int)(cy + r * sinf(t)), (int)(cx + r * cosf(u)), (int)(cy + r * sinf(u)));
        cv_path(p, 0, 0, 1, 0x38ffffff, 0x38ffffff, 0, 0);
    }
}
static void confetti(int n, float x, float y, float w, float h, float size, uint32_t seed = 12345) {
    static const uint32_t c[6] = {0xffffe632, 0xffff4d7c, 0xff3cc0ff, 0xff64d83c, 0xffff9628, 0xffb070ff};
    for (int i = 0; i < n; i++) {
        seed = seed * 1103515245 + 12345; float px = x + (seed >> 16) % (int)w;
        seed = seed * 1103515245 + 12345; float py = y + (seed >> 16) % (int)h;
        cv_tilt((float)(i * 47 % 90), px, py);
        if (i % 3) cv_rect(px, py, size * (1 + i % 2), size, c[i % 6], size / 5); else cv_ellipse(px, py, size * .6f, size * .6f, c[i % 6]);
        cv_level();
    }
}
static void backdrop(const wchar_t *head, const wchar_t *sub) { // full screens: sky, rays and the tilted ribbon
    sunburst(960, 620, 0xff3fc4ff, 0xffbdf0ff, 1920, 1080);
    cv_tilt(-3.5f, 0, 130);
    cv_rect(-60, 78, 1120, 128, 0x40000000); cv_rect(-60, 64, 1120, 128, WHITE);
    cv_grad(-60, 74, 1110, 108, DEEP, 0xffff5e8e); cv_dots(-60, 74, 1110, 108, 0.45f);
    cv_text(head, 60, 60, 960, 130, 88, WHITE, LEFT, INK, 24, WHITE, 38);
    cv_level();
    if (sub) cv_text(sub, 1080, 66, 780, 70, 44, WHITE, RIGHT, INK, 12);
}
// "[A] Add  [B] Back": key caps with their meaning, centred
static void prompts(const wchar_t *const (*p)[3], int n, float x, float y, float w) { // pad, keyboard, meaning
    bool pad = input_is_pad();
    float t = -28, size = 34;
    for (int i = 0; i < n; i++) { const wchar_t *k = p[i][pad ? 0 : 1]; float cap = cv_text_width(k, 28) + 28; t += (cap < 48 ? 48 : cap) + 12 + cv_text_width(p[i][2], size) + 28; }
    float f = t > w ? w / t : 1, cx = x + (w - t * f) / 2;
    size *= f;
    for (int i = 0; i < n; i++) {
        const wchar_t *k = p[i][pad ? 0 : 1];
        float cap = cv_text_width(k, 28) + 28; cap = (cap < 48 ? 48 : cap) * f;
        float h = 48 * f, tw = cv_text_width(p[i][2], size);
        cv_rect(cx, y - h / 2, cap, h, WHITE, 12 * f); cv_frame(cx + 2, y - h / 2 + 2, cap - 4, h - 4, GREY, 10 * f, 4 * f);
        cv_text(k, cx, y - h / 2, cap, h, 28 * f, GREY, CENTER);
        cv_text(p[i][2], cx + cap + 12 * f, y - h / 2, tw + 20, h, size, WHITE, LEFT, GREY, 9 * f);
        cx += cap + 12 * f + tw + 28 * f;
    }
}
static void pointer() { // the game's own is underneath our screen
    if (g_mx < 0 || input_is_pad()) return;
    cv_path("M10 4 C14 0 19 2 21 6 L33 27 C36 21 43 21 45 26 C48 21 55 22 56 28 C60 25 66 27 66 33 L68 50 C69 62 62 71 50 71 C40 71 34 67 28 60 L12 44 C8 39 14 32 20 36 L25 40 L9 12 C7 9 8 6 10 4 Z",
            g_mx - 8, g_my - 4, 0.8f, WHITE, WHITE, 0xff3c3440, 5);
}
static void counts(float x, float y, float s, const Total &t, bool four) { // small trophy + number pairs
    wchar_t b[8];
    for (int r = 1; r <= (four && g_fourth != FOURTH_NONE ? 4 : 3); r++) {
        float cx = x + (r - 1) * s * 2.05f;
        trophy(r, cx, y, s);
        swprintf(b, 8, L"%d", t.medal[r]);
        caption(b, cx + s * 1.1f, y, s, s, s * 0.78f, WHITE, LEFT);
    }
}

static void draw_settings() {
    cv_rect(0, 0, 1920, 1080, 0x90300014);
    window(480, 236, 960, 590);
    caption(L"Championship Settings", 480, 254, 960, 80, 58);
    caption(L"4th Place Trophy", 480, 344, 960, 60, 42);
    static const wchar_t *const NAME[FOURTH_COUNT] = {L"Poop", L"Sad Face", L"None"};
    for (int i = 0; i < FOURTH_COUNT; i++) {
        Box b = tile_box(i);
        bool on = i == g_fourth;
        if (on) cv_rect(b.x - 7, b.y - 7, b.w + 14, b.h + 14, YELLOW);
        row(b, on, MAROON);
        if (i == FOURTH_NONE) cv_rect(b.x + b.w / 2 - 34, b.y + 102, 68, 14, 0xb0ffffff, 7);
        else cv_sprite(i == FOURTH_SAD ? SPR_SAD : SPR_POOP, b.x + b.w / 2 - 78, b.y + 26, 156);
        caption(NAME[i], b.x, b.y + 192, b.w, 60, 38, on ? YELLOW : WHITE);
    }
    button(DONE, L"Done", DONE.has(g_mx, g_my), true, 46);
}

static void draw_builder() {
    wchar_t b[128];
    cv_tilt(-3.5f, 1320, 130); // next to the menu's own "MULTIPLAYER" ribbon
    cv_text(L"Championship", 860, 60, 900, 130, 104, WHITE, CENTER, INK, 28, WHITE, 44);
    cv_level();
    cv_tilt(-10, 1790, 130); cv_sprite(SPR_GOLD, 1722, 52, 150); cv_level();

    window(60, 236, 560, 690);
    caption(L"Add a Game", 60, 250, 560, 66, 50);
    for (int i = 0; i < MODE_COUNT; i++) {
        Box q = mode_box(i);
        bool on = !g_side && i == g_row;
        int n = 0;
        for (int j = 0; j < g_count; j++) n += g_list[j] == i;
        row(q, on, MODES[i].challenge ? 0xff7f7cc8 : 0xffe0607a);
        swprintf(b, 128, L"%hs", MODES[i].name);
        caption(b, q.x + 26, q.y, 330, q.h, 34, on ? YELLOW : WHITE, LEFT);
        if (n) { swprintf(b, 128, L"x%d", n); caption(b, q.x + 370, q.y, 60, q.h, 28, WHITE, RIGHT); }
        caption(L"+", q.x + 440, q.y - 2, 44, q.h, 44, on ? YELLOW : WHITE);
    }
    window(652, 236, 1208, 690);
    swprintf(b, 128, g_count ? L"Your Championship  -  %d Game%hs" : L"Your Championship", g_count, g_count == 1 ? "" : "s");
    caption(b, 652, 250, 1208, 66, 50);
    if (!g_count) {
        cv_sprite(SPR_GOLD, 1156, 372, 200, 0.55f);
        caption(L"Pick the games on the left, in the order you want to play them.", 700, 600, 1112, 60, 38);
        caption(L"Add a game again to play it more than once!", 700, 660, 1112, 60, 38);
    }
    for (int i = 0; i < g_count; i++) { // two columns of ten
        Box q = item_box(i);
        bool on = g_side && i == g_pick;
        row(q, on, MAROON);
        cv_rect(q.x + 3, q.y + 3, 58, q.h - 6, MODES[g_list[i]].challenge ? 0xff7f7cc8 : 0xffe0607a);
        swprintf(b, 128, L"%d", i + 1);
        caption(b, q.x + 3, q.y, 58, q.h, 28);
        swprintf(b, 128, L"%hs", MODES[g_list[i]].name);
        caption(b, q.x + 82, q.y, 390, q.h, 31, on ? YELLOW : WHITE, LEFT);
        if (on && g_grab) {
            cv_path("M10 0 L20 13 H0 Z M0 19 H20 L10 32 Z", q.x + q.w - 42, q.y + 6, 1, YELLOW, YELLOW, INK, 6);
        } else if (on) cv_path("M3 3 L19 19 M19 3 L3 19", q.x + q.w - 42, q.y + 11, 1, 0, 0, INK, 11), cv_path("M3 3 L19 19 M19 3 L3 19", q.x + q.w - 42, q.y + 11, 1, 0, 0, WHITE, 5);
    }
    button(PLAY, L"Play!", PLAY.has(g_mx, g_my), g_count > 0);
    button(SETTINGS, L"Settings", SETTINGS.has(g_mx, g_my), true, 40);

    static const wchar_t *const LEFT_SIDE[][3] = {{L"A", L"Enter", L"Add"}, {L"X", L"X", L"Undo"}, {L"\x2192", L"\x2192", L"Edit list"}, {L"Y", L"S", L"Settings"}, {L"Start", L"Space", L"Play!"}, {L"B", L"Esc", L"Back"}};
    static const wchar_t *const LIST_SIDE[][3] = {{L"A", L"Enter", L"Move"}, {L"X", L"X", L"Remove"}, {L"\x2190", L"\x2190", L"Add games"}, {L"Y", L"S", L"Settings"}, {L"Start", L"Space", L"Play!"}, {L"B", L"Esc", L"Back"}};
    static const wchar_t *const GRABBED[][3] = {{L"\x2191\x2193", L"\x2191\x2193", L"Move"}, {L"A", L"Enter", L"Drop here"}};
    cv_rect(-20, 962, 1960, 90, 0x40000000); cv_rect(-20, 954, 1960, 90, 0xf0fffdfb);
    cv_frame(-20, 962, 1960, 74, 0xff8c8488, 0, 4, true);
    static const wchar_t *const CHOOSING[][3] = {{L"\x2190\x2192", L"\x2190\x2192", L"Choose"}, {L"B", L"Esc", L"Done"}};
    if (g_settings) { draw_settings(); cv_rect(-20, 954, 1960, 90, 0xf0fffdfb); cv_frame(-20, 962, 1960, 74, 0xff8c8488, 0, 4, true); prompts(CHOOSING, 2, 60, 999, 1800); }
    else if (g_grab) prompts(GRABBED, 2, 60, 999, 1800); else if (g_side) prompts(LIST_SIDE, 6, 60, 999, 1800); else prompts(LEFT_SIDE, 6, 60, 999, 1800);
}

static void footer(const wchar_t *what) {
    const wchar_t *const p[1][3] = {{L"A", L"Enter", what}};
    cv_rect(-20, 996, 1960, 84, 0xf0fffdfb); cv_frame(-20, 1004, 1960, 90, 0xff8c8488, 0, 4, true);
    prompts(p, 1, 60, 1042, 1800);
}

static void draw_wall() {
    wchar_t b[128], sub[128];
    int games = g_game + 1;
    swprintf(sub, 128, L"Game %d of %d: %hs", games, g_count, MODES[g_list[g_game]].name);
    backdrop(L"Trophy Wall", sub);
    float w = 440, x0 = 960 - (g_players * (w + 20) - 20) / 2;
    for (int i = 0; i < g_players; i++) {
        float x = x0 + i * (w + 20);
        int r = g_rank[g_game][i];
        bool shown = g_reveal > g_players - r || g_reveal >= g_players; // last place first, winner at the end
        window(x, 226, w, 752);
        cv_rect(x + 10, 236, w - 20, 72, PCOL[i]); cv_dots(x + 10, 236, w - 20, 72, 0.12f);
        cv_text(g_name[i], x + 24, 236, w - 48, 72, 42, WHITE, CENTER, PDARK[i], 12);
        if (shown) {
            if (r == 1) cv_ellipse(x + w / 2, 406, 118, 96, 0x70ffff90);
            trophy(r, x + w / 2 - 92, 316, 184);
            swprintf(b, 128, L"%ls   +%d", ORD[r], AWARD[r]);
            caption(b, x, 504, w, 60, 48, r == 1 ? YELLOW : WHITE);
        } else caption(L"?", x, 316, w, 184, 150);
        cv_rect(x + 22, 572, w - 44, 246, WHITE); cv_rect(x + 25, 575, w - 50, 240, MAROON); // the shelf: one trophy per game so far
        for (int g = 0; g < games; g++) {
            if (g == g_game && !shown) break;
            int per = games <= 10 ? 5 : games <= 15 ? 5 : 7;
            float s = games <= 10 ? 72 : games <= 15 ? 68 : 50, cw = (w - 60) / per, ch = games <= 10 ? 112 : 78;
            float sx = x + 30 + (g % per) * cw, sy = 580 + (g / per) * ch;
            if (g_rank[g][i] == 4 && g_fourth == FOURTH_NONE) cv_rect(sx + cw / 2 - 10, sy + ch / 2 - 3, 20, 6, 0x80ffffff, 3); // played, but nothing to show
            else trophy(g_rank[g][i], sx + (cw - s) / 2, sy + (ch - s) / 2, s);
        }
        Total t = total(i, shown ? games : g_game);
        counts(x + 32, 830, 44, t, g_players == 4);
        swprintf(b, 128, L"%d point%hs", t.points, t.points == 1 ? "" : "s");
        caption(b, x, 884, w, 80, 58, YELLOW);
    }
    if (g_reveal >= g_players) {
        if (games < g_count) swprintf(b, 128, L"Next game: %hs", MODES[g_list[games]].name); else wcscpy(b, L"Crown the champion!");
        footer(b);
    }
}

static void draw_crown() {
    wchar_t b[256] = L"";
    backdrop(L"Final Results", nullptr);
    if (g_reveal) confetti(170, 0, 0, 1920, 1000, 15);
    int order[4] = {0, 1, 2, 3}, winners = 0;
    for (int i = 1; i < g_players; i++) for (int j = i; j && overall(order[j], g_count) < overall(order[j - 1], g_count); j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    for (int i = 0; i < g_players; i++) if (overall(i, g_count) == 1) {
        if (winners++) wcscat(b, L" & ");
        wcscat(b, g_name[i]);
    }
    if (g_reveal) {
        for (int i = 0; i < winners; i++) cv_sprite(SPR_CROWN, 1400 - winners * 85 + i * 170, 40, 170);
        cv_text(b, 200, 232, 1520, 130, 108, YELLOW, CENTER, INK, 28, WHITE, 44);
        cv_text(winners > 1 ? L"share the championship!" : L"is the champion!", 160, 366, 1600, 70, 56, WHITE, CENTER, INK, 16, WHITE, 26);
    }
    for (int i = 0; i < g_players; i++) {
        int p = order[i], r = overall(p, g_count);
        Total t = total(p, g_count);
        float y = 474 + i * 126.f;
        window(240, y, 1440, 112);
        if (r == 1) cv_frame(236, y - 4, 1448, 120, YELLOW, 0, 8);
        cv_rect(500, y + 20, 440, 72, WHITE); cv_rect(504, y + 24, 432, 64, PCOL[p]);
        trophy(r, 266, y + 10, 92);
        caption(ORD[r], 370, y, 120, 112, 48, r == 1 ? YELLOW : WHITE);
        cv_text(g_name[p], 516, y + 20, 408, 72, 42, WHITE, CENTER, PDARK[p], 12);
        counts(974, y + 30, 52, t, g_players == 4);
        swprintf(b, 256, L"%d pts", t.points);
        caption(b, 1400, y, 250, 112, 56, YELLOW, RIGHT);
    }
    if (g_reveal) footer(L"Back to the menu");
}

static void draw_paused() {
    wchar_t b[128];
    cv_clear(0x90300014);
    window(460, 310, 1000, 450);
    caption(L"Championship Paused", 480, 334, 960, 90, 66);
    swprintf(b, 128, L"Game %d of %d: %hs", g_game + 1, g_count, MODES[g_list[g_game]].name);
    Box q = {540, 446, 840, 84};
    row(q, false, MAROON);
    caption(b, q.x, q.y, q.w, q.h, 46);
    static const wchar_t *const P[][3] = {{L"A", L"Enter", L"Play this game"}}, *const E[][3] = {{L"X", L"X", L"End the championship"}};
    prompts(P, 1, 480, 598, 960); prompts(E, 1, 480, 682, 960);
}

// Left edge, top of each player's trophy strip, next to the portrait and name bar.
struct Spot { float x, y; };
static const Spot SPOT[3][4] = {
    {{160, 1040}, {1364, 1040}},
    {{128, 1040}, {546, 1040}, {966, 1040}}, // the four-column screen with one left empty
    {{128, 1040}, {546, 1040}, {966, 1040}, {1384, 1040}},
};
static void draw_hud() {
    int games = g_game + (g_scored ? 1 : 0);
    for (int i = 0; i < g_players; i++) {
        Spot s = SPOT[g_players - 2][i];
        cv_rect(s.x, s.y, 396, 38, WHITE, 8);
        cv_rect(s.x + 3, s.y + 3, 390, 32, PDARK[i], 6);
        Total t = total(i, games);
        counts(s.x + 10, s.y + 4, 30, t, g_players == 4);
        wchar_t b[16];
        swprintf(b, 16, L"%d pt%hs", t.points, t.points == 1 ? "" : "s");
        cv_text(b, s.x + 280, s.y, 106, 38, 28, YELLOW, RIGHT, INK, 7);
    }
}

void champ_draw_panel() { // the outline of the menu panel is cut out later; its cloud covers the lower right
    sunburst(196, 104, 0xffffd21e, 0xffff7a1a, 398, 248);
    confetti(34, 0, 0, 398, 248, 7, 99);
    cv_ellipse(192, 100, 96, 90, 0x60ffffff);
    cv_tilt(-10, 70, 110); cv_sprite(SPR_SILVER, 30, 62, 96); cv_level();
    cv_tilt(10, 300, 110); cv_sprite(SPR_BRONZE, 262, 58, 92); cv_level();
    cv_tilt(-4, 190, 90); cv_sprite(SPR_GOLD, 116, 18, 156); cv_level();
}

void champ_draw() {
    Lock l;
    cv_clear(0);
    switch (g_screen) {
    case BUILDER: draw_builder(); pointer(); return;
    case WALL: draw_wall(); pointer(); return;
    case CROWN: draw_crown(); pointer(); return;
    case PAUSED: draw_paused(); pointer(); return;
    case NONE: break;
    }
    if (g_hud) draw_hud();
    if (g_banner) {
        wchar_t b[128];
        cv_rect(30, 1008, 720, 60, WHITE, 10); cv_rect(35, 1013, 710, 50, INK, 7);
        cv_grad(38, 1016, 704, 44, PINK, DEEP, 5); cv_dots(38, 1016, 704, 44, 0.25f);
        cv_sprite(SPR_GOLD, 44, 1012, 52);
        swprintf(b, 128, L"Championship game %d of %d: %hs", g_game + 1, g_count, MODES[g_list[g_game]].name);
        caption(b, 108, 1008, 620, 60, 32, WHITE, LEFT);
    }
}

#ifdef CHAMP_DEV
void champ_test_init() { InitializeCriticalSection(&g_cs); }
void champ_test_state(int screen, int players, int games, int side, int fourth, int settings) { // for looking at the screens without the game
    g_players = players; g_cpus = 1; g_count = games; g_game = games > 2 ? games / 2 : games - 1; g_side = side; g_pick = 1; g_row = 2;
    static const wchar_t *const N[4] = {L"1P", L"2P", L"3P", L"4P"};
    for (int i = 0; i < 4; i++) wcscpy(g_name[i], N[i]);
    if (screen == CROWN) g_game = games - 1;
    for (int g = 0; g < games; g++) { g_list[g] = g * 3 % MODE_COUNT; for (int i = 0; i < 4; i++) g_rank[g][i] = 1 + (i + g * g) % players; }
    g_fourth = fourth; g_settings = settings;
    g_screen = (Screen)screen; g_reveal = players; g_banner = g_hud = screen == NONE;
}
#endif
