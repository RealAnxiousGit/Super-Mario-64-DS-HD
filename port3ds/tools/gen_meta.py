#!/usr/bin/env python3
"""Generate copyright-free homebrew 3DS icon.png (48x48), banner.png (256x128), and banner.wav."""

import math
import pathlib
import struct
import wave
from PIL import Image, ImageDraw

OUT = pathlib.Path(__file__).resolve().parent.parent / "meta"
OUT.mkdir(parents=True, exist_ok=True)


def make_icon() -> None:
    img = Image.new("RGBA", (48, 48), (42, 35, 32, 255))
    d = ImageDraw.Draw(img)
    d.rectangle([2, 2, 45, 45], fill=(200, 40, 32, 255), outline=(232, 185, 35, 255), width=2)
    # Minimal 5-point gold star emblem
    cx, cy = 24, 24
    pts = []
    for i in range(10):
        ang = -math.pi / 2 + i * math.pi / 5
        r = 14 if (i % 2 == 0) else 6
        pts.append((cx + math.cos(ang) * r, cy + math.sin(ang) * r))
    d.polygon(pts, fill=(232, 185, 35, 255))
    img.save(OUT / "icon.png")


def make_banner() -> None:
    img = Image.new("RGBA", (256, 128), (246, 239, 224, 255))
    d = ImageDraw.Draw(img)
    d.rectangle([0, 0, 255, 28], fill=(42, 35, 32, 255))
    d.rectangle([0, 28, 255, 32], fill=(200, 40, 32, 255))
    d.rectangle([16, 44, 239, 112], fill=(238, 228, 210, 255), outline=(42, 35, 32, 255), width=2)
    cx, cy = 54, 78
    pts = []
    for i in range(10):
        ang = -math.pi / 2 + i * math.pi / 5
        r = 20 if (i % 2 == 0) else 9
        pts.append((cx + math.cos(ang) * r, cy + math.sin(ang) * r))
    d.polygon(pts, fill=(232, 185, 35, 255), outline=(42, 35, 32, 255))
    d.text((88, 64), "SUPER MARIO 64 DS", fill=(200, 40, 32, 255))
    d.text((88, 84), "HD FOR NINTENDO 3DS", fill=(31, 26, 23, 255))
    img.save(OUT / "banner.png")


def make_wav() -> None:
    sr = 22050
    notes = [523.25, 659.25, 783.99, 1046.50]
    samples = []
    for ni, f in enumerate(notes):
        dur = int(sr * 0.14)
        for i in range(dur):
            env = 1.0 - (i / dur)
            val = math.sin(2.0 * math.pi * f * i / sr) * 0.35 * env
            samples.append(int(val * 32767))
    with wave.open(str(OUT / "banner.wav"), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(struct.pack(f"<{len(samples)}h", *samples))


if __name__ == "__main__":
    make_icon()
    make_banner()
    make_wav()
    print("Generated icon.png, banner.png, banner.wav in", OUT)
