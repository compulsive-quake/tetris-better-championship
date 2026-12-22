#pragma once
#include <d3d11.h>
// The "Championship" panel inside the game's own Multiplayer menu.
// Pictures of the upper row in the menu's 1400 x 1024 picture texture, left to right (Championship, Versus, Skill, Swap):
// where they go, the picture of the panel below (for its outline), and which part of the old picture is shown.
// x, y, w, h, mask x, y, source x, y, source pixels per pixel
static const float MENU_CELL[4][9] = {
    {952, 332, 398, 248, 552, 332, 0, 0, 0}, // our own drawing
    {2, 2, 478, 248, 2, 662, 10, 35, .93f},
    {512, 2, 448, 248, 482, 662, 566, 22, 1.15f},
    {2, 332, 418, 248, 932, 662, 60, 350, 1.1f},
};
bool menu_install();                 // false: this build of the game looks different
bool menu_atlas_wanted();            // the presenting thread must call menu_atlas_make
void menu_atlas_make(ID3D11ShaderResourceView *(*make)(ID3D11ShaderResourceView *src));
