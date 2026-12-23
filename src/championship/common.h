#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <d3d11.h>

extern uint8_t *g_base;
#define RVA(x) (g_base + (x))

void logf(const char *fmt, ...);
