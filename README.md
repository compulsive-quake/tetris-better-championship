<p align="center"><img src="docs/championship/icon.png" width="128" alt="Championship icon"></p>

# tetris-better: Championship

A Puyo Puyo Tetris 2 (Steam) mod that adds a **Championship** to the **Multiplayer** menu: a local
multiplayer playlist of modes for 2 to 4 players, with trophies for every game and a champion at the end.

![The Championship panel in the Multiplayer menu](docs/championship/menu.png)

- Any mix of 11 modes, up to 20 games, in any order
- Modes of other mods appear by themselves
- Gold, silver, bronze (and a consolation prize) after every game
- CPU players can fill empty seats
- Works with gamepads, keyboard and mouse

> Worried about bans? See [Will I get banned?](#will-i-get-banned).
> Looking for custom gamepad presets? That is a separate mod:
> [tetris-better-controls](https://github.com/compulsive-quake/tetris-better-controls). The two work alone or together.

## Install

1. Close the game and install the [mod loader](https://github.com/compulsive-quake/tetris-better).
2. Download `championship.zip` from the latest [release](https://github.com/compulsive-quake/tetris-better-championship/releases/latest)
   and unpack it into the `mods` folder of the game, so that you have `mods\championship\championship.dll`
   (default game folder: `C:\Program Files (x86)\Steam\steamapps\common\PuyoPuyoTetris2`).
3. Start the game. The main menu now has a **Mods** tab at the top right. Open it with **Y** (keyboard: **M**) or a click to
   check that Championship is running.
4. Open **Multiplayer**: Championship is the first panel.

![The Mods tab at the top right of the main menu](docs/championship/mods_tab.png)
![The Mods window with Championship running](docs/championship/mods_window.png)

**Updating from 1.0:** the loader replaces the old `xinput1_3.dll`. Your list and settings are taken over.

To uninstall, delete the folder `mods\championship`.

## How to play

Line up a list of games (say three Sprints, three Ultras, then a Marathon), play them in order with 2 to 4
players, and crown a champion.

1. Open **Multiplayer** and choose **Championship**, the first panel of the upper row. (The mod makes Versus,
   Skill Battle and Swap as small as the lower panels to fit it in.)
2. Pick games on the left with **A**. Add the same one again to play it more than once (up to 20 games).
   Press right to reorder (**A** picks up and drops) or remove (**X**).
3. Press **START** or choose **Play!**, then set players and CPUs in the usual "How Many Players?" window.
   Everybody picks a character and controls before the first game and keeps them for the whole championship. Later
   games start at the rules screen: press **A** to play, or **B** to go back and change characters or controls.

![Building a championship](docs/championship/setup.png)

| Place | Trophy | Points |
|---|---|---|
| 1st | gold | 3 |
| 2nd | silver | 2 |
| 3rd | bronze | 1 |
| 4th | 💩, 😢 or none ([your choice](#settings)) | 0 |

- After each game the trophy wall shows who placed where and everything won so far.
- During games, each player's trophies and points are shown below their portrait and name.
- After the last game, the most points wins. Ties go to whoever has more golds, then more silvers; if that
  is equal too, the title is shared.
- Players who tie in a game get the same trophy, like the game's own "1st" badges.
- In battle modes, places are decided by sets, then rounds won, then who lasted longest in the final round,
  then score.
- Puyo or Tetris and the teams are only asked for in battle modes. If the list starts with Challenge modes, character
  select appears once more before the first battle, with everybody's picks already in place.
- Quitting a game or backing out of character select pauses the championship: play that game again, or end it.
- The "Save 1P's replay?" question after the endless modes is skipped, so those replays are not saved.
- The list and settings are remembered in `championship.ini` in the mod's folder.

Available: Versus, Fusion, Swap, Party, Big Bang, Sprint, Marathon, Ultra, Endless Puyo, Endless Fever and
Tiny Puyo. Skill Battle is not included.

**Modes of other mods** (green in the list) appear by themselves if the mod offers them to the
[mod loader](https://github.com/compulsive-quake/tetris-better) 2.1 or later. If a mode has a number to choose, such as the lines of
a Sprint, you are asked when you add it. When a mod is removed, its games stay in your list as "Missing" and are skipped.

Keyboard on the championship screens: arrows, Enter = A, Esc = B, X, S = Y, Space = START. With the mouse: click a game
to add it, drag entries to reorder them, right-click an entry (or click its cross) to remove it.

### Settings

Press **Y** (keyboard: **S**) or click **Settings** on the set-up screen to choose the **4th place trophy**: a poop
emoji, a sad face or none. It only changes the picture, not the points.

![Championship settings](docs/championship/settings.png)

### Screenshots

![Trophies and points during a game](docs/championship/in_game.png)
![The trophy wall after a game](docs/championship/trophy_wall.png)
![The final results](docs/championship/results.png)

## Verify the download

Releases are built by [GitHub Actions](.github/workflows/build.yml) from the tagged source, not on anyone's
PC. Each release lists:

- **A build attestation.** It proves the file came from this repo's build. With the
  [GitHub CLI](https://cli.github.com/): `gh attestation verify championship.zip --repo compulsive-quake/tetris-better-championship`
- **A VirusTotal scan.**
- **The SHA-256 checksum.** Check yours with `Get-FileHash championship.zip` in PowerShell.

A few antivirus engines may flag the file with a generic or heuristic name. That is common for game mods: it is
a DLL that changes the game's code in memory, which is what
some malware does too. The full source is in `src/championship`, and the build is reproducible: building from
source gives a byte-identical file.

## Build from source

Requirements: 64-bit Windows 10/11, [Git](https://git-scm.com/) and internet access for the one-time setup.
`setup.ps1` fetches a self-contained Zig C++ compiler into `tools\`; nothing else is needed. To run the result
you need the Steam version of Puyo Puyo Tetris 2 (patch 1.34).

```powershell
gh repo clone compulsive-quake/tetris-better-championship    # or git clone
cd tetris-better-championship
powershell -ExecutionPolicy Bypass -File setup.ps1   # once: downloads Zig 0.17.1 (checksum-verified)
powershell -ExecutionPolicy Bypass -File build.ps1   # -> build\championship
```

The repo also contains the source of the presets mod (`dinput8.dll` and its editor), and the build makes those
too. Their releases and documentation are in [tetris-better-controls](https://github.com/compulsive-quake/tetris-better-controls).

From Git Bash, `./build.sh` builds and `./install.sh` copies Championship into the game's `mods` folder
(`./install.sh uninstall` removes it). Set `PPT2_DIR` if the game is not in the default Steam library.

## How it works

The game files are not modified. The [mod loader](https://github.com/compulsive-quake/tetris-better) starts
the mod once Steam's DRM has decrypted the game, and the mod changes the game in memory. It compares the code
it changes with the version it knows; if that differs, Championship stays off and the Mods menu says so.

The new menu panel is made from the game's own menu files, and the text uses the game's own font. Both are read
from your installation at run time; the mod contains no SEGA assets. The trophies are drawn by the mod.

Messages go to the loader's log, `mods\loader.log`. Supported build: Steam, `patch1_34`. Reverse-engineering
notes are in [NOTES.md](NOTES.md).

## Will I get banned?

**Short answer: very unlikely, but nobody can guarantee it. Using this mod is your choice and your risk.**

- **No anti-cheat.** The game folder contains no Easy Anti-Cheat, BattlEye or similar, and the exe loads no
  anti-cheat module. Its only protection is Steam's DRM wrapper, which does not look for mods.
- **No VAC.** The game does not use Valve Anti-Cheat, as far as can be seen, so a VAC mark on your Steam profile is
  not a realistic outcome.
- **Local only.** Championship is part of the local Multiplayer menu. It has no online part, contains no network
  code, and does not touch piece randomness, speed or scores.
- **It is still loaded when you go online.** The DLL stays in memory for as long as the game runs. If you want zero
  risk in online or ranked play, remove the loader (`xinput1_3.dll`) first.

**Disclaimer.** This mod is unofficial and not affiliated with or endorsed by SEGA, Valve or The Tetris Company. It
is provided as is, without warranty of any kind. Use it at your own discretion. The author is not responsible for
any account suspension, ban or other consequence of using it.

## Limitations

- Skill Battle cannot be added to a championship.
- The word "Championship" and the mod's own screens are in English, whatever the game's language. Only English has
  been tested in the game.
- Steam version, patch 1.34 only.
