// Access to the game's own rules, scenes and players (Steam build patch1_34).
#include "game.h"
#include <wchar.h>

template <class F> static F fn(uint32_t rva) { return (F)RVA(rva); }

// name, rule id, rich-presence id, menu id, 1 = "Challenge" family (config type 6), scored how
const ModeInfo MODES[MODE_COUNT] = {
    {"Versus",       1,  0x0e, 0x0e, 0},
    {"Fusion",       9,  0x0f, 0x12, 0},
    {"Swap",         2,  0x10, 0x10, 0},
    {"Party",        4,  0x11, 0x11, 0},
    {"Big Bang",     3,  0x12, 0x13, 0},
    {"Sprint",       13, 0x17, 0x18, 1},
    {"Marathon",     12, 0x18, 0x19, 1},
    {"Ultra",        14, 0x19, 0x1a, 1},
    {"Endless Puyo", 11, 0x16, 0x16, 1},
    {"Endless Fever", 0, 0x14, 0x15, 1},
    {"Tiny Puyo",    10, 0x15, 0x17, 1},
};

int game_scene() { return *(int *)RVA(0x1d9e6dc); }
void game_goto(int scene) { fn<void (*)(int)>(0x460a0)(scene); }

// Same steps as the Multiplayer / Challenge menus take when "Battle" is confirmed.
void game_setup(int mode, int players, int cpus) {
    const ModeInfo &m = MODES[mode];
    if (m.challenge) {
        fn<void (*)(int, int, uint8_t, uint8_t, uint8_t)>(0x47370)(0, m.rule, (uint8_t)players, 0, (uint8_t)cpus);
        if (m.rule == 12) { // Marathon: not the endless variant
            uint8_t p[0x2c];
            memcpy(p, fn<const void *(*)()>(0xa0a90)(), sizeof p);
            p[0x26] = 0;
            fn<void (*)(const void *)>(0xa0d50)(p);
        }
    } else {
        static const uint8_t flags[4] = {0, 1, 0, 1};
        fn<void (*)(int, uint8_t, int, const uint8_t *)>(0x46fd0)(m.rule, (uint8_t)players, cpus, flags);
    }
    fn<void (*)(void *, int)>(0x2a71d0)(RVA(0x1d3d0b8), m.presence);
    fn<void (*)(void *, int, int, int)>(0x2a7210)(RVA(0x1d3d0b8), players, -1, -1);
    fn<void (*)(uint8_t)>(0x154e60)(1);
    *(int *)RVA(0x1eb1218) = m.menu;
    fn<void (*)(int)>(0x154e50)(m.challenge ? 4 : 3);
}

// What character select (scene 8) writes into the players' slots. Setting a match up resets it.
enum { SLOTS = 0x1d7e718, SLOT_SIZE = 0xc0, TEAM = 0x3c00, TETRIS = 0x4000 };
struct Picks { uint16_t flags, chara5a, style; uint8_t chara, controls; };
static Picks g_picks[4];
static bool g_picked, g_picked_battle; // playstyle and team are only asked for in battles
static uint8_t *slot(int i) { return RVA(SLOTS + SLOT_SIZE * i); }
static uint16_t &word(uint8_t *s, int at) { return *(uint16_t *)(s + at); }
static bool is_battle() { return *(int *)RVA(0x1d7e6c0) != 6; }

void game_forget_picks() { g_picked = g_picked_battle = false; }
void game_keep_picks(int players) {
    bool battle = is_battle();
    for (int i = 0; i < players; i++) {
        uint8_t *s = slot(i);
        Picks &p = g_picks[i];
        uint16_t flags = word(s, 0x50), style = word(s, 0x5c);
        if (!battle) { // the rule dictates these two: stay with what was picked for a battle
            flags = (uint16_t)((flags & ~TEAM) | (p.flags & TEAM));
            style = (uint16_t)((style & ~TETRIS) | (p.style & TETRIS));
        }
        p = {flags, word(s, 0x5a), style, s[0x60], s[0xbb]};
    }
    g_picked = true;
    if (battle) g_picked_battle = true;
}
static void use_picks(int players) {
    bool battle = is_battle();
    int rule = *(int *)RVA(0x1d7e6c8);
    for (int i = 0; i < players; i++) {
        uint8_t *s = slot(i);
        const Picks &p = g_picks[i];
        uint16_t team = p.flags & TEAM, style = p.style;
        if (!battle) { // as character select does it
            team = players > 2 ? (uint16_t)((i + 1) << 10) : 0;
            style = (uint16_t)((style & ~TETRIS) | (rule >= 12 && rule <= 14 ? TETRIS : 0));
        } else if (!g_picked_battle) { team = 0; style = (uint16_t)((style & ~TETRIS) | (word(s, 0x5c) & TETRIS)); }
        word(s, 0x50) = (uint16_t)((word(s, 0x50) & ~TEAM) | team);
        word(s, 0x5a) = p.chara5a; // goes with the character, like the low bits of 0x5c
        word(s, 0x5c) = style;
        s[0x60] = p.chara;
        s[0xbb] = p.controls;
    }
}

void game_open(int players, bool choose) {
    if (g_picked) use_picks(players);
    *(short *)RVA(0x1d9e6ec) = 0;          // forget the previous match's way back
    fn<void (*)(int)>(0x469d0)(5);         // scene to go back to
    fn<void (*)(int, int)>(0x46a20)(5, 0);
    bool known = g_picked && (g_picked_battle || !is_battle());
    game_goto(choose || !known ? 8 : 12);  // character select, or straight to the rules
}

void game_leave() {
    *(short *)RVA(0x1d9e6ec) = 0;
    game_goto(5);
}
void game_sound(const char *name) { if (*(void **)RVA(0x1ecfa90)) fn<void (*)(const char *)>(0x29ea60)(name); }

// Two classes run matches: the usual one, and TetPuyo::Manager for Fusion with the same fields 0x48 lower.
enum { VT_FUSION = 0x7e7ca0 };
void *game_match() { void *m = *(void **)RVA(0x1d9ee00); return m ? m : *(void **)RVA(0x1d9edf8); }
static uint8_t *fields(void *m) { return (uint8_t *)m - (*(uint8_t **)m == RVA(VT_FUSION) ? 0x48 : 0); }
int game_match_state(void *m) { return *(int *)(fields(m) + 0x2e8); }

// State 5 also flashes by after every round; the match is over once somebody has the sets it takes.
bool game_match_over(void *m) {
    if (game_match_state(m) != 5) return false;
    int need = *(uint16_t *)(fields(m) + 0x30c), best = 0;
    for (int i = 0; i < 4; i++) { int w = *(uint16_t *)(fields(m) + 0x31a + 2 * i); if (w > best) best = w; }
    return best >= (need > 1 ? need : 1);
}

static void *player(void *m, int i) { return (*(void *(***)(void *, int, int))m)[0x130 / 8](m, i, 0); }

Standing game_standing(void *m, int n) {
    Standing r = {};
    int rule = *(int *)RVA(0x1d7e6c8);
    bool ahead[4][4] = {};
    if (rule == 0 || (rule >= 10 && rule <= 14)) { // Challenge modes: the comparison behind the game's own "1st" badges
        uint8_t key[4][0x40] = {};
        uint32_t cmp = rule == 12 || rule == 13 ? 0x31bce0 : rule == 14 ? 0x31bd70 : 0x31bc50;
        for (int i = 0; i < n; i++) if (void *p = player(m, i)) fn<void (*)(void *, void *, int)>(0x31d170)(key[i], p, rule);
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++)
            ahead[i][j] = i != j && fn<bool (*)(const void *, const void *)>(cmp)(key[i], key[j]);
    } else { // battles: sets, then rounds won, then who survived longest in the last round, then score
        uint32_t k[4][4] = {};
        for (int i = 0; i < n; i++) {
            uint8_t *p = (uint8_t *)player(m, i), key[0x40] = {};
            if (!p) continue;
            int st = *(int *)(p + 0x58);
            fn<void (*)(void *, void *, int)>(0x31d170)(key, p, 14);
            k[i][0] = *(uint16_t *)(fields(m) + 0x31a + 2 * i);
            k[i][1] = *(uint16_t *)(fields(m) + 0x312 + 2 * i);
            k[i][2] = st == 4 || st == 5 ? ~0u : *(uint32_t *)(p + 0x74); // frame of the knock-out
            k[i][3] = *(uint32_t *)(key + 4);
            logf("  player %d: %u sets, %u rounds, state %d, out at %u, score %u", i + 1, k[i][0], k[i][1], st, *(uint32_t *)(p + 0x74), k[i][3]);
        }
        for (int i = 0; i < n; i++) for (int j = 0; j < n; j++)
            for (int q = 0; q < 4; q++) if (k[i][q] != k[j][q]) { ahead[i][j] = k[i][q] > k[j][q]; break; }
    }
    for (int i = 0; i < n; i++) { r.rank[i] = 1; for (int j = 0; j < n; j++) r.rank[i] += ahead[j][i]; }
    logf("rule %d finished: ranks %d %d %d %d", rule, r.rank[0], r.rank[1], r.rank[2], r.rank[3]);
    return r;
}

void game_player_name(int i, int humans, wchar_t out[32]) {
    if (i >= humans) { swprintf(out, 32, L"CPU%d", i - humans + 1); return; }
    const wchar_t *s = (const wchar_t *)RVA(0x1d7e718 + 0xc0 * i);
    int k = 0;
    while (k < 24 && s[k] >= 32) { out[k] = s[k]; k++; }
    out[k] = 0;
    if (!k) swprintf(out, 32, L"%dP", i + 1);
}
