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

#ifdef CHAMP_DEV
void dev_start();
void dev_tick();
extern volatile LONG g_dev_pad_mask;
extern XINPUT_GAMEPAD g_dev_pads[4];
extern char g_dev_shot[MAX_PATH];
extern volatile LONG g_speed;
#endif
