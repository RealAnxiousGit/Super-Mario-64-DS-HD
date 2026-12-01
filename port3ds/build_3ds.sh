#!/usr/bin/env bash
set -euo pipefail

export DEVKITPRO=/opt/devkitpro
export DEVKITARM=/opt/devkitpro/devkitARM
export PATH="$HOME/bin:$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"

SRC_WIN="/mnt/c/Users/NickBin/Documents/Claude/SuperMario643DS/port3ds"
REL_WIN="/mnt/c/Users/NickBin/Documents/Claude/SuperMario643DS/release"
BUILD="$HOME/sm64ds3ds-build"

mkdir -p "$BUILD/obj" "$BUILD/gen" "$REL_WIN"

# 1. Compile PICA200 vertex shader -> sm64ds.shbin + sm64ds_shbin.h
picasso -o "$BUILD/gen/sm64ds.shbin" "$SRC_WIN/shaders/sm64ds.v.pica"
bin2s "$BUILD/gen/sm64ds.shbin" > "$BUILD/gen/sm64ds_shbin.s"
arm-none-eabi-as -march=armv6k "$BUILD/gen/sm64ds_shbin.s" -o "$BUILD/obj/sm64ds_shbin.o"
cat > "$BUILD/gen/sm64ds_shbin.h" << 'EOF'
#pragma once
#include <3ds/types.h>
#ifdef __cplusplus
extern "C" {
#endif
extern const u8 sm64ds_shbin[];
extern const u32 sm64ds_shbin_size;
#ifdef __cplusplus
}
#endif
EOF

CXXFLAGS="-std=gnu++14 -O2 -Wall -Wextra -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -fno-exceptions -fno-rtti -D__3DS__ -I$SRC_WIN/include -I$BUILD/gen -I$DEVKITPRO/libctru/include"
LDFLAGS="-specs=3dsx.specs -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -L$DEVKITPRO/libctru/lib -lcitro2d -lcitro3d -lctru -lm"

COMMON_SRCS=(settings assets kcl physics puppycam gfx_pica3d audio_ndsp ui_screens)
COMMON_OBJS=("$BUILD/obj/sm64ds_shbin.o")

for f in "${COMMON_SRCS[@]}"; do
    arm-none-eabi-g++ $CXXFLAGS -c "$SRC_WIN/src/${f}.cpp" -o "$BUILD/obj/${f}.o"
    COMMON_OBJS+=("$BUILD/obj/${f}.o")
done

# 2. Build SuperMario64DSHD.elf / .3dsx / .cia
arm-none-eabi-g++ $CXXFLAGS -c "$SRC_WIN/src/main.cpp" -o "$BUILD/obj/main.o"
arm-none-eabi-g++ "${COMMON_OBJS[@]}" "$BUILD/obj/main.o" $LDFLAGS -o "$BUILD/SuperMario64DSHD.elf"

smdhtool --create "Super Mario 64 DS HD" "Widescreen 60fps 3DS Port" "RealAnxiousGit" "$SRC_WIN/meta/icon.png" "$BUILD/SuperMario64DSHD.smdh"
3dsxtool "$BUILD/SuperMario64DSHD.elf" "$REL_WIN/SuperMario64DSHD.3dsx" --smdh="$BUILD/SuperMario64DSHD.smdh"

bannertool makebanner -i "$SRC_WIN/meta/banner.png" -a "$SRC_WIN/meta/banner.wav" -o "$BUILD/banner.bnr"
bannertool makesmdh -s "Super Mario 64 DS HD" -l "Super Mario 64 DS HD (3DS)" -p "RealAnxiousGit" -i "$SRC_WIN/meta/icon.png" -o "$BUILD/icon.icn"
makerom -f cia -o "$REL_WIN/SuperMario64DSHD.cia" -rsf "$SRC_WIN/meta/sm64dshd.rsf" -target t -elf "$BUILD/SuperMario64DSHD.elf" -icon "$BUILD/icon.icn" -banner "$BUILD/banner.bnr"

# 3. Build SM64TestLab.3dsx
arm-none-eabi-g++ $CXXFLAGS -c "$SRC_WIN/src/test_lab_main.cpp" -o "$BUILD/obj/test_lab_main.o"
arm-none-eabi-g++ "${COMMON_OBJS[@]}" "$BUILD/obj/test_lab_main.o" $LDFLAGS -o "$BUILD/SM64TestLab.elf"
smdhtool --create "SM64DS Test Lab" "Physics, KCL, Puppycam & 60fps Arena" "RealAnxiousGit" "$SRC_WIN/meta/icon.png" "$BUILD/SM64TestLab.smdh"
3dsxtool "$BUILD/SM64TestLab.elf" "$REL_WIN/SM64TestLab.3dsx" --smdh="$BUILD/SM64TestLab.smdh"

ls -lh "$REL_WIN/SuperMario64DSHD.3dsx" "$REL_WIN/SuperMario64DSHD.cia" "$REL_WIN/SM64TestLab.3dsx"
