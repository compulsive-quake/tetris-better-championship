#!/usr/bin/env sh
# Copies Championship into the game's mods folder (or removes it with: ./install.sh uninstall).
# It needs the mod loader: https://github.com/compulsive-quake/tetris-better
set -e
cd "$(dirname "$0")"
GAME="${PPT2_DIR:-/c/Program Files (x86)/Steam/steamapps/common/PuyoPuyoTetris2}"
[ -f "$GAME/PuyoPuyoTetris2.exe" ] || { echo "game not found in $GAME (set PPT2_DIR)"; exit 1; }
MOD="$GAME/mods/championship"
if [ "$1" = "uninstall" ]; then
    rm -f "$MOD/championship.dll" "$MOD/mod.ini" "$MOD/icon.png"
    rmdir "$MOD" 2>/dev/null || echo "kept $MOD (saved list and settings)"
    echo "removed Championship"
else
    mkdir -p "$MOD"
    cp build/championship/championship.dll build/championship/mod.ini build/championship/icon.png "$MOD/"
    echo "installed to $MOD"
fi
