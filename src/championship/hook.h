#pragma once
#include <stdint.h>
// main.cpp: code patching. `steal` whole instructions without relative operands are moved to a trampoline.
void *hook(uint32_t rva, int steal, void *detour);        // steal >= 14; returns the original
uint8_t *near_alloc(size_t n);                            // executable memory within 2 GB below the game's code
void patch_code(uint32_t rva, const void *bytes, int n);
