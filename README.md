# Super Mario 64 DS HD (Nintendo 3DS)

A native Nintendo 3DS HD engine and asset-extraction pipeline for **Super Mario 64 DS**, inspired by the Super Mario 64 3DS port.

This repository contains **zero** copyrighted Nintendo code, ROMs, or game assets. You must supply your own legally dumped `.nds` copy of *Super Mario 64 DS* (USA, Europe, Japan, or Korea).

## Features
- **True 5:3 Widescreen (400×240)** top screen with **320×240** bottom screen HUD, minimap radar, and touch controls.
- **60 FPS Render Interpolation** (with **30 FPS** toggle) and automatic **New 3DS 804 MHz / L2 cache** speedup.
- **Circle Pad 360° Analog Movement** (walk-to-run tilt curve, plus optional classic run button) and **C-Stick Puppycam Freecam** (with D-Pad fallback on Old 3DS and live toggle to Classic camera).
- **Hardware Anti-Aliasing & Stereoscopic 3D**: `Disabled` (enables 1–100% 3D Depth slider), `2x` (800px wide), and `4x` (800×480 2×2 FSAA). Enabling Anti-Aliasing or running on 2DS/New 2DS XL automatically locks 3D Depth off.
- **Anisotropic Filtering Tiers**: `Off`, `2x`, `4x`, `8x`, and `16x` backed by pre-generated Lanczos mipmap chains and PICA200 LOD-bias sharpening.
- **HD Texture & 44.1 kHz Audio Pipeline (`extract_nds_rom.py`)**:
  - Edge-directed 2×–4× xBRZ texture upscaling + 4-level Lanczos mipmaps + PICA200 8×8 Morton hardware swizzling.
  - Band-limited windowed-sinc resampling of SDAT wave archives to 16-bit 44.1 kHz with preserved loop points.
- **In-Game & Main Menu Settings**: Smooth-scrolling settings menu accessible from the Title/File Select screen, Pause Menu (`START`), and Bottom Screen.
- **Dedicated Test Lab (`SM64TestLab.3dsx`)**: Wireframe 3D test arena for Yoshi/Mario physics, KCL collision, Puppycam, and 60fps interpolation assertions.

## Release Files
Each GitHub release ships 3 files:
1. `extract_nds_rom.py` — Standalone PC asset extractor with native OS Import/Export dialogs.
2. `SuperMario64DSHD.cia` — Installable 3DS title (FBI / Azahar).
3. `SuperMario64DSHD.3dsx` — Homebrew Launcher executable.

## Quick Setup
1. Run `python extract_nds_rom.py` on your PC (Python 3.10+; `Pillow` and `numpy` recommended for fastest extraction).
2. Select your own *Super Mario 64 DS* `.nds` ROM when prompted.
3. Export the generated assets folder to your 3DS SD card at:
   `sdmc:/3ds/Super Mario 64 DS HD`
4. Install `SuperMario64DSHD.cia` with FBI (or place `SuperMario64DSHD.3dsx` in `sdmc:/3ds/` and launch via Homebrew Launcher).

> If the assets are missing at launch, the app displays setup instructions and exits cleanly on `START` or `B`.

## Controls
- **Circle Pad**: 360° analog movement
- **C-Stick** (or **D-Pad** on Old 3DS): Puppycam Freecam orbit
- **A**: Jump / Double & Triple Jump / Yoshi Flutter
- **R**: Crouch / Ground Pound / Long Jump / Backflip
- **L / ZL**: Recenter camera
- **X**: Switch character (Mario / Yoshi / Luigi / Wario)
- **Y**: Cycle extracted course
- **START**: Pause Menu

## Building from Source
Requires `devkitARM`, `libctru`, `citro3d`, `citro2d`, `picasso`, `3dsxtool`, `smdhtool`, `bannertool`, and `makerom`:
```bash
python3 port3ds/tools/gen_meta.py
bash port3ds/build_3ds.sh
```

## Credits
See [CREDITS.md](CREDITS.md).
