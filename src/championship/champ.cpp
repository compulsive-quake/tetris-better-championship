// The championship itself: playlist builder, match sequence, trophies and the screens that show them.
#include "champ.h"
#include "overlay.h"
#include <wchar.h>
#include <stdlib.h>

enum { MAX_GAMES = 20 };
enum Screen { NONE, BUILDER, PAUSED, WALL, CROWN };
static const int AWARD[5] = {0, 3, 2, 1, 0};
static const uint32_t PCOL[4] = {0xff1e96e6, 0xffe6465a, 0xff46aa32, 0xffe6aa14};

static CRITICAL_SECTION g_cs; // game thread (tick) against the thread that presents
struct Lock { Lock() { EnterCriticalSection(&g_cs); } ~Lock() { LeaveCriticalSection(&g_cs); } };

static Screen g_screen;
static bool g_hint, g_hud, g_banner, g_dirty;
static volatile bool g_block;
static wchar_t g_ini[MAX_PATH + 32];

static int g_list[MAX_GAMES], g_count, g_players = 4, g_cpus;
static int g_side, g_row, g_pick; // builder cursor: 0 = modes, 1 = playlist
static bool g_grab;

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
    swprintf(t, 16, L"%d", g_players); WritePrivateProfileStringW(L"Championship", L"Players", t, g_ini);
    swprintf(t, 16, L"%d", g_cpus); WritePrivateProfileStringW(L"Championship", L"CPUs", t, g_ini);
}
static void load_list() {
    wchar_t b[256];
    GetPrivateProfileStringW(L"Championship", L"Modes", L"", b, 256, g_ini);
    for (wchar_t *p = b; *p && g_count < MAX_GAMES;) {
        wchar_t *e;
        long v = wcstol(p, &e, 10);
        if (e == p) break;
        for (int m = 0; m < MODE_COUNT; m++) if (MODES[m].rule == v) g_list[g_count++] = m;
        p = *e ? e + 1 : e;
    }
    g_players = GetPrivateProfileIntW(L"Championship", L"Players", 4, g_ini);
    if (g_players < 2 || g_players > 4) g_players = 4;
    g_cpus = GetPrivateProfileIntW(L"Championship", L"CPUs", 0, g_ini);
    if (g_cpus < 0 || g_cpus >= g_players) g_cpus = 0;
}
void champ_init() {
    InitializeCriticalSection(&g_cs);
    wcscpy(g_ini, g_dir); wcscat(g_ini, L"championship.ini");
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

static void builder_input(uint32_t k) {
    const char *snd = nullptr;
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
    if (k & BTN_LB) { g_players = g_players == 4 ? 2 : g_players + 1; if (g_cpus >= g_players) g_cpus = g_players - 1; snd = "se_sys05_cursor"; }
    if (k & BTN_RB) { g_cpus = (g_cpus + 1) % g_players; snd = "se_sys05_cursor"; }
    if (k & BTN_A) {
        if (g_side) g_grab = !g_grab;
        else if (g_count < MAX_GAMES) { g_list[g_count++] = g_row; g_pick = g_count - 1; }
        snd = g_side || g_count < MAX_GAMES ? "se_sys02_decide" : "se_sys09_bubu";
    }
    if (k & BTN_X && g_count) { // the selected entry, or the last one from the mode side
        int at = g_side ? g_pick : g_count - 1;
        for (int i = at; i + 1 < g_count; i++) g_list[i] = g_list[i + 1];
        g_count--; g_grab = false;
        if (g_pick >= g_count) g_pick = g_count ? g_count - 1 : 0;
        if (!g_count) g_side = 0;
        snd = "se_sys03_cancel";
    }
    if (k & BTN_B) {
        if (g_grab) g_grab = false;
        else if (g_side) g_side = 0;
        else { save_list(); show(NONE); }
        snd = "se_sys03_cancel";
    }
    if (k & BTN_START) {
        if (g_count) {
            game_sound("se_sys00_decide2");
            save_list();
            g_running = true; g_game = 0; memset(g_rank, 0, sizeof g_rank);
            start_game();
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
    bool view_hit = k & BTN_VIEW;
    DWORD waited = GetTickCount() - g_since;
    void *m = game_match();
    int st = m ? game_match_state(m) : 0;
    static Screen last_screen;
    if (g_screen != last_screen) { k = 0; last_screen = g_screen; } // the press that opened a screen must not act in it

    switch (g_screen) {
    case BUILDER:
        if (scene != 5) show(NONE);
        else if (view_hit) { save_list(); game_sound("se_sys03_cancel"); show(NONE); }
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
        if (!g_running) {
            if (scene == 5 && view_hit) { game_sound("se_sys02_decide"); show(BUILDER); g_side = g_row = 0; }
        } else if (scene == 5 && waited > 1000) show(PAUSED); // somebody backed out or quit the match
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

    bool hint = scene == 5 && !g_running && g_screen == NONE, banner = g_running && scene == 8 && g_screen == NONE;
    bool hud = g_running && m && st >= 1 && g_screen == NONE && (scene != 5 && scene != 8 && scene != 12);
    if (hint != g_hint || hud != g_hud || banner != g_banner) { g_hint = hint; g_hud = hud; g_banner = banner; g_dirty = true; }

    static bool was; // after closing, stay deaf until the buttons are up
    bool open = g_screen != NONE || (g_running && g_live && g_scored);
    was = open || (was && held);
    g_block = was;
}
bool champ_blocks_input() { return g_block; }
bool champ_visible() { Lock l; return g_screen != NONE || g_hint || g_hud || g_banner; }
bool champ_take_dirty() { Lock l; bool d = g_dirty; g_dirty = false; return d; }

// --- screens --------------------------------------------------------------------------------------
enum : uint32_t { INK = 0xff14143c, WHITE = 0xffffffff, YELLOW = 0xffffe632, DIM = 0xffb4c8eb, PANEL = 0xe61e2d78, BACK = 0xe60a1037 };
static const Sprite SPRITE[5] = {SPR_GOLD, SPR_GOLD, SPR_SILVER, SPR_BRONZE, SPR_POOP};
static const wchar_t *ORD[5] = {L"", L"1st", L"2nd", L"3rd", L"4th"};

static void title(const wchar_t *s, const wchar_t *sub) {
    cv_clear(BACK);
    cv_rect(0, 0, 1920, 130, 0xffeb4632);
    cv_rect(0, 130, 1920, 10, YELLOW);
    cv_sprite(SPR_GOLD, 40, 10, 110); cv_sprite(SPR_GOLD, 1770, 10, 110);
    cv_text(s, 160, 8, 1600, sub ? 78 : 114, sub ? 62 : 74, YELLOW, CENTER, INK);
    if (sub) cv_text(sub, 160, 82, 1600, 40, 30, WHITE, CENTER, INK);
}
// Keyboard: arrows, Enter = A, Esc = B, X, Q/E = LB/RB, Space = START, F2 = View
static void footer(const wchar_t *s) {
    cv_rect(0, 1010, 1920, 70, 0xff14143c);
    cv_text(s, 40, 1010, 1840, 70, 32, WHITE, CENTER);
}
static void counts(float x, float y, float s, const Total &t, bool poop) { // four small "sprite number" pairs
    wchar_t b[8];
    for (int r = 1; r <= (poop ? 4 : 3); r++) {
        float cx = x + (r - 1) * s * 2.05f;
        cv_sprite(SPRITE[r], cx, y, s);
        swprintf(b, 8, L"%d", t.medal[r]);
        cv_text(b, cx + s * 1.02f, y, s, s, s * 0.78f, WHITE, LEFT, INK);
    }
}

static void draw_builder() {
    wchar_t b[128];
    title(L"CHAMPIONSHIP", L"Pick the games, play them all, crown the winner");
    cv_rect(60, 180, 560, 800, PANEL, 24);
    cv_text(L"ADD A GAME", 90, 190, 500, 60, 38, YELLOW, LEFT);
    for (int i = 0; i < MODE_COUNT; i++) {
        float y = 256 + i * 64.f;
        bool on = !g_side && i == g_row;
        cv_rect(80, y, 520, 56, on ? 0xffffe632 : 0xff2d46aa, 14);
        swprintf(b, 128, L"%hs", MODES[i].name);
        cv_text(b, 110, y, 440, 56, 34, on ? INK : WHITE);
        if (on) cv_text(L"+", 540, y, 40, 56, 44, INK, CENTER);
    }
    cv_rect(660, 180, 1200, 560, PANEL, 24);
    swprintf(b, 128, L"YOUR CHAMPIONSHIP: %d GAME%hs", g_count, g_count == 1 ? "" : "S");
    cv_text(b, 690, 190, 1100, 60, 38, YELLOW);
    if (!g_count) cv_text(L"Nothing here yet. Choose a game on the left and press A.\nAdd the same one again to play it more than once.", 690, 380, 1140, 140, 36, DIM, CENTER);
    for (int i = 0; i < g_count; i++) { // two columns of ten
        float x = 690 + (i / 10) * 575.f, y = 256 + (i % 10) * 47.f;
        bool on = g_side && i == g_pick;
        cv_rect(x, y, 555, 42, on ? (g_grab ? 0xffff8c28 : 0xffffe632) : 0xff2d46aa, 10);
        swprintf(b, 128, L"%d", i + 1);
        cv_text(b, x + 10, y, 50, 42, 26, on ? INK : DIM, RIGHT);
        swprintf(b, 128, L"%hs", MODES[g_list[i]].name);
        cv_text(b, x + 80, y, 400, 42, 28, on ? INK : WHITE);
        if (on && g_grab) cv_text(L"\x2195", x + 490, y, 50, 42, 30, INK, CENTER);
    }
    cv_rect(660, 770, 1200, 210, PANEL, 24);
    cv_text(L"PLAYERS", 690, 785, 400, 50, 34, YELLOW);
    for (int i = 0; i < 4; i++) {
        float x = 690 + i * 285.f;
        bool in = i < g_players, cpu = i >= g_players - g_cpus;
        cv_rect(x, 845, 270, 110, in ? PCOL[i] : 0x60505a78, 18);
        if (in) { if (cpu) swprintf(b, 128, L"CPU%d", i - (g_players - g_cpus) + 1); else swprintf(b, 128, L"%dP", i + 1); }
        cv_text(in ? b : L"\x2013", x, 845, 270, 110, 54, in ? WHITE : DIM, CENTER, in ? INK : 0);
    }
    footer(g_side ? (g_grab ? L"\x2191\x2193 Move    A Drop    B Cancel" : L"A Pick up and move    X Remove    B Back    LB Players    RB CPUs    START Play!")
                  : L"A Add    \x2192 Edit list    X Undo last    LB Players    RB CPUs    B Close    START Play!");
}

static void draw_wall() {
    wchar_t b[128], sub[128];
    int games = g_game + 1;
    swprintf(sub, 128, L"Game %d of %d: %hs", games, g_count, MODES[g_list[g_game]].name);
    title(L"TROPHY WALL", sub);
    float w = 440, x0 = 960 - (g_players * (w + 20) - 20) / 2;
    for (int i = 0; i < g_players; i++) {
        float x = x0 + i * (w + 20);
        int r = g_rank[g_game][i];
        bool shown = g_reveal > g_players - r || g_reveal >= g_players; // last place first, winner at the end
        cv_rect(x, 170, w, 810, PANEL, 24);
        cv_rect(x, 170, w, 80, PCOL[i], 24);
        cv_text(g_name[i], x + 20, 170, w - 40, 80, 40, WHITE, CENTER, INK);
        if (shown) {
            cv_sprite(SPRITE[r], x + w / 2 - 105, 262, 210);
            swprintf(b, 128, L"%ls   +%d", ORD[r], AWARD[r]);
            cv_text(b, x, 470, w, 60, 46, r == 1 ? YELLOW : WHITE, CENTER, INK);
        } else cv_text(L"?", x, 262, w, 210, 150, DIM, CENTER, INK);
        cv_rect(x + 20, 540, w - 40, 250, 0x80101850, 16); // the shelf: one trophy per game so far
        for (int g = 0; g < games; g++) {
            if (g == g_game && !shown) break;
            float s = games <= 10 ? 74 : 58, per = games <= 10 ? 5 : 6;
            int row = g / (int)per, cl = g % (int)per;
            cv_sprite(SPRITE[g_rank[g][i]], x + 26 + cl * (w - 52) / per + ((w - 52) / per - s) / 2, 552 + row * (s + 2), s);
        }
        Total t = total(i, shown ? games : g_game);
        counts(x + 32, 806, 46, t, g_players == 4);
        swprintf(b, 128, L"%d POINT%hs", t.points, t.points == 1 ? "" : "S");
        cv_text(b, x, 870, w, 90, 58, YELLOW, CENTER, INK);
    }
    if (g_reveal >= g_players) {
        if (games < g_count) swprintf(b, 128, L"A   Next game: %hs", MODES[g_list[games]].name); else wcscpy(b, L"A   Crown the champion!");
        footer(b);
    }
}

static void draw_crown() {
    wchar_t b[256] = L"";
    title(L"CHAMPIONSHIP RESULTS", nullptr);
    static const uint32_t conf[6] = {0xffffe632, 0xffff5a78, 0xff5ad2ff, 0xff78e65a, 0xffffa032, 0xffc882ff};
    uint32_t s = 12345;
    if (g_reveal) for (int i = 0; i < 170; i++) {
        s = s * 1103515245 + 12345; float x = (s >> 16) % 1920;
        s = s * 1103515245 + 12345; float y = 145 + (s >> 16) % 860;
        cv_rect(x, y, 8 + i % 3 * 5, 14, conf[i % 6], 3);
    }
    int order[4] = {0, 1, 2, 3}, winners = 0;
    for (int i = 1; i < g_players; i++) for (int j = i; j && overall(order[j], g_count) < overall(order[j - 1], g_count); j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    for (int i = 0; i < g_players; i++) if (overall(i, g_count) == 1) {
        if (winners++) wcscat(b, L" & ");
        wcscat(b, g_name[i]);
    }
    if (g_reveal) {
        for (int i = 0; i < winners; i++) cv_sprite(SPR_CROWN, 960 - winners * 100 + i * 200, 150, 200);
        cv_text(b, 160, 345, 1600, 110, 92, YELLOW, CENTER, INK);
        cv_text(winners > 1 ? L"SHARE THE CHAMPIONSHIP!" : L"IS THE CHAMPION!", 160, 450, 1600, 60, 46, WHITE, CENTER, INK);
    }
    for (int i = 0; i < g_players; i++) {
        int p = order[i], r = overall(p, g_count);
        Total t = total(p, g_count);
        float y = 540 + i * 112.f;
        cv_rect(260, y, 1400, 100, 0xff1e2d78, 20);
        cv_rect(480, y + 14, 440, 72, PCOL[p], 14);
        cv_frame(260, y, 1400, 100, r == 1 ? YELLOW : PCOL[p], 20, 6);
        cv_sprite(SPRITE[r], 280, y + 6, 88);
        cv_text(ORD[r], 380, y, 110, 100, 44, WHITE, LEFT, INK);
        cv_text(g_name[p], 500, y, 400, 100, 40, WHITE, LEFT, INK);
        counts(960, y + 24, 50, t, g_players == 4);
        swprintf(b, 256, L"%d pts", t.points);
        cv_text(b, 1390, y, 250, 100, 52, YELLOW, RIGHT, INK);
    }
    if (g_reveal) footer(L"A   Back to the menu");
}

// Left edge, top and width of each player's trophy strip, next to the portrait and name bar.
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
        cv_rect(s.x, s.y, 396, 38, 0xe614143c, 12);
        cv_frame(s.x, s.y, 396, 38, PCOL[i], 12, 3);
        Total t = total(i, games);
        counts(s.x + 8, s.y + 3, 32, t, g_players == 4);
        wchar_t b[16];
        swprintf(b, 16, L"%d pt%hs", t.points, t.points == 1 ? "" : "s");
        cv_text(b, s.x + 280, s.y, 106, 38, 26, YELLOW, RIGHT);
    }
}

void champ_draw() {
    Lock l;
    wchar_t b[128];
    cv_clear(0);
    switch (g_screen) {
    case BUILDER: draw_builder(); return;
    case WALL: draw_wall(); return;
    case CROWN: draw_crown(); return;
    case PAUSED:
        cv_clear(0xb40a1037);
        cv_rect(460, 330, 1000, 420, 0xff1e2d78, 30); cv_frame(460, 330, 1000, 420, YELLOW, 30, 8);
        cv_text(L"CHAMPIONSHIP PAUSED", 480, 350, 960, 90, 58, YELLOW, CENTER, INK);
        swprintf(b, 128, L"Game %d of %d: %hs", g_game + 1, g_count, MODES[g_list[g_game]].name);
        cv_text(b, 480, 450, 960, 70, 42, WHITE, CENTER);
        cv_text(L"A   Play this game", 480, 550, 960, 60, 40, WHITE, CENTER);
        cv_text(L"X   End the championship", 480, 620, 960, 60, 40, DIM, CENTER);
        return;
    case NONE: break;
    }
    if (g_hud) draw_hud();
    if (g_hint || g_banner) {
        float y = g_hint ? 960 : 1010, w = g_hint ? 640 : 700;
        cv_rect(30, y, w, 58, 0xf014143c, 18); cv_frame(30, y, w, 58, YELLOW, 18, 4);
        cv_sprite(SPR_GOLD, 42, y + 5, 48);
        if (g_hint) wcscpy(b, L"View / F2   Championship"); else swprintf(b, 128, L"Championship game %d of %d: %hs", g_game + 1, g_count, MODES[g_list[g_game]].name);
        cv_text(b, 104, y, w - 90, 58, 34, WHITE);
    }
}
