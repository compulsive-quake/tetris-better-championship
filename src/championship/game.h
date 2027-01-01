#pragma once
#include "common.h"
enum { MODE_COUNT = 11 };
struct ModeInfo { const char *name; int rule, presence, menu, challenge; };
extern const ModeInfo MODES[MODE_COUNT];
int game_scene();
void game_goto(int scene);
void game_setup(int mode, int players, int cpus);
void game_forget_picks();
void game_keep_picks(int players);         // during a match: remember characters, playstyles, teams and controls
void game_open(int players, bool choose);  // after game_setup: the rules; character select first if asked to or if something was never picked

struct Standing { int rank[4]; };          // 1 = first; tied players share a rank
void *game_match();                        // the running match, or null
int game_match_state(void *match);         // 1 intro, 2 playing, 3-5 a round ended
bool game_match_over(void *match);
Standing game_standing(void *match, int players);
void game_player_name(int i, int humans, wchar_t out[32]);
void game_sound(const char *name);
void game_leave();                         // back to the main menus
