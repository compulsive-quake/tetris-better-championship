# Reverse-engineering notes (Steam build patch1_34)

All addresses are RVAs in `PuyoPuyoTetris2.exe`. The exe is SteamStub-protected (`.bind`
section), so `.text` is encrypted on disk. The analysis used a memory dump of the running game
(`re/dumpmod.py`) and capstone (`re/relib.py`, `re/disf.py`). `re/` is git-ignored scratch.

## Data

- `image/x64/raw/rfl/common.pac` (PACx403 = LZ4 chunks around a PACx402) holds the `key_config`
  reflection resource. Types from reflection metadata:
  - `KeyBindParam` (0x5A0) = `GameConfigKeyBindParam configKeyBindParam[9]`
  - `GameConfigKeyBindParam` (0xA0) = `ConfigKeyBindParam keyBindParam[10]`
  - `ConfigKeyBindParam` (0x10) = `KeyDirection keyDirection[2]`, `KeyDirection` = `{u32 key, u32 dir}`
- Action order: moveL, moveR, hardDrop, softDrop, rotL, rotR, hold, skill1, skill2, skill3.
- Button bits: A 0x1, B 0x2, Select 0x4, Start 0x8, → 0x10, ← 0x20, ↑ 0x40, ↓ 0x80, R 0x100,
  L 0x200, "X" 0x400 (Xbox Y), "Y" 0x800 (Xbox X), L2 0x4000, R2 0x8000. `dir` = 1 D-Pad | 2 stick | 4 right stick.
- XInput → virtual IDs (table near 0x93722c): ←0 ↑1 →2 ↓3 X4 Y5 B6 A7. Confirmed in play: bit
  0x800 ("TRG_Y") is the **Xbox X** button and 0x400 ("TRG_X") is Xbox Y.
- Presets 0–8: Normal, Normal (Rev), Swapped, Swapped (Rev), Table 1, Table 2, Expert,
  Expert (Rev), One-Hand. Names and help come from `mydata_keyconfig_text%02d` / `help%02d`.

## Code

| RVA | What |
|---|---|
| 0x0b8850 | `GetKeyMask(this, preset, action, dirmask)`: the only reader of `key_config`; returns 0 for preset > 8 |
| 0x0b8650 | current preset: save-data word `+0x48` bits 13..16 (4 bits), or a per-player byte & 0x7F |
| 0x05e960 | skill HUD glyphs per preset (u32[3]; table 0x7ba8b0, alt 0x7ba920); preset ≥ 9 → entry 0 |
| 0x424180 | UI text lookup `(key, lang)` (lang −1 = current) → entry {+0x10 style*, +0x18 wchar_t*, +0x20 len}; impl 0x422930(db @0x1ed7ad0, key, lang) |
| 0x387bb0 | set text: `(layer, scene, cast, textKey)` |
| vtable 0x816b00 | `MydataOption_KeyConfigTab` (Options → Gamepad Controls) |
| 0x1e93a0 | tab: diagram + labels, `if` chain on animation index 3..11 |
| 0x1e9230 | tab: plays layout animation `normalA…katate` |
| 0x1eaf00 / 0x1ead90 | tab: name panel / help message |
| 0x1e89a0 | option value (9..17) → animation index (3..11) |
| 0x1e90f0 / 0x1e8fc0 | save (`value-9` into 4 bits) / load (`9 + saved`) |
| 0x1e4250 | generic option-row cursor: wraps between row min/max |
| 0x2e24c0 | character select: per-player control type ±1, wraps 0..8 (`mov al,8` @0x2e24f1, `cmp edx,8` @0x2e24fa); stored in slot byte `+0x2ab` & 0x7F |
| 0x2e162b | character select: main player's slot starts from the Options preset |
| 0x1d2e9b0 | static row descriptor `pos_long_panel0` {min 9, max 17, cur 9}, copied into the tab |

Diagram slots (Expert layout, animation `expertA`): `sysf_btn_l_base_drop02/03` ↑/↓,
`l_base_move02/01` ←/→, `r_base_drop01` bit 0x400 (Xbox Y), `r_base_turn_01` bit 0x800 (Xbox X), `r_base_turn_02` B,
`r_base_drop02` A, `LR_base_skill01` R2, `LR_base_skill02` L2, `LR_base_drop01` R,
`LR_base_hold01` L. List rows (`control_list`): 01 ↑, 02 ←, 03 →, 04 ↓, 05 L, 06 L2, 07 Xbox X, 08 Xbox Y,
09 B, 10 A, 11 R.

## Custom profiles

Profile *i* (0-based) is preset 9 + *i*, so at most 7 fit the 4-bit save field. The mod reads
`tetris_better_profiles.ini` at startup and re-reads it when its timestamp changes (polled every
second). A new set is built and published by swapping a pointer; old sets are never freed, so the
game never sees a half-updated profile. On every load, the Options row max (`0x1d2e9c4`) and the
two picker immediates (`0x2e24f2`, `0x2e24fc`) are set to the last preset index. Diagram labels are
derived from each profile's bindings on the Expert layout. Skill glyph ids: ← 0, → 1, ↓ 2, ↑ 3
(guessed), B 4, A 5, X 6, Y 7, LB 8 (guessed), RB 9, LT 10, RT 11.

## Patch

The row max goes from 17 to 18, so the selector gets value 18 = preset 9, which still fits the save
format. Preset 9 is then handled by hooks on GetKeyMask, text lookup, the diagram/anim/name/help
functions (temporarily presenting value 15 = Expert, then relabelling) and skill glyphs.
The character-select picker's two wrap constants become 9.

# Championship mod (`src/championship`, a module of the mod loader)

`main.cpp` connects it to the loader (interface: `tetris_better.h`, a copy from the loader's repo), which owns the frame, input
and `Present` hooks. Overlay: Direct2D paints a bitmap when something changes; a quad in a private `ID3DDeviceContextState`
puts it on the back buffer in `Present`. For tests, use the loader's
test build (`sh build.sh dev` there): pipe `\\.\pipe\ppt2_loader`, simulated pads, memory access, screenshots, speed-up, Steam stats
blocked. It stays in the background: it never takes focus or the pointer.

| RVA | What |
|---|---|
| 0x461f0 | per-frame scene tick (hooked) |
| 0x1d9e6dc / 0x1d9e6ec / 0x1d9e700 | current scene / return-stack top (i16) / stack |
| 0x460a0 / 0x469d0 / 0x46a20 | request scene / push return scene / set next-scene slot |
| scenes | 3 title, 5 menus, 8 character select, 12 rules (B goes to 8), 32 battle (4P), 33 Challenge (4P) |
| 0x1d7e6c0 | match config: +0 type (1 versus, 6 multiplayer challenge), +8 rule |
| 0x1d7e718 | player slots, stride 0xC0, +0 name, +0x50 bits 3-6 CPU number and 10-13 team, +0x5a / +0x5c low bits from the character's table, +0x5c bit 14 Tetris, bit 15 other voice, +0x60 character, +0xbb controls. Reset by the match set-up, written by scene 8, which changes nothing else a match needs: from game 2 on we restore them and go to scene 12 |
| 0x47370 / 0x46fd0 | set up a multiplayer Challenge / battle rule |
| 0x2a71d0, 0x154e60, 0x1eb1218, 0x154e50 | rich presence and menu state the menus set before scene 8 |
| rules | 1 Versus, 2 Swap, 3 Big Bang, 4 Party, 9 Fusion, 0 Fever, 10 Tiny, 11 Endless Puyo, 12 Marathon, 13 Sprint, 14 Ultra |
| 0x1d9ee00 | match manager: +0x2e8 state, +0x30c sets needed, +0x310 rounds needed, +0x312 rounds[4], +0x31a sets[4]; vt+0x130 (i, 0) = player |
| 0x1d9edf8 | same match manager, or in Fusion a `TetPuyo::Manager` (vtable 0x7e7ca0): fields 0x48 lower, 0x1d9ee00 null |
| player | +0x58 state (4/5 winner, 7 out), +0x74 frame of the knock-out |
| 0x31d170 | builds a ranking key (+4 score); comparators 0x31bc50 default, 0x31bce0 Marathon/Sprint, 0x31bd70 Ultra |
| 0x2b0b80 | logical buttons of a player (hooked) |

## The panel in the Multiplayer menu (`menu.cpp`)

The menu is a SurfRide layout (`SWIF` in `image/x64/raw/ui/ui_menu_<lang>.pac`, same structure in all 9 languages).
It is edited in memory before the runtime objects are built: the upper row uses copies of the lower row's layers
with their own picture and text; `lay_minnnade` gets an eighth panel and new positions and timings. The picture
texture is replaced by a copy with pictures cut to the smaller shape, made on the GPU from the player's own file.

| RVA | What |
|---|---|
| 0x394390 | loads a layout file: `[res+0x10]` = SWIF (hooked) |
| 0x32e3c0 | `ObjMinnadeMenu` init (hooked): +0x1c8 scene player, +0x200 state machine, +0x209 first cursor, +0x340 cursor, +0x358 players, +0x35c CPUs |
| 0x3301e0 / 0x330ce0 / 0x330920 | states: choosing / mode selection (our set-up instead) / player window. Events -3 enter, -4 leave, 0 frame; **-1 and -2 must stay unhandled (0x465310) or the state machine loops forever** |
| 0x32f390 | starts the chosen mode after the player window (hooked) |
| 0x3ec780 | set state |
| 0x1d416d0 / 0x1d41708 / 0x1d417b0 | tables for 7 panels: names, help texts, cursor steps (replaced by tables of 8) |
| 0x422930 | text lookup by key (hooked; `tetris_better` replaces its caller 0x424180) |
| texture object | +0x48 shader view (owned), +0x38 the same pointer, +0x40 texture |

Text uses the game's own font (`scalablefont/MikadoBold.pac`), read at run time; Segoe UI if that fails.

State 5 also appears briefly after every round, so "match over" needs state 5 *and* a player with enough sets.
Menus read pads and keyboard below the logical layer; the overlay therefore withholds input at XInput and the
window procedure.
