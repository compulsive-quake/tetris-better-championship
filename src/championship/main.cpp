// Championship as a mod for the Tetris Better mod loader: connects our screens to the loader's events.
#include "champ.h"
#include "hook.h"
#include "menu.h"
#include "tetris_better.h"
#include <stdarg.h>
#include <wchar.h>

uint8_t *g_base;
wchar_t g_dir[MAX_PATH], g_mod_dir[MAX_PATH];
static const TbApi *g_tb;

void logf(const char *fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    g_tb->log(g_tb, b);
}
bool hook(uint32_t rva, int steal, void *detour, void **next) { return g_tb->hook(rva, steal, detour, next); }
bool code_is(uint32_t rva, const void *bytes, int n) { return g_tb->original(rva, bytes, n); }
uint8_t *near_alloc(size_t n) { return g_tb->near_alloc(n); }
void patch_code(uint32_t rva, const void *bytes, int n) { g_tb->patch(rva, bytes, n); }
uint32_t input_held() { return g_tb->buttons(); }
const TbMode *mod_mode(int i) { return TB_HAS(g_tb, mode) ? g_tb->mode(i) : nullptr; }
bool input_is_pad() { return g_tb->last_was_pad(); }

static_assert(BTN_A == TB_A && BTN_B == TB_B && BTN_X == TB_X && BTN_Y == TB_Y && BTN_START == TB_START && BTN_VIEW == TB_VIEW && BTN_LB == TB_LB && BTN_RB == TB_RB &&
              BTN_UP == TB_UP && BTN_DOWN == TB_DOWN && BTN_LEFT == TB_LEFT && BTN_RIGHT == TB_RIGHT, "same buttons");
static int wants_input() { return champ_blocks_input(); }
static void mouse(float x, float y, int what) {
    champ_mouse(x, y, what == TB_MOUSE_DOWN ? MOUSE_DOWN : what == TB_MOUSE_UP ? MOUSE_UP : what == TB_MOUSE_RIGHT ? MOUSE_RIGHT : MOUSE_MOVE);
}

TB_EXPORT const char *tb_mod_init(const TbApi *tb, TbMod *mod) {
    if (tb->version < 1 || wcslen(tb->game_dir) >= MAX_PATH || wcslen(tb->mod_dir) >= MAX_PATH - 32) return "The path of the game folder is too long.";
    g_tb = tb;
    g_base = tb->base;
    wcscpy(g_dir, tb->game_dir);
    wcscpy(g_mod_dir, tb->mod_dir);
    wchar_t was[MAX_PATH + 32], ini[MAX_PATH + 32]; // before the mod loader, the list was saved next to the game
    swprintf(was, MAX_PATH + 32, L"%lschampionship.ini", g_dir);
    swprintf(ini, MAX_PATH + 32, L"%lschampionship.ini", g_mod_dir);
    if (CopyFileW(was, ini, TRUE)) logf("took over the old championship.ini");
    champ_init();
    if (!menu_install()) return "This version of the game is not supported.";
    mod->frame = champ_tick;
    mod->present = overlay_present;
    mod->wants_input = wants_input;
    mod->mouse = mouse;
    return nullptr;
}
