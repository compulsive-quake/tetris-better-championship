#pragma once
#include <stdint.h>
// Code patching through the mod loader, which lets several mods share a function (see tetris_better.h).
bool hook(uint32_t rva, int steal, void *detour, void **next);
bool code_is(uint32_t rva, const void *bytes, int n);     // the game's original code?
uint8_t *near_alloc(size_t n);                            // executable memory within 2 GB below the game's code
void patch_code(uint32_t rva, const void *bytes, int n);
