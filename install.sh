#!/usr/bin/env sh
# Copies both mods into the game folder (or removes them with: ./install.sh uninstall).
set -e
cd "$(dirname "$0")"
GAME="${PPT2_DIR:-/c/Program Files (x86)/Steam/steamapps/common/PuyoPuyoTetris2}"
[ -f "$GAME/PuyoPuyoTetris2.exe" ] || { echo "game not found in $GAME (set PPT2_DIR)"; exit 1; }
if [ "$1" = "uninstall" ]; then
    rm -f "$GAME/dinput8.dll" "$GAME/tetris_better.log" "$GAME/xinput1_3.dll" "$GAME/championship.log"
    echo "removed mods from $GAME"
    echo "If 'X Hard Drop' was selected, pick another preset BEFORE uninstalling, or gamepad controls will not respond."
else
    cp build/dinput8.dll "$GAME/dinput8.dll"
    cp build/xinput1_3.dll "$GAME/xinput1_3.dll"
    echo "installed dinput8.dll and xinput1_3.dll to $GAME"
fi
