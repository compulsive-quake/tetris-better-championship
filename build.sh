#!/usr/bin/env sh
# Builds build/dinput8.dll (presets mod), build/championship/ (championship, a mod for the mod loader) and
# build/tetris_better_editor.exe with the Zig from setup.ps1.
set -e
cd "$(dirname "$0")"
ZIG=$(ls -d tools/zig-*/ 2>/dev/null | head -1)zig.exe
mkdir -p build/championship
"$ZIG" cc -target x86_64-windows-gnu -O2 -shared -s -Wall -Wextra \
    -o build/dinput8.dll src/tetris_better.c src/profiles.c src/dinput8.def
"$ZIG" c++ -target x86_64-windows-gnu -O2 -shared -s -Wall -Wextra -Wno-cast-function-type -Wno-missing-field-initializers \
    -fno-exceptions -fno-rtti -o build/championship/championship.dll src/championship/*.cpp \
    -ld3d11 -ldxgi -luuid -ld2d1 -ldwrite -luser32 -lgdi32
cp src/championship/mod.ini src/championship/icon.png build/championship/
"$ZIG" cc -target x86_64-windows-gnu -O2 -s -Wall -Wextra -municode -Wl,--subsystem,windows \
    -o build/tetris_better_editor.exe src/editor.c src/profiles.c src/editor.rc \
    -luser32 -lgdi32 -lcomctl32 -lshell32 -lole32 -ladvapi32
rm -f build/*.lib build/*.pdb build/championship/*.lib build/championship/*.pdb
echo "built build/dinput8.dll, build/championship and build/tetris_better_editor.exe"
