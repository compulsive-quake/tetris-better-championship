<p align="center"><img src="docs/icon.png" width="128" alt="tetris-better icon"></p>

# tetris-better

A Puyo Puyo Tetris 2 (Steam) mod that adds **custom gamepad presets** to
**Options & Data → Options → Gamepad Controls**, with an editor to create them.

![The X Hard Drop preset in the game's Gamepad Controls screen](docs/controls.png)

- Up to 7 custom presets after "One-Hand", each with its own name, help text and controller diagram
- Any of the 12 buttons for any action, up to two buttons per action (the game's limit)
- Edits apply while the game runs: open Controls again to see them
- Each player can pick a custom preset on character select in local multiplayer

> Worried about bans? See [Will I get banned?](#will-i-get-banned).

Out of the box (no profiles file) there is one preset, **X Hard Drop**: the "Normal" layout,
but D-Pad Up/Down do nothing. Hard drop moves to X and soft drop to Y.

| Action | Button |
|---|---|
| Move left / right | D-Pad ← / → (and left stick) |
| Quick / Hard Drop | **X** |
| Fast / Soft Drop | **Y** |
| D-Pad ↑ / ↓ | *(none)* |
| Rotate left / right | A / B |
| Hold | LB / RB |
| Skill 1 / 2 / 3 | Y / LT / RT |

The preset appears after "One-Hand" in the selector, with its own name, help text and controller
diagram. It is saved like any other preset.

In local multiplayer, each player can also pick it for their own controller on the character-select
screen's Controls setting. Player 1 starts with the preset chosen in Options.

Button names are Xbox (XInput) names. X is the left face button.

## Install

1. Download `dinput8.dll` and `tetris_better_editor.exe` from the latest
   [release](https://github.com/compulsive-quake/tetris-better/releases/latest).
2. Copy `dinput8.dll` next to `PuyoPuyoTetris2.exe`
   (default: `C:\Program Files (x86)\Steam\steamapps\common\PuyoPuyoTetris2`).
3. Start the game and pick a preset in Options & Data → Options → Gamepad Controls.

The editor is not code-signed, so Windows SmartScreen may say "Windows protected your PC" the
first time you run it. Choose **More info → Run anyway**, or build it yourself (below).

### Verify the download

Releases are built by [GitHub Actions](.github/workflows/build.yml) from the tagged source, not
on anyone's PC. Each release lists:

- **Build attestations.** They prove a file came from this repo's build. With the
  [GitHub CLI](https://cli.github.com/):
  `gh attestation verify dinput8.dll --repo compulsive-quake/tetris-better`
- **VirusTotal scans** of both files.
- **SHA-256 checksums.** Check yours with `Get-FileHash dinput8.dll` in PowerShell.

A few antivirus engines may flag `dinput8.dll` with a generic or heuristic name. That is common
for game mods: it is a DLL that the game loads in place of a Windows one and that changes the
game's code in memory, which is what some malware does too. The full source is in `src/`, and
the build is reproducible: building from source gives byte-identical files to the release.

At the time of v1.1.2, VirusTotal shows the editor clean and `dinput8.dll` flagged by 1 of 70
engines: Microsoft's `Trojan:Win32/Wacatac.C!ml`. The `!ml` means a machine-learning guess, and
that name is a well-known false positive for unsigned mod DLLs. Because Microsoft's engine is
Windows Defender, Defender may quarantine the DLL. If it does, and you trust the build (see the
attestation check above), restore it under Windows Security → Virus & threat protection →
Protection history, or build it yourself.

## Championship (local multiplayer)

A separate mod in the same repo: `xinput1_3.dll`. It works with or without `dinput8.dll`; copy it next to
`PuyoPuyoTetris2.exe` the same way. Delete it to uninstall.

Line up a list of games (say three Sprints, three Ultras, then a Marathon), play them in order with 2 to 4
players, and crown a champion.

1. In the main menus, press **View/Back** on a gamepad (or **F2**).
2. Pick games on the left with **A**. Add the same one again to play it more than once (up to 20 games).
   Press right to reorder (**A** picks up and drops) or remove (**X**). **LB** changes the number of
   players and **RB** how many of them are CPUs.
3. Press **START**. Everybody confirms characters and rules before each game, as usual.

| Place | Trophy | Points |
|---|---|---|
| 1st | gold | 3 |
| 2nd | silver | 2 |
| 3rd | bronze | 1 |
| 4th | 💩 | 0 |

- After each game the trophy wall shows who placed where and everything won so far.
- During games, each player's trophies and points are shown below their portrait and name.
- After the last game, the most points wins. Ties go to whoever has more golds, then more silvers; if that
  is equal too, the title is shared.
- Players who tie in a game get the same trophy, like the game's own "1st" badges.
- In battle modes, places are decided by sets, then rounds won, then who lasted longest in the final round,
  then score.
- Quitting a game or backing out of character select pauses the championship: play that game again, or end it.
- The "Save 1P's replay?" question after the endless modes is skipped, so those replays are not saved.
- The list is remembered in `championship.ini` in the game folder.

Available: Versus, Fusion, Swap, Party, Big Bang, Sprint, Marathon, Ultra, Endless Puyo, Endless Fever and
Tiny Puyo. Skill Battle is not included.

Keyboard on the championship screens: arrows, Enter = A, Esc = B, X, Q/E = LB/RB, Space = START.

## Custom profiles

![tetris-better profile editor](docs/editor.png)

Run `tetris_better_editor.exe` (it can live anywhere). It finds the game through Steam, or use
**Browse...** to point it at the game folder.

- **New** starts from the Normal layout; **Duplicate** copies the selected profile.
- Pick up to two buttons per action. The status line warns about buttons used for several actions
  (allowed: the game does this itself in One-Hand).
- **Save** writes `tetris_better_profiles.ini` to the game folder. If the game is running, open
  Options → Gamepad Controls again to see the changes.

The list order is the menu order, and the game remembers a preset by its position. Moving or
deleting profiles therefore changes which profile a saved choice points to. A choice pointing past
the last profile falls back to Normal.

The file is plain UTF-8 text and can also be edited by hand:

```ini
[profile]
name=X Hard Drop
help=D-Pad Up/Down are not used.\n* X: Quick/Hard Drop. Y: Fast/Soft Drop.
move_left=Left
move_right=Right
hard_drop=X
soft_drop=Y
rotate_left=A
rotate_right=B
hold=RB,LB
skill1=Y
skill2=LT
skill3=RT
```

Buttons: `Up Down Left Right A B X Y LB RB LT RT` (Xbox names). D-Pad buttons also respond to the
left stick, as in the built-in presets.

To uninstall, delete `dinput8.dll` (and `tetris_better_profiles.ini`) from the game folder.
**Switch to a built-in preset first:** without the mod, a saved custom choice has no bindings, so
gamepad controls would not respond until you pick a preset again in Options.

## Build from source

Requirements: 64-bit Windows 10/11, [Git](https://git-scm.com/) (or the GitHub CLI), and internet
access for the one-time setup. No Visual Studio, Python or other tools are needed: `setup.ps1`
fetches a self-contained Zig C compiler into `tools\`. To run the result you need the Steam
version of Puyo Puyo Tetris 2 (the mod targets its current patch, 1.34).

```powershell
gh repo clone compulsive-quake/tetris-better    # or git clone
cd tetris-better
powershell -ExecutionPolicy Bypass -File setup.ps1   # once: downloads Zig 0.17.1 (checksum-verified) into tools\
powershell -ExecutionPolicy Bypass -File build.ps1   # -> build\dinput8.dll, build\tetris_better_editor.exe
```

Then copy `build\dinput8.dll` into the game folder as in [Install](#install). The game must be
closed, because Windows locks the DLL while the game runs.

From Git Bash, `./build.sh` builds (after `setup.ps1`), and `./install.sh` copies the DLL into
the game folder (`./install.sh uninstall` removes it). Set `PPT2_DIR` if the game is not in the
default Steam library.

## How it works

The game files are not modified. `dinput8.dll` is a proxy that the game loads at startup. It
forwards DirectInput to the system DLL and patches the game in memory once Steam's DRM has
decrypted the code. It checks the exact bytes of every patch site first, and if the game version
differs it patches nothing and logs why.

A log is written to `tetris_better.log` in the game folder.

Supported build: Steam, `patch1_34` (see `image/x64/raw/revision.txt`).
Reverse-engineering notes are in [NOTES.md](NOTES.md).

## Will I get banned?

**Short answer: very unlikely, but nobody can guarantee it. Using this mod is your choice and your
risk.**

What was checked while building the mod:

- **No anti-cheat.** The game folder contains only the game, Steam's standard `steam_api64.dll`
  and a crash reporter. There is no Easy Anti-Cheat, BattlEye or similar, and the exe loads no
  anti-cheat module. Its only protection is Steam's DRM wrapper (SteamStub), which prevents
  piracy and does not look for mods.
- **No VAC.** A visible ban on a Steam profile comes from Valve Anti-Cheat (VAC), and only in
  games that use VAC. Puyo Puyo Tetris 2 does not, as far as can be seen, and none of its files
  refer to it. A VAC mark on your Steam profile is not a realistic outcome.
- **What the mod changes.** Only which button does which action, on your own PC. The game still
  just sees "hard drop pressed". The mod does not touch piece randomness, speed, timing or scores,
  sends nothing extra online, and automates nothing. Functionally it is the same as remapping
  buttons with Steam Input or controller software.
- **The one visible trace online.** Your controls preset is a number. With a custom preset
  selected, that number is past One-Hand, beyond the presets the normal game has. Players without
  the mod would see a blank preset name if the game shows them yours. It is harmless, but it
  is the only sign that you use the mod.
- **Other games.** Tetris 99, Tetris Effect and other Tetris games are separate games. This mod
  cannot affect them.

**Online play should be safe, but it is your decision.** SEGA runs the online servers and could in
principle check things that cannot be seen from the game files. If you want zero risk in online
or ranked play, switch to a built-in preset and remove `dinput8.dll` before playing online, or
use the mod only offline.

**Disclaimer.** This mod is unofficial and not affiliated with or endorsed by SEGA, Valve or The
Tetris Company. It is provided as is, without warranty of any kind. Use it at your own
discretion. The author is not responsible for any account suspension, ban or other consequence of
using it.

## Limitations

- Online, other players only see a custom preset's name if they also run the mod (it is cosmetic
  only; inputs are handled locally).
- The controller diagram for custom presets uses the Expert layout. The RT label has no row in
  the button list.
