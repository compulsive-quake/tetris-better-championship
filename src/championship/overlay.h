#pragma once
#include <stdint.h>
// Drawing in 1920x1080 units, whatever the real resolution. Colours are 0xAARRGGBB.
enum Align { LEFT, CENTER, RIGHT };
enum Sprite { SPR_GOLD, SPR_SILVER, SPR_BRONZE, SPR_POOP, SPR_CROWN, SPR_COUNT };
void cv_clear(uint32_t argb);
void cv_rect(float x, float y, float w, float h, uint32_t argb, float radius = 0);
void cv_frame(float x, float y, float w, float h, uint32_t argb, float radius, float thick);
void cv_text(const wchar_t *s, float x, float y, float w, float h, float size, uint32_t argb, Align al = LEFT, uint32_t outline = 0);
void cv_sprite(Sprite s, float x, float y, float size, float opacity = 1);
