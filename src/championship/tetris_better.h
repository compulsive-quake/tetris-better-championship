/* Interface between the Tetris Better mod loader and its mods. Copy this file into your mod.

   A mod is a folder in <game>\mods with a DLL and a mod.ini. The DLL exports one function:

       TB_EXPORT const char *tb_mod_init(const TbApi *tb, TbMod *mod);

   It is called once, on the loader's thread, when the game's code is decrypted and before the menus are loaded.
   Fill in the callbacks you need and return NULL. If the mod cannot run, change nothing in the game and return a
   short reason (UTF-8): the Mods menu shows it to the player. Do nothing of note in DllMain.

   Addresses are RVAs in PuyoPuyoTetris2.exe. Later versions only add fields at the end of the structures. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define TB_API_VERSION 2 /* 2: add_mode, mode */
/* Does this loader have the field? Older ones give a shorter TbApi: if (TB_HAS(tb, add_mode)) ... */
#define TB_HAS(tb, field) ((tb)->size >= offsetof(TbApi, field) + sizeof (tb)->field)
#ifdef __cplusplus
#define TB_EXPORT extern "C" __declspec(dllexport)
#else
#define TB_EXPORT __declspec(dllexport)
#endif

enum { /* bits of buttons(): the pad button, and the key that does the same */
    TB_A = 1 /* Enter */, TB_B = 2 /* Esc, Backspace */, TB_START = 8 /* Space */,
    TB_RIGHT = 0x10, TB_LEFT = 0x20, TB_UP = 0x40, TB_DOWN = 0x80,
    TB_RB = 0x100 /* E */, TB_LB = 0x200 /* Q */, TB_Y = 0x400 /* S */, TB_X = 0x800 /* X, Delete */, TB_VIEW = 0x1000
};
enum { TB_MOUSE_MOVE, TB_MOUSE_DOWN, TB_MOUSE_UP, TB_MOUSE_RIGHT };

/* A game mode for local multiplayer that a mod offers to other mods, such as the playlist of Championship. Strings are UTF-8;
   they and the functions must stay valid. The functions run on the game's main thread; those marked optional may be NULL. */
typedef struct TbMode {
    uint32_t size;          /* sizeof(TbMode) */
    const char *id;         /* never change it, players' playlists are saved with it: "mymod.boss", a-z 0-9 . _ - and at most 47 */
    const char *name;       /* "Custom Sprint" */
    /* A number the player chooses. question = NULL: there is none, and value is always 0 */
    const char *question;   /* "How Many Lines?" */
    const char *with_value; /* the name of a match with that number, # stands for it: "Sprint, # Lines" */
    int min, max, usual;
    /* Set a match up as the game's menu does after "How Many Players?": configuration, rich presence, menu family. players includes
       the CPUs, which come last. The caller opens character select afterwards. */
    void (*setup)(int value, int players, int cpus);
    /* Optional. The match is over: write the place of every player (1 = first, ties share one) and return 1. Without it, or for 0,
       the caller ranks them the way the game does for the rule in use. */
    int (*places)(int place[4]);
    int (*busy)(void);      /* optional; 1 = a screen of yours is open after the match: the caller waits before it goes on */
} TbMode;

typedef struct TbApi {
    uint32_t size, version;            /* sizeof(TbApi) and TB_API_VERSION of the loader */
    uint8_t *base;                     /* where the exe is loaded */
    const wchar_t *game_dir, *mod_dir; /* with a trailing backslash; keep the mod's own files in mod_dir */

    void (*log)(const struct TbApi *tb, const char *text); /* a line in mods\loader.log, marked with the mod's folder */

    /* Does the game's original code at rva start with these bytes? Hooks made through the loader do not count as changes. */
    int (*original)(uint32_t rva, const void *bytes, int n);
    /* Lead a function to `detour`. *next receives what the detour has to call to go on, before the first call can come.
       Several mods may hook the same function: the last one runs first and calls the one before. `steal` = length of the
       whole instructions that cover the first 5 bytes or more, at most 32; none may be a relative jump or use a rip-relative
       address. Returns 0 if it failed (nothing was changed). */
    int (*hook)(uint32_t rva, int steal, void *detour, void **next);
    void (*patch)(uint32_t rva, const void *bytes, int n); /* overwrite code or read-only data; check with original() first */
    uint8_t *(*near_alloc)(size_t n);                      /* executable memory within 2 GB of the exe, zeroed; never freed */

    uint32_t (*buttons)(void); /* TB_* bits held by any player; 0 while the Mods menu is open. Call it from frame() */
    int (*last_was_pad)(void); /* name pad buttons (1) or keys (0) on screen */

    /* Version 2. Offer a game mode; only during tb_mod_init. Returns 0 if it was refused (see loader.log). */
    int (*add_mode)(const struct TbApi *tb, const TbMode *mode);
    /* The modes of all running mods: mode(0), mode(1) ... until NULL. Complete from the first frame() on, then it never changes. */
    const TbMode *(*mode)(int i);
} TbApi;

struct IDXGISwapChain;
typedef struct TbMod { /* all optional; zeroed by the loader */
    uint32_t size;                                 /* sizeof(TbMod) of the loader */
    void (*frame)(void);                           /* once per frame on the game's main thread, before the game's own work */
    void (*present)(struct IDXGISwapChain *chain); /* before a picture is shown; perhaps on another thread. Restore all D3D state */
    int (*wants_input)(void);                      /* 1 = a screen of yours is open: the game gets no buttons, keys or clicks */
    void (*mouse)(float x, float y, int what);     /* TB_MOUSE_*, in 1920x1080 units, on the window's thread */
} TbMod;

typedef const char *(*TbModInit)(const TbApi *tb, TbMod *mod);
