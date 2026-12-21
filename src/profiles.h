// Custom control profiles: shared by the mod (dinput8.dll) and the editor.
//
// Stored as UTF-8 INI in the game folder (PROFILES_FILE_NAME):
//
//   [profile]
//   name=X Hard Drop
//   help=D-Pad Up/Down are not used.\n* X: Quick/Hard Drop. Y: Fast/Soft Drop.
//   move_left=Left
//   hard_drop=X
//   hold=RB,LB
//   ...
//
// One [profile] section per profile, in menu order. Each action takes up to two buttons.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <wchar.h>

#define PROFILES_FILE_NAME L"tetris_better_profiles.ini"
#define MAX_PROFILES 7          // presets 9..15: the save data stores the preset in 4 bits
#define ACTION_COUNT 10
#define BUTTON_COUNT 12
#define BINDS_PER_ACTION 2      // engine limit
#define PROFILE_NAME_LEN 48
#define PROFILE_HELP_LEN 200

// Engine button bits, named after the physical Xbox buttons
// (the engine's own "TRG_X"/"TRG_Y" names are swapped relative to an Xbox pad).
enum {
    BTN_A = 0x1, BTN_B = 0x2, BTN_RIGHT = 0x10, BTN_LEFT = 0x20, BTN_UP = 0x40, BTN_DOWN = 0x80,
    BTN_RB = 0x100, BTN_LB = 0x200, BTN_Y = 0x400, BTN_X = 0x800, BTN_LT = 0x4000, BTN_RT = 0x8000,
};

// Actions in engine order
enum {
    ACT_MOVE_LEFT, ACT_MOVE_RIGHT, ACT_HARD_DROP, ACT_SOFT_DROP, ACT_ROTATE_LEFT, ACT_ROTATE_RIGHT,
    ACT_HOLD, ACT_SKILL1, ACT_SKILL2, ACT_SKILL3,
};

typedef struct {
    const char *ini;        // name in the INI file
    const wchar_t *label;   // name shown in the editor
    uint32_t bit;
} ButtonInfo;

typedef struct {
    const char *ini;
    const wchar_t *label;
} ActionInfo;

extern const ButtonInfo BUTTONS[BUTTON_COUNT];
extern const ActionInfo ACTIONS[ACTION_COUNT];

typedef struct {
    wchar_t name[PROFILE_NAME_LEN];
    wchar_t help[PROFILE_HELP_LEN];
    uint32_t bind[ACTION_COUNT][BINDS_PER_ACTION]; // button bits, 0 = unbound
} Profile;

typedef struct {
    int count;
    Profile p[MAX_PROFILES];
} ProfileSet;

// D-Pad buttons also react to the left stick (direction source D-Pad | stick); others: 0.
uint32_t button_dir(uint32_t bit);
const ButtonInfo *button_by_bit(uint32_t bit);

void profile_init_x_hard_drop(Profile *p);
void profile_init_normal(Profile *p, const wchar_t *name);

// Parses UTF-8 INI text. Returns the number of profiles read.
int profiles_parse(const char *text, size_t len, ProfileSet *out);
// Returns 1 if the file was read, 0 if it does not exist, -1 on other errors.
int profiles_load_file(const wchar_t *path, ProfileSet *out);
// Returns 1 on success.
int profiles_save_file(const wchar_t *path, const ProfileSet *set);
