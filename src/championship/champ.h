#pragma once
#include "game.h"
#include "tetris_better.h"

// main.cpp
extern wchar_t g_dir[MAX_PATH], g_mod_dir[MAX_PATH]; // the game's folder and ours, with a trailing backslash
uint32_t input_held();          // logical buttons held by anybody (BTN_*)
const TbMode *mod_mode(int i);  // offered by other mods; null after the last, or if the loader is too old
bool input_is_pad();            // the last one came from a pad: name pad buttons, not keys
enum { BTN_A = 1, BTN_B = 2, BTN_START = 8, BTN_RIGHT = 0x10, BTN_LEFT = 0x20, BTN_UP = 0x40, BTN_DOWN = 0x80,
       BTN_RB = 0x100, BTN_LB = 0x200, BTN_Y = 0x400, BTN_X = 0x800,
       BTN_VIEW = 0x1000 /* View/Back on a pad */ };

// champ.cpp
void champ_init();
void champ_tick();              // once per frame on the game thread
bool champ_blocks_input();      // one of our screens is open
bool champ_visible();
bool champ_take_dirty();
void champ_draw();
void champ_draw_panel();        // the picture of the panel in the Multiplayer menu, 398 x 248
enum Mouse { MOUSE_MOVE, MOUSE_DOWN, MOUSE_UP, MOUSE_RIGHT };
void champ_mouse(float x, float y, Mouse what);
// The Multiplayer menu opens our set-up screen, waits for its result, then asks for the players and starts.
enum { SETUP_OPEN, SETUP_PLAY, SETUP_CANCEL };
void champ_setup_open();
int champ_setup_result();
void champ_start(int players, int cpus);
bool champ_running();

// overlay.cpp
void overlay_present(IDXGISwapChain *sc);
