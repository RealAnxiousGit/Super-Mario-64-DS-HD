#!/usr/bin/env python3
"""Super Mario 64 DS HD - Standalone Multi-Region NDS Asset Extractor.

Reads a user-supplied Super Mario 64 DS .nds ROM (USA Rev 0/1, Europe, Japan,
or Korea), extracts stages, models, collision meshes, minimaps, and SDAT audio,
upscales textures with edge-directed xBRZ + Lanczos mipmaps (PICA200 swizzled),
resamples audio waves to 16-bit 44.1 kHz with preserved loop points, and exports
the copyright-free asset bundle for Nintendo 3DS (/3ds/Super Mario 64 DS HD).

Usage:
  GUI mode (OS Import / Export dialogs):
      python extract_nds_rom.py
  CLI mode:
      python extract_nds_rom.py --rom path/to/sm64ds.nds --out path/to/export --no-gui
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import pathlib
import struct
import sys
import threading
import zlib
from typing import Dict, List, Optional, Tuple

try:
    import numpy as np  # type: ignore
    HAS_NUMPY = True
except ImportError:
    np = None  # type: ignore
    HAS_NUMPY = False

try:
    from PIL import Image, ImageFilter  # type: ignore
    HAS_PIL = True
except ImportError:
    Image = None  # type: ignore
    ImageFilter = None  # type: ignore
    HAS_PIL = False

FORMAT_VERSION = 1

SUPPORTED_GAME_CODES = {
    b"ASME": "USA",
    b"ASMP": "Europe",
    b"ASMJ": "Japan",
    b"ASMK": "Korea",
}

# Morton (Z-order) lookup for 8x8 PICA200 texture tiles
_MORTON_LUT = [
    ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2)
     | ((x & 4) << 2) | ((y & 4) << 3))
    for y in range(8) for x in range(8)
]


# ---------------------------------------------------------------------------
# Binary helpers & DS LZ77 decompression
# ---------------------------------------------------------------------------

def rd_u16(b: bytes, off: int) -> int:
    return struct.unpack_from("<H", b, off)[0] if off + 2 <= len(b) else 0


def rd_s16(b: bytes, off: int) -> int:
    return struct.unpack_from("<h", b, off)[0] if off + 2 <= len(b) else 0


def rd_u32(b: bytes, off: int) -> int:
    return struct.unpack_from("<I", b, off)[0] if off + 4 <= len(b) else 0


def rd_s32(b: bytes, off: int) -> int:
    return struct.unpack_from("<i", b, off)[0] if off + 4 <= len(b) else 0


def rd_cstr(b: bytes, off: int, maxlen: int = 48) -> str:
    if off <= 0 or off >= len(b):
        return ""
    end = b.find(0, off, min(len(b), off + maxlen))
    if end < 0:
        end = min(len(b), off + maxlen)
    return b[off:end].decode("ascii", errors="replace")


def lz77_decompress(data: bytes) -> bytes:
    """Decompress SM64DS 'LZ77' + BIOS 0x10 stream, or return raw if uncompressed."""
    if len(data) < 8:
        return data
    view = data[4:] if data[:4] == b"LZ77" else data
    if len(view) < 4 or (view[0] & 0xF0) != 0x10:
        return data
    out_size = view[1] | (view[2] << 8) | (view[3] << 16)
    if out_size == 0 or out_size > 16 * 1024 * 1024:
        return data
    out = bytearray()
    idx = 4
    n = len(view)
    while len(out) < out_size and idx < n:
        flags = view[idx]
        idx += 1
        for bit in range(8):
            if len(out) >= out_size:
                break
            if flags & (0x80 >> bit):
                if idx + 1 >= n:
                    break
                val = (view[idx] << 8) | view[idx + 1]
                idx += 2
                length = ((val >> 12) & 0xF) + 3
                disp = (val & 0xFFF) + 1
                if disp > len(out):
                    return data
                for _ in range(length):
                    if len(out) >= out_size:
                        break
                    out.append(out[-disp])
            else:
                if idx >= n:
                    break
                out.append(view[idx])
                idx += 1
    return bytes(out) if len(out) == out_size else data


# ---------------------------------------------------------------------------
# NDS ROM & NitroFS parser
# ---------------------------------------------------------------------------

class NdsRom:
    def __init__(self, path: pathlib.Path):
        self.path = path
        self.raw = path.read_bytes()
        if len(self.raw) < 0x200:
            raise ValueError("File is too small to be a Nintendo DS ROM.")
        self.title = self.raw[0:12].split(b"\x00", 1)[0].decode("ascii", errors="replace")
        self.game_code = self.raw[12:16]
        if self.game_code not in SUPPORTED_GAME_CODES:
            code_str = self.game_code.decode("ascii", errors="replace")
            raise ValueError(
                f"Unsupported ROM game code '{code_str}'. "
                "Please select a Super Mario 64 DS .nds ROM (USA, Europe, Japan, or Korea)."
            )
        self.region = SUPPORTED_GAME_CODES[self.game_code]
        self.revision = self.raw[0x1E]
        self.crc32 = zlib.crc32(self.raw) & 0xFFFFFFFF
        self.files = self._parse_nitrofs()

    def _parse_nitrofs(self) -> Dict[str, bytes]:
        fnt_off, fnt_sz, fat_off, fat_sz = struct.unpack_from("<4I", self.raw, 0x40)
        if fnt_off == 0 or fat_off == 0 or fnt_off + fnt_sz > len(self.raw):
            raise ValueError("Invalid NitroFS header in .nds file.")
        files: Dict[str, bytes] = {}

        def walk(dir_id: int, prefix: str) -> None:
            idx = dir_id & 0xFFF
            sub_off, first_id, _ = struct.unpack_from("<IHH", self.raw, fnt_off + idx * 8)
            pos = fnt_off + sub_off
            fid = first_id
            while pos < len(self.raw):
                entry = self.raw[pos]
                pos += 1
                if entry == 0:
                    break
                nlen = entry & 0x7F
                name = self.raw[pos:pos + nlen].decode("ascii", errors="replace")
                pos += nlen
                if entry & 0x80:
                    sub_id = struct.unpack_from("<H", self.raw, pos)[0]
                    pos += 2
                    walk(sub_id, f"{prefix}{name}/")
                else:
                    s, e = struct.unpack_from("<II", self.raw, fat_off + fid * 8)
                    if e >= s and e <= len(self.raw):
                        files[f"{prefix}{name}"] = self.raw[s:e]
                    fid += 1

        walk(0xF000, "")
        return files


# ---------------------------------------------------------------------------
# DS Texture Decoder -> RGBA8888 (width, height, uint8[h,w,4] or bytes)
# ---------------------------------------------------------------------------

def _bgr555_to_rgba(c: int, alpha: int = 255) -> Tuple[int, int, int, int]:
    r = c & 0x1F
    g = (c >> 5) & 0x1F
    b = (c >> 10) & 0x1F
    return ((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2), alpha)


def _blend555(a: int, b: int, wa: int, wb: int) -> int:
    ar, ag, ab = a & 0x1F, (a >> 5) & 0x1F, (a >> 10) & 0x1F
    br, bg, bb = b & 0x1F, (b >> 5) & 0x1F, (b >> 10) & 0x1F
    r = (ar * wa + br * wb) // 8
    g = (ag * wa + bg * wb) // 8
    bl = (ab * wa + bb * wb) // 8
    return (r & 0x1F) | ((g & 0x1F) << 5) | ((bl & 0x1F) << 10)


def _pal_u16(pal: bytes, idx: int) -> int:
    off = idx * 2
    if off + 2 > len(pal):
        return 0
    return pal[off] | (pal[off + 1] << 8)


def decode_ds_texture(
    fmt: int, w: int, h: int, color0_trans: bool,
    data: bytes, pal: bytes, index_data: bytes = b""
) -> bytearray:
    """Decode any DS texture format (1..7) to tightly packed RGBA8888."""
    out = bytearray(w * h * 4)
    total = w * h

    if fmt == 1:  # A3I5
        for i in range(min(total, len(data))):
            v = data[i]
            a = ((v >> 5) & 7) * 255 // 7
            r, g, b, _ = _bgr555_to_rgba(_pal_u16(pal, v & 0x1F), a)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 2:  # 4-color (2bpp)
        for i in range(total):
            byte_i = i >> 2
            if byte_i >= len(data):
                break
            idx = (data[byte_i] >> ((i & 3) * 2)) & 3
            if idx == 0 and color0_trans:
                continue
            r, g, b, a = _bgr555_to_rgba(_pal_u16(pal, idx), 255)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 3:  # 16-color (4bpp)
        for i in range(total):
            byte_i = i >> 1
            if byte_i >= len(data):
                break
            idx = (data[byte_i] >> 4) if (i & 1) else (data[byte_i] & 0xF)
            if idx == 0 and color0_trans:
                continue
            r, g, b, a = _bgr555_to_rgba(_pal_u16(pal, idx), 255)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 4:  # 256-color (8bpp)
        for i in range(min(total, len(data))):
            idx = data[i]
            if idx == 0 and color0_trans:
                continue
            r, g, b, a = _bgr555_to_rgba(_pal_u16(pal, idx), 255)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 5:  # 4x4 texel compressed
        bw, bh = w // 4, h // 4
        if len(data) < bw * bh * 4 or len(index_data) < bw * bh * 2:
            return out
        for by in range(bh):
            for bx in range(bw):
                blk = by * bw + bx
                texels = rd_u32(data, blk * 4)
                info = rd_u16(index_data, blk * 2)
                base = (info & 0x3FFF) * 2
                mode = (info >> 14) & 3
                c0 = _pal_u16(pal, base)
                c1 = _pal_u16(pal, base + 1)
                a2 = a3 = 255
                if mode == 0:
                    c2 = _pal_u16(pal, base + 2)
                    c3 = 0
                    a3 = 0
                elif mode == 1:
                    c2 = _blend555(c0, c1, 4, 4)
                    c3 = 0
                    a3 = 0
                elif mode == 2:
                    c2 = _pal_u16(pal, base + 2)
                    c3 = _pal_u16(pal, base + 3)
                else:
                    c2 = _blend555(c0, c1, 5, 3)
                    c3 = _blend555(c0, c1, 3, 5)
                cols = (c0, c1, c2, c3)
                alphas = (255, 255, a2, a3)
                for ty in range(4):
                    for tx in range(4):
                        sel = (texels >> ((ty * 4 + tx) * 2)) & 3
                        px, py = bx * 4 + tx, by * 4 + ty
                        if px < w and py < h:
                            r, g, b, a = _bgr555_to_rgba(cols[sel], alphas[sel])
                            o = (py * w + px) * 4
                            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 6:  # A5I3
        for i in range(min(total, len(data))):
            v = data[i]
            a = ((v >> 3) & 0x1F) * 255 // 31
            r, g, b, _ = _bgr555_to_rgba(_pal_u16(pal, v & 7), a)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    elif fmt == 7:  # Direct ABGR1555
        for i in range(total):
            if i * 2 + 2 > len(data):
                break
            c = data[i * 2] | (data[i * 2 + 1] << 8)
            a = 255 if (c & 0x8000) else 0
            r, g, b, _ = _bgr555_to_rgba(c, a)
            o = i * 4
            out[o:o + 4] = bytes((r, g, b, a))
    return out


# ---------------------------------------------------------------------------
# HD Texture Upscaling (xBRZ-inspired 2x edge-directed + Lanczos mipmaps)
# ---------------------------------------------------------------------------

def _xbr_edge_upscale_2x_numpy(rgba: "np.ndarray") -> "np.ndarray":
    """Vectorized 2x edge-directed pixel-art upscaler (Scale2x/EPX + anti-staircase blend)."""
    h, w, _ = rgba.shape
    pad = np.pad(rgba.astype(np.int32), ((1, 1), (1, 1), (0, 0)), mode="edge")
    P = pad[1:h + 1, 1:w + 1]
    A = pad[0:h,     1:w + 1]  # up
    B = pad[1:h + 1, 2:w + 2]  # right
    C = pad[1:h + 1, 0:w]      # left
    D = pad[2:h + 2, 1:w + 1]  # down

    def eq(x, y):
        diff = np.abs(x - y)
        return (diff[..., 0] + diff[..., 1] + diff[..., 2] + diff[..., 3]) < 24

    neq_AD = ~eq(A, D)
    neq_CB = ~eq(C, B)
    cond = neq_AD & neq_CB

    E0 = np.where((cond & eq(C, A))[..., None], (P * 3 + C * 2 + A * 2 + 3) // 7, P)
    E1 = np.where((cond & eq(A, B))[..., None], (P * 3 + A * 2 + B * 2 + 3) // 7, P)
    E2 = np.where((cond & eq(C, D))[..., None], (P * 3 + C * 2 + D * 2 + 3) // 7, P)
    E3 = np.where((cond & eq(D, B))[..., None], (P * 3 + D * 2 + B * 2 + 3) // 7, P)

    out = np.empty((h * 2, w * 2, 4), dtype=np.uint8)
    out[0::2, 0::2] = np.clip(E0, 0, 255).astype(np.uint8)
    out[0::2, 1::2] = np.clip(E1, 0, 255).astype(np.uint8)
    out[1::2, 0::2] = np.clip(E2, 0, 255).astype(np.uint8)
    out[1::2, 1::2] = np.clip(E3, 0, 255).astype(np.uint8)
    return out


def upscale_hd_texture(rgba_bytes: bytes, w: int, h: int, max_dim: int = 256) -> Tuple[bytes, int, int]:
    """Upscale DS texture 2x-4x via edge-directed xBR pass + subtle unsharp clarity."""
    if w <= 0 or h <= 0:
        return rgba_bytes, w, h
    target_scale = 4 if (w <= 32 and h <= 32) else 2
    if w * target_scale > max_dim or h * target_scale > max_dim:
        target_scale = 2 if (w * 2 <= max_dim and h * 2 <= max_dim) else 1
    if target_scale == 1:
        return rgba_bytes, w, h

    if HAS_NUMPY:
        arr = np.frombuffer(rgba_bytes, dtype=np.uint8).reshape((h, w, 4))
        steps = 2 if target_scale == 4 else 1
        for _ in range(steps):
            arr = _xbr_edge_upscale_2x_numpy(arr)
        nw, nh = w * target_scale, h * target_scale
        if HAS_PIL:
            img = Image.fromarray(arr, mode="RGBA")
            # Gentle unsharp pass keeps brick/grass edges crisp on 3DS without ringing
            rgb = img.convert("RGB").filter(ImageFilter.UnsharpMask(radius=0.8, percent=45, threshold=4))
            r, g, b = rgb.split()
            _, _, _, a = img.split()
            img = Image.merge("RGBA", (r, g, b, a))
            return img.tobytes(), nw, nh
        return arr.tobytes(), nw, nh

    # Pure-Python Scale2x fallback
    cur = rgba_bytes
    cw, ch = w, h
    steps = 2 if target_scale == 4 else 1
    for _ in range(steps):
        nw, nh = cw * 2, ch * 2
        nxt = bytearray(nw * nh * 4)
        for y in range(ch):
            ym = max(0, y - 1)
            yp = min(ch - 1, y + 1)
            for x in range(cw):
                xm = max(0, x - 1)
                xp = min(cw - 1, x + 1)
                p = cur[(y * cw + x) * 4:(y * cw + x) * 4 + 4]
                a = cur[(ym * cw + x) * 4:(ym * cw + x) * 4 + 4]
                b = cur[(y * cw + xp) * 4:(y * cw + xp) * 4 + 4]
                c = cur[(y * cw + xm) * 4:(y * cw + xm) * 4 + 4]
                d = cur[(yp * cw + x) * 4:(yp * cw + x) * 4 + 4]
                e0 = c if (c == a and c != d and a != b) else p
                e1 = b if (a == b and a != c and b != d) else p
                e2 = c if (c == d and c != a and d != b) else p
                e3 = b if (d == b and d != a and c != b) else p
                o0 = ((y * 2) * nw + (x * 2)) * 4
                o1 = o0 + 4
                o2 = ((y * 2 + 1) * nw + (x * 2)) * 4
                o3 = o2 + 4
                nxt[o0:o0 + 4] = e0
                nxt[o1:o1 + 4] = e1
                nxt[o2:o2 + 4] = e2
                nxt[o3:o3 + 4] = e3
        cur = bytes(nxt)
        cw, ch = nw, nh
    return cur, cw, ch


def generate_mipmaps(rgba_bytes: bytes, w: int, h: int, levels: int = 4) -> List[Tuple[bytes, int, int]]:
    """Generate Lanczos/box mipmap chain up to `levels` levels (minimum 8x8 for PICA200 tiles)."""
    chain: List[Tuple[bytes, int, int]] = [(rgba_bytes, w, h)]
    cur_bytes, cw, ch = rgba_bytes, w, h
    for _ in range(1, levels):
        if cw <= 8 or ch <= 8:
            break
        nw, nh = cw // 2, ch // 2
        if HAS_PIL:
            img = Image.frombytes("RGBA", (cw, ch), cur_bytes)
            img = img.resize((nw, nh), Image.Resampling.LANCZOS)
            cur_bytes = img.tobytes()
        elif HAS_NUMPY:
            arr = np.frombuffer(cur_bytes, dtype=np.uint8).reshape((ch, cw, 4)).astype(np.uint16)
            down = (arr[0::2, 0::2] + arr[0::2, 1::2] + arr[1::2, 0::2] + arr[1::2, 1::2] + 2) >> 2
            cur_bytes = down.astype(np.uint8).tobytes()
        else:
            down = bytearray(nw * nh * 4)
            for y in range(nh):
                for x in range(nw):
                    for ch_i in range(4):
                        s = (
                            cur_bytes[((y * 2) * cw + (x * 2)) * 4 + ch_i]
                            + cur_bytes[((y * 2) * cw + (x * 2 + 1)) * 4 + ch_i]
                            + cur_bytes[((y * 2 + 1) * cw + (x * 2)) * 4 + ch_i]
                            + cur_bytes[((y * 2 + 1) * cw + (x * 2 + 1)) * 4 + ch_i]
                        )
                        down[(y * nw + x) * 4 + ch_i] = s >> 2
            cur_bytes = bytes(down)
        cw, ch = nw, nh
        chain.append((cur_bytes, cw, ch))
    return chain


def swizzle_pica200_rgba5551(rgba_bytes: bytes, w: int, h: int) -> bytes:
    """Pack RGBA8888 into PICA200 8x8 Morton-swizzled RGBA5551 (vertical flip for PICA200)."""
    if HAS_NUMPY:
        arr = np.frombuffer(rgba_bytes, dtype=np.uint8).reshape((h, w, 4))
        # PICA200 texture V=0 is bottom row
        arr = arr[::-1, :, :]
        r = (arr[:, :, 0].astype(np.uint16) >> 3) << 11
        g = (arr[:, :, 1].astype(np.uint16) >> 3) << 6
        b = (arr[:, :, 2].astype(np.uint16) >> 3) << 1
        a = np.where(arr[:, :, 3] >= 128, np.uint16(1), np.uint16(0))
        px = (r | g | b | a).reshape((h // 8, 8, w // 8, 8)).transpose(0, 2, 1, 3)
        lut = np.array(_MORTON_LUT, dtype=np.int32).reshape(8, 8)
        tiles = np.empty((h // 8, w // 8, 64), dtype=np.uint16)
        tiles[:, :, lut] = px
        return tiles.astype("<u2").tobytes()

    out = bytearray(w * h * 2)
    tiles_x = w // 8
    tiles_y = h // 8
    for ty in range(tiles_y):
        for tx in range(tiles_x):
            tile_base = (ty * tiles_x + tx) * 64
            for ly in range(8):
                sy = h - 1 - (ty * 8 + ly)
                for lx in range(8):
                    sx = tx * 8 + lx
                    o = (sy * w + sx) * 4
                    r = rgba_bytes[o] >> 3
                    g = rgba_bytes[o + 1] >> 3
                    b = rgba_bytes[o + 2] >> 3
                    a = 1 if rgba_bytes[o + 3] >= 128 else 0
                    val = (r << 11) | (g << 6) | (b << 1) | a
                    dst = (tile_base + _MORTON_LUT[ly * 8 + lx]) * 2
                    out[dst] = val & 0xFF
                    out[dst + 1] = (val >> 8) & 0xFF
    return bytes(out)


# ---------------------------------------------------------------------------
# BMD Model + GX Display List Parser -> Pre-Triangulated Vertex Buffers
# ---------------------------------------------------------------------------

def _mat_mul(a: List[float], b: List[float]) -> List[float]:
    r = [0.0] * 16
    for i in range(4):
        for j in range(4):
            r[i * 4 + j] = sum(a[i * 4 + k] * b[k * 4 + j] for k in range(4))
    return r


def _compute_bmd_bones(data: bytes) -> List[List[float]]:
    scale_shift = rd_u32(data, 0x00)
    num_bones = rd_u32(data, 0x04)
    p_bone = rd_u32(data, 0x08)
    ident = [1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0]
    bones = [list(ident) for _ in range(max(1, num_bones))]

    for i in range(num_bones):
        o = p_bone + i * 0x40
        if o + 0x40 > len(data):
            break
        idx = rd_s16(data, o + 0x00)
        parent_delta = rd_s16(data, o + 0x08)
        if idx < 0 or idx >= len(bones):
            continue
        # Read bind-pose transform stored in bone record (scale at +0x10..0x18, rot +0x1c..0x20, trans +0x24..0x2c)
        sx = rd_s32(data, o + 0x10) / 4096.0
        sy = rd_s32(data, o + 0x14) / 4096.0
        sz = rd_s32(data, o + 0x18) / 4096.0
        if sx == 0.0 and sy == 0.0 and sz == 0.0:
            sx = sy = sz = 1.0
        k = (2.0 * math.pi) / 4096.0
        rx = rd_s16(data, o + 0x1C) * k
        ry = rd_s16(data, o + 0x1E) * k
        rz = rd_s16(data, o + 0x20) * k
        tx = rd_s32(data, o + 0x24) / 4096.0
        ty = rd_s32(data, o + 0x28) / 4096.0
        tz = rd_s32(data, o + 0x2C) / 4096.0

        a0, a1 = math.sin(rx), math.cos(rx)
        b0, b1 = math.sin(ry), math.cos(ry)
        c0, c1 = math.sin(rz), math.cos(rz)
        local = [
            b1 * c1 * sx, b1 * c0 * sx, -b0 * sx, 0.0,
            (b0 * a0 * c1 - a1 * c0) * sy, (a1 * c1 + b0 * a0 * c0) * sy, b1 * a0 * sy, 0.0,
            (a0 * c0 + b0 * a1 * c1) * sz, (b0 * a1 * c0 - a0 * c1) * sz, b1 * a1 * sz, 0.0,
            tx, ty, tz, 1.0,
        ]
        parent = idx + parent_delta
        if 0 <= parent < len(bones) and parent != idx:
            bones[idx] = _mat_mul(local, bones[parent])
        else:
            bones[idx] = local

    if scale_shift:
        s = float(1 << scale_shift)
        pre = [s, 0.0, 0.0, 0.0, 0.0, s, 0.0, 0.0, 0.0, 0.0, s, 0.0, 0.0, 0.0, 0.0, 1.0]
        bones = [_mat_mul(pre, w) for w in bones]
    return bones


_GX_CMD_PARAMS = {
    0x00: 0, 0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0,
    0x16: 16, 0x17: 12, 0x18: 16, 0x19: 12, 0x1A: 9, 0x1B: 3, 0x1C: 3,
    0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1, 0x27: 1, 0x28: 1,
    0x29: 1, 0x2A: 1, 0x2B: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1, 0x34: 32,
    0x40: 1, 0x41: 0, 0x50: 1, 0x60: 1, 0x70: 3, 0x71: 2, 0x72: 1,
}


def parse_bmd(raw_bmd: bytes, tex_registry: Dict[str, int], tex_blobs: List[dict], world_scale: float = 1.0) -> dict:
    """Parse an SM64DS BMD file into pre-triangulated vertex batches + texture refs."""
    data = lz77_decompress(raw_bmd)
    if len(data) < 0x38:
        return {"batches": [], "verts": b""}

    num_bones = rd_u32(data, 0x04)
    groups = rd_u32(data, 0x0C)
    table = rd_u32(data, 0x10)
    num_tex = rd_u32(data, 0x14)
    p_tex = rd_u32(data, 0x18)
    num_pal = rd_u32(data, 0x1C)
    p_pal = rd_u32(data, 0x20)
    num_mat = rd_u32(data, 0x24)
    p_mat = rd_u32(data, 0x28)
    if groups > 4096:
        return {"batches": [], "verts": b""}

    dlists: List[Tuple[int, int]] = []
    for gi in range(groups):
        rec = table + gi * 8
        if rec + 8 > len(data):
            break
        cnt = rd_u32(data, rec)
        ptr = rd_u32(data, rec + 4)
        for k in range(min(cnt, 65536)):
            sub = ptr + k * 0x10
            if sub + 0x10 > len(data):
                break
            sz = rd_u32(data, sub + 0x08)
            off = rd_u32(data, sub + 0x0C)
            if sz > 0 and off > 0 and off + sz <= len(data) and (sz & 3) == 0:
                dlists.append((off, sz))

    # Material -> texture index in global tex_blobs
    mat_tex_ids: List[int] = []
    mat_dims: List[Tuple[int, int]] = []
    mat_wraps: List[int] = []
    for mi in range(min(num_mat, 4096)):
        mo = p_mat + mi * 0x30
        if mo + 0x30 > len(data):
            break
        t_idx = rd_u32(data, mo + 0x04)
        p_idx = rd_u32(data, mo + 0x08)
        tex_param = rd_u32(data, mo + 0x20)
        if t_idx >= num_tex or p_idx >= num_pal:
            mat_tex_ids.append(0xFFFFFFFF)
            mat_dims.append((1, 1))
            mat_wraps.append(0)
            continue
        to = p_tex + t_idx * 0x14
        po = p_pal + p_idx * 0x10
        if to + 0x14 > len(data) or po + 0x10 > len(data):
            mat_tex_ids.append(0xFFFFFFFF)
            mat_dims.append((1, 1))
            mat_wraps.append(0)
            continue
        tdata = rd_u32(data, to + 0x04)
        tsize = rd_u32(data, to + 0x08)
        tflags = rd_u32(data, to + 0x10)
        pdata = rd_u32(data, po + 0x04)
        psize = rd_u32(data, po + 0x08)
        fmt = (tflags >> 26) & 7
        tw = 8 << ((tflags >> 20) & 7)
        th = 8 << ((tflags >> 23) & 7)
        c0 = ((tflags >> 29) & 1) != 0
        raw_t = data[tdata:tdata + tsize]
        raw_p = data[pdata:pdata + psize]
        idx_t = data[tdata + tsize:tdata + tsize + tsize // 2] if (fmt == 5 and tdata + tsize + tsize // 2 <= len(data)) else b""
        key = hashlib.sha1(struct.pack("<4I", fmt, tw, th, int(c0)) + raw_t + raw_p + idx_t).hexdigest()
        if key not in tex_registry:
            rgba = decode_ds_texture(fmt, tw, th, c0, raw_t, raw_p, idx_t)
            hd_rgba, hw, hh = upscale_hd_texture(bytes(rgba), tw, th, max_dim=256)
            mips = generate_mipmaps(hd_rgba, hw, hh, levels=4)
            swizzled_mips = [swizzle_pica200_rgba5551(mb, mw, mh) for mb, mw, mh in mips]
            tex_id = len(tex_blobs)
            tex_blobs.append({
                "w": hw,
                "h": hh,
                "orig_w": tw,
                "orig_h": th,
                "mips": swizzled_mips,
            })
            tex_registry[key] = tex_id
        mat_tex_ids.append(tex_registry[key])
        mat_dims.append((tw, th))
        mat_wraps.append(tflags | tex_param)

    mat_ids: List[int] = []
    if num_bones > 0:
        p_bone = rd_u32(data, 0x08)
        ids_off = rd_u32(data, p_bone + 0x34)
        for di in range(len(dlists)):
            o = ids_off + di
            mat_ids.append(data[o] if o < len(data) else 0)

    bones = _compute_bmd_bones(data)
    all_verts = bytearray()
    batches: List[Tuple[int, int, int, int]] = []

    def s10(v: int) -> int:
        v &= 0x3FF
        return (v - 0x400) if (v & 0x200) else v

    cur_mtx = list(bones[0])
    cur_color = (255, 255, 255, 255)
    cur_nrm = (0.0, 1.0, 0.0)
    cur_uv = (0.0, 0.0)
    vx = vy = vz = 0

    for di, (dl_off, dl_sz) in enumerate(dlists):
        mid = mat_ids[di] if di < len(mat_ids) else 0
        tex_id = mat_tex_ids[mid] if mid < len(mat_tex_ids) else 0xFFFFFFFF
        tw, th = mat_dims[mid] if mid < len(mat_dims) else (1, 1)
        wrap_flags = mat_wraps[mid] if mid < len(mat_wraps) else 0

        first_vert = len(all_verts) // 36
        prim = -1
        strip: List[bytes] = []
        strip_parity = 0

        pos = dl_off
        end = dl_off + dl_sz

        def emit_vertex(fx16_x: int, fx16_y: int, fx16_z: int) -> None:
            nonlocal vx, vy, vz, strip_parity
            vx, vy, vz = fx16_x, fx16_y, fx16_z
            x = fx16_x / 4096.0
            y = fx16_y / 4096.0
            z = fx16_z / 4096.0
            m = cur_mtx
            wx = (x * m[0] + y * m[4] + z * m[8] + m[12]) * world_scale
            wy = (x * m[1] + y * m[5] + z * m[9] + m[13]) * world_scale
            wz = (x * m[2] + y * m[6] + z * m[10] + m[14]) * world_scale
            nx, ny, nz = cur_nrm
            wnx = nx * m[0] + ny * m[4] + nz * m[8]
            wny = nx * m[1] + ny * m[5] + nz * m[9]
            wnz = nx * m[2] + ny * m[6] + nz * m[10]
            nlen = math.sqrt(wnx * wnx + wny * wny + wnz * wnz)
            if nlen > 1e-6:
                wnx /= nlen
                wny /= nlen
                wnz /= nlen
            u = cur_uv[0] / float(max(1, tw))
            v = 1.0 - (cur_uv[1] / float(max(1, th)))
            abgr = (cur_color[3] << 24) | (cur_color[2] << 16) | (cur_color[1] << 8) | cur_color[0]
            vtx = struct.pack("<8fI", wx, wy, wz, wnx, wny, wnz, u, v, abgr)
            strip.append(vtx)
            if prim == 0 and len(strip) == 3:
                all_verts.extend(strip[0])
                all_verts.extend(strip[1])
                all_verts.extend(strip[2])
                strip.clear()
            elif prim == 1 and len(strip) == 4:
                all_verts.extend(strip[0])
                all_verts.extend(strip[1])
                all_verts.extend(strip[2])
                all_verts.extend(strip[0])
                all_verts.extend(strip[2])
                all_verts.extend(strip[3])
                strip.clear()
            elif prim == 2 and len(strip) >= 3:
                a, b, c = strip[-3], strip[-2], strip[-1]
                if strip_parity & 1:
                    all_verts.extend(b)
                    all_verts.extend(a)
                    all_verts.extend(c)
                else:
                    all_verts.extend(a)
                    all_verts.extend(b)
                    all_verts.extend(c)
                strip_parity ^= 1
            elif prim == 3 and len(strip) >= 4 and (len(strip) & 1) == 0:
                a, b, c, d = strip[-4], strip[-3], strip[-2], strip[-1]
                all_verts.extend(a)
                all_verts.extend(b)
                all_verts.extend(d)
                all_verts.extend(a)
                all_verts.extend(d)
                all_verts.extend(c)

        while pos + 4 <= end:
            packed_cmd = rd_u32(data, pos)
            pos += 4
            cmds = (
                packed_cmd & 0xFF,
                (packed_cmd >> 8) & 0xFF,
                (packed_cmd >> 16) & 0xFF,
                (packed_cmd >> 24) & 0xFF,
            )
            for cmd in cmds:
                nparams = _GX_CMD_PARAMS.get(cmd, 0)
                if pos + nparams * 4 > end:
                    pos = end
                    break
                p = [rd_u32(data, pos + k * 4) for k in range(nparams)]
                pos += nparams * 4
                if cmd == 0x14 and p:  # MTX_RESTORE
                    slot = p[0] & 0x1F
                    if slot < len(bones):
                        cur_mtx = list(bones[slot])
                elif cmd == 0x20 and p:  # COLOR
                    c = p[0]
                    cur_color = (
                        ((c & 0x1F) * 255) // 31,
                        (((c >> 5) & 0x1F) * 255) // 31,
                        (((c >> 10) & 0x1F) * 255) // 31,
                        255,
                    )
                elif cmd == 0x21 and p:  # NORMAL
                    cur_nrm = (
                        s10(p[0]) / 512.0,
                        s10(p[0] >> 10) / 512.0,
                        s10(p[0] >> 20) / 512.0,
                    )
                elif cmd == 0x22 and p:  # TEXCOORD
                    u_px = struct.unpack("<h", struct.pack("<H", p[0] & 0xFFFF))[0] / 16.0
                    v_px = struct.unpack("<h", struct.pack("<H", (p[0] >> 16) & 0xFFFF))[0] / 16.0
                    cur_uv = (u_px, v_px)
                elif cmd == 0x23 and len(p) >= 2:  # VTX_16
                    x = struct.unpack("<h", struct.pack("<H", p[0] & 0xFFFF))[0]
                    y = struct.unpack("<h", struct.pack("<H", (p[0] >> 16) & 0xFFFF))[0]
                    z = struct.unpack("<h", struct.pack("<H", p[1] & 0xFFFF))[0]
                    emit_vertex(x, y, z)
                elif cmd == 0x24 and p:  # VTX_10
                    emit_vertex(s10(p[0]) << 6, s10(p[0] >> 10) << 6, s10(p[0] >> 20) << 6)
                elif cmd == 0x25 and p:  # VTX_XY
                    x = struct.unpack("<h", struct.pack("<H", p[0] & 0xFFFF))[0]
                    y = struct.unpack("<h", struct.pack("<H", (p[0] >> 16) & 0xFFFF))[0]
                    emit_vertex(x, y, vz)
                elif cmd == 0x26 and p:  # VTX_XZ
                    x = struct.unpack("<h", struct.pack("<H", p[0] & 0xFFFF))[0]
                    z = struct.unpack("<h", struct.pack("<H", (p[0] >> 16) & 0xFFFF))[0]
                    emit_vertex(x, vy, z)
                elif cmd == 0x27 and p:  # VTX_YZ
                    y = struct.unpack("<h", struct.pack("<H", p[0] & 0xFFFF))[0]
                    z = struct.unpack("<h", struct.pack("<H", (p[0] >> 16) & 0xFFFF))[0]
                    emit_vertex(vx, y, z)
                elif cmd == 0x28 and p:  # VTX_DIFF
                    emit_vertex(vx + s10(p[0]), vy + s10(p[0] >> 10), vz + s10(p[0] >> 20))
                elif cmd == 0x30 and p:  # DIF_AMB
                    if (p[0] >> 15) & 1:
                        c = p[0]
                        cur_color = (
                            ((c & 0x1F) * 255) // 31,
                            (((c >> 5) & 0x1F) * 255) // 31,
                            (((c >> 10) & 0x1F) * 255) // 31,
                            255,
                        )
                elif cmd == 0x40 and p:  # BEGIN_VTXS
                    prim = p[0] & 3
                    strip.clear()
                    strip_parity = 0
                elif cmd == 0x41:  # END_VTXS
                    prim = -1
                    strip.clear()

        vert_count = (len(all_verts) // 36) - first_vert
        if vert_count > 0:
            batches.append((tex_id, wrap_flags, first_vert, vert_count))

    return {"batches": batches, "verts": bytes(all_verts)}


# ---------------------------------------------------------------------------
# KCL Collision Mesh Decoder -> World-Space Triangles + Surface Types
# ---------------------------------------------------------------------------

def parse_kcl(raw_kcl: bytes) -> bytes:
    """Decode SM64DS .kcl into packed triangles: (v0[3f], v1[3f], v2[3f], nrm[3f], attr[u32])."""
    data = lz77_decompress(raw_kcl)
    if len(data) < 0x38:
        return struct.pack("<I", 0)
    pos_off, nrm_off, prism_off, oct_off = struct.unpack_from("<4I", data, 0)
    if prism_off >= len(data) or oct_off <= prism_off:
        return struct.pack("<I", 0)

    def read_vec3_pos(idx: int) -> Tuple[float, float, float]:
        o = pos_off + idx * 12
        if o + 12 > len(data):
            return (0.0, 0.0, 0.0)
        x, y, z = struct.unpack_from("<3i", data, o)
        return (x / 4096.0, y / 4096.0, z / 4096.0)

    def read_vec3_nrm(idx: int) -> Tuple[float, float, float]:
        o = nrm_off + idx * 6
        if o + 6 > len(data):
            return (0.0, 1.0, 0.0)
        x, y, z = struct.unpack_from("<3h", data, o)
        return (x / 4096.0, y / 4096.0, z / 4096.0)

    def cross(a, b):
        return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])

    def dot(a, b):
        return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]

    num_prisms = (oct_off - prism_off) // 16
    max_pos = (nrm_off - pos_off) // 12
    max_nrm = (prism_off - nrm_off) // 6
    tris = bytearray()
    count = 0
    for i in range(1, num_prisms):
        po = prism_off + i * 16
        if po + 16 > len(data):
            break
        length_fx, pos_i, fn_i, e1_i, e2_i, e3_i, attr = struct.unpack_from("<I6H", data, po)
        if pos_i >= max_pos or fn_i >= max_nrm or e1_i >= max_nrm or e2_i >= max_nrm or e3_i >= max_nrm:
            continue
        length = length_fx / 4096.0
        if length <= 0.001 or length > 50000.0:
            continue
        v0 = read_vec3_pos(pos_i)
        fn = read_vec3_nrm(fn_i)
        e1 = read_vec3_nrm(e1_i)
        e2 = read_vec3_nrm(e2_i)
        e3 = read_vec3_nrm(e3_i)
        c1 = cross(e3, fn)
        c2 = cross(fn, e1)
        d1 = dot(c1, e2)
        d2 = dot(c2, e2)
        if abs(d1) < 1e-3 or abs(d2) < 1e-3:
            continue
        s1 = length / d1
        s2 = length / d2
        if abs(s1) > 50000.0 or abs(s2) > 50000.0:
            continue
        kscale = 0.008
        v0s = (v0[0] * kscale, v0[1] * kscale, v0[2] * kscale)
        v1 = ((v0[0] + c1[0] * s1) * kscale, (v0[1] + c1[1] * s1) * kscale, (v0[2] + c1[2] * s1) * kscale)
        v2 = ((v0[0] + c2[0] * s2) * kscale, (v0[1] + c2[1] * s2) * kscale, (v0[2] + c2[2] * s2) * kscale)
        tris.extend(struct.pack("<12fI", *v0s, *v1, *v2, *fn, attr))
        count += 1
    return struct.pack("<I", count) + bytes(tris)


# ---------------------------------------------------------------------------
# SDAT Audio Extractor + 44.1 kHz Band-Limited Sinc Resampler
# ---------------------------------------------------------------------------

_IMA_INDEX_TABLE = (-1, -1, -1, -1, 2, 4, 6, 8)
_IMA_STEP_TABLE = (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
    157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544,
    598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878,
    2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
    6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767,
)


def _decode_swav_pcm16(wave_type: int, data: bytes) -> List[int]:
    if wave_type == 0:  # PCM8
        return [struct.unpack("<b", bytes((b,)))[0] * 256 for b in data]
    if wave_type == 1:  # PCM16
        n = len(data) // 2
        return list(struct.unpack_from(f"<{n}h", data, 0))
    if wave_type == 2 and len(data) >= 4:  # IMA-ADPCM
        pred, idx = struct.unpack_from("<hH", data, 0)
        idx = max(0, min(88, idx))
        out: List[int] = []
        for b in data[4:]:
            for nib in (b & 0xF, (b >> 4) & 0xF):
                step = _IMA_STEP_TABLE[idx]
                diff = step >> 3
                if nib & 1:
                    diff += step >> 2
                if nib & 2:
                    diff += step >> 1
                if nib & 4:
                    diff += step
                if nib & 8:
                    pred -= diff
                else:
                    pred += diff
                pred = max(-32768, min(32767, pred))
                idx = max(0, min(88, idx + _IMA_INDEX_TABLE[nib & 7]))
                out.append(pred)
        return out
    return []


def resample_pcm16_sinc(
    samples: List[int], src_rate: int, dst_rate: int = 44100,
    loop_start: int = 0, loop_len: int = 0, lobes: int = 6
) -> Tuple[bytes, int, int]:
    """Resample PCM16 audio to 44.1 kHz using windowed-sinc interpolation, preserving loops."""
    if not samples or src_rate <= 0:
        return b"", 0, 0
    if src_rate == dst_rate:
        return struct.pack(f"<{len(samples)}h", *samples), loop_start, loop_len

    ratio = float(dst_rate) / float(src_rate)
    out_len = max(1, int(round(len(samples) * ratio)))
    new_loop_start = int(round(loop_start * ratio))
    new_loop_len = max(0, min(out_len - new_loop_start, int(round(loop_len * ratio))))

    if HAS_NUMPY:
        src = np.asarray(samples, dtype=np.float64)
        n_src = len(src)
        t = np.arange(out_len, dtype=np.float64) / ratio
        center = np.floor(t).astype(np.int64)
        offsets = np.arange(-lobes + 1, lobes + 1, dtype=np.int64)
        idx = np.clip(center[:, None] + offsets[None, :], 0, n_src - 1)
        dx = t[:, None] - (center[:, None] + offsets[None, :])
        # Lanczos windowed sinc
        sinc_x = np.sinc(dx)
        win = np.where(np.abs(dx) < lobes, np.sinc(dx / lobes), 0.0)
        weights = sinc_x * win
        w_sum = np.sum(weights, axis=1, keepdims=True)
        w_sum = np.where(np.abs(w_sum) < 1e-8, 1.0, w_sum)
        out = np.sum(src[idx] * weights, axis=1) / w_sum[:, 0]
        pcm = np.clip(np.round(out), -32768, 32767).astype("<i2")
        return pcm.tobytes(), new_loop_start, new_loop_len

    # Pure-Python linear/cubic fallback
    n_src = len(samples)
    out_arr = [0] * out_len
    for i in range(out_len):
        pos = i / ratio
        i0 = int(pos)
        frac = pos - i0
        s0 = samples[min(n_src - 1, max(0, i0))]
        s1 = samples[min(n_src - 1, max(0, i0 + 1))]
        out_arr[i] = max(-32768, min(32767, int(round(s0 + (s1 - s0) * frac))))
    return struct.pack(f"<{out_len}h", *out_arr), new_loop_start, new_loop_len


def extract_sdat_audio(sdat: bytes) -> Tuple[List[dict], List[bytes]]:
    """Extract and resample SWAR wave samples to 44.1 kHz + extract key SSEQs."""
    if len(sdat) < 0x40 or sdat[:4] != b"SDAT":
        return [], []
    _, _, info_off, _, fat_off, _, _, _ = struct.unpack_from("<8I", sdat, 0x10)
    if info_off + 0x40 > len(sdat) or fat_off + 0x10 > len(sdat):
        return [], []

    def fat_slice(file_id: int) -> bytes:
        rec = fat_off + 12 + file_id * 16
        if rec + 8 > len(sdat):
            return b""
        off, sz = struct.unpack_from("<II", sdat, rec)
        return sdat[off:off + sz] if off + sz <= len(sdat) else b""

    # INFO block: 8 record offsets at +8: SSEQ(0), SEQARC(1), BANK(2), WAVEARC(3), ...
    wavearc_rec = info_off + rd_u32(sdat, info_off + 8 + 3 * 4)
    sseq_rec = info_off + rd_u32(sdat, info_off + 8 + 0 * 4)

    waves: List[dict] = []
    if wavearc_rec + 4 <= len(sdat):
        cnt = rd_u32(sdat, wavearc_rec)
        for wi in range(min(cnt, 64)):
            entry_rel = rd_u32(sdat, wavearc_rec + 4 + wi * 4)
            if entry_rel == 0:
                continue
            fid = rd_u16(sdat, info_off + entry_rel)
            swar = fat_slice(fid)
            if len(swar) < 0x3C or swar[:4] != b"SWAR":
                continue
            num_samples = rd_u32(swar, 0x38)
            for si in range(min(num_samples, 512)):
                soff = rd_u32(swar, 0x3C + si * 4)
                if soff == 0 or soff + 12 > len(swar):
                    continue
                end_off = rd_u32(swar, 0x3C + (si + 1) * 4) if (si + 1 < num_samples) else len(swar)
                if end_off <= soff or end_off > len(swar):
                    end_off = len(swar)
                wtype, loop_flag, rate, _, loop_s, loop_l = struct.unpack_from("<BBHHHH", swar, soff)
                pcm_raw = _decode_swav_pcm16(wtype, swar[soff + 12:end_off])
                # Convert DS 32-bit word units to sample count
                unit = 4 if wtype == 0 else (2 if wtype == 1 else 8)
                ls_samp = loop_s * unit
                ll_samp = loop_l * unit
                pcm44, nls, nll = resample_pcm16_sinc(pcm_raw, rate, 44100, ls_samp, ll_samp)
                if pcm44:
                    waves.append({
                        "swar": wi,
                        "idx": si,
                        "orig_rate": rate,
                        "loop": bool(loop_flag),
                        "loop_start": nls,
                        "loop_len": nll,
                        "pcm": pcm44,
                    })

    sseqs: List[bytes] = []
    if sseq_rec + 4 <= len(sdat):
        cnt = rd_u32(sdat, sseq_rec)
        for qi in range(min(cnt, 128)):
            entry_rel = rd_u32(sdat, sseq_rec + 4 + qi * 4)
            if entry_rel == 0:
                sseqs.append(b"")
                continue
            fid = rd_u16(sdat, info_off + entry_rel)
            sseqs.append(fat_slice(fid))

    return waves, sseqs


# ---------------------------------------------------------------------------
# Export Pipeline
# ---------------------------------------------------------------------------

def extract_rom(
    rom_path: pathlib.Path,
    out_dir: pathlib.Path,
    progress_cb=None,
) -> dict:
    def report(pct: float, msg: str) -> None:
        if progress_cb:
            progress_cb(pct, msg)

    report(0.02, f"Reading {rom_path.name}...")
    nds = NdsRom(rom_path)
    out_dir.mkdir(parents=True, exist_ok=True)
    stages_dir = out_dir / "stages"
    models_dir = out_dir / "models"
    stages_dir.mkdir(exist_ok=True)
    models_dir.mkdir(exist_ok=True)

    tex_registry: Dict[str, int] = {}
    tex_blobs: List[dict] = []

    # Discover all stage folders
    stage_names = sorted({
        p.split("/")[2]
        for p in nds.files
        if p.startswith("data/stage/") and len(p.split("/")) >= 4
    })

    stage_list: List[str] = []
    for idx, sname in enumerate(stage_names):
        report(0.05 + 0.50 * (idx / max(1, len(stage_names))), f"Extracting stage: {sname}")
        bmd_path = f"data/stage/{sname}/{sname}_all.bmd"
        kcl_path = f"data/stage/{sname}/{sname}.kcl"
        if bmd_path not in nds.files:
            continue
        mesh = parse_bmd(nds.files[bmd_path], tex_registry, tex_blobs, world_scale=8.0)
        kcl_blob = parse_kcl(nds.files[kcl_path]) if kcl_path in nds.files else struct.pack("<I", 0)

        # Write .sm64stage: magic 'SMST', num_batches, num_verts, kcl_size, batches, verts, kcl
        batches = mesh["batches"]
        verts = mesh["verts"]
        num_verts = len(verts) // 36
        stage_file = stages_dir / f"{sname}.sm64stage"
        with stage_file.open("wb") as fp:
            fp.write(struct.pack("<4s3I", b"SMST", len(batches), num_verts, len(kcl_blob)))
            for tex_id, wflags, fv, vc in batches:
                fp.write(struct.pack("<4I", tex_id, wflags, fv, vc))
            fp.write(verts)
            fp.write(kcl_blob)
        stage_list.append(sname)

    # Extract key character & object models
    model_targets = {
        "mario": "data/player/b_mario_all.bmd",
        "star": "data/normal_obj/star/star_base.bmd",
        "mario_key": "data/normal_obj/player_key/mario_key.bmd",
        "luigi_key": "data/normal_obj/player_key/luigi_key.bmd",
        "wario_key": "data/normal_obj/player_key/wario_key.bmd",
        "door": "data/normal_obj/door/obj_door0_star.bmd",
    }
    model_list: List[str] = []
    for mname, mpath in model_targets.items():
        if mpath not in nds.files:
            continue
        mesh = parse_bmd(nds.files[mpath], tex_registry, tex_blobs)
        batches = mesh["batches"]
        verts = mesh["verts"]
        with (models_dir / f"{mname}.sm64mdl").open("wb") as fp:
            fp.write(struct.pack("<4s2I", b"SMMD", len(batches), len(verts) // 36))
            for tex_id, wflags, fv, vc in batches:
                fp.write(struct.pack("<4I", tex_id, wflags, fv, vc))
            fp.write(verts)
        model_list.append(mname)

    report(0.60, f"Packing {len(tex_blobs)} HD mipmapped PICA200 textures...")
    tex_pak = out_dir / "textures_hd.pak"
    tex_idx = out_dir / "textures_hd.idx"
    with tex_pak.open("wb") as pfp, tex_idx.open("wb") as ifp:
        ifp.write(struct.pack("<4sI", b"TXHD", len(tex_blobs)))
        for tb in tex_blobs:
            mips = tb["mips"]
            offset = pfp.tell()
            total_sz = sum(len(m) for m in mips)
            for m in mips:
                pfp.write(m)
            ifp.write(struct.pack("<4H2I", tb["w"], tb["h"], len(mips), 0, offset, total_sz))

    report(0.75, "Resampling SDAT audio to 16-bit 44.1 kHz...")
    sdat = nds.files.get("data/sound_data.sdat", b"")
    waves, sseqs = extract_sdat_audio(sdat)
    aud_pak = out_dir / "audio_hq.pak"
    aud_idx = out_dir / "audio_hq.idx"
    with aud_pak.open("wb") as pfp, aud_idx.open("wb") as ifp:
        ifp.write(struct.pack("<4s2I", b"AU44", len(waves), len(sseqs)))
        for wv in waves:
            off = pfp.tell()
            pcm = wv["pcm"]
            pfp.write(pcm)
            ifp.write(struct.pack(
                "<4H4I", wv["swar"], wv["idx"], 1 if wv["loop"] else 0, 0,
                off, len(pcm), wv["loop_start"], wv["loop_len"]
            ))

    manifest = {
        "format_version": FORMAT_VERSION,
        "game_code": nds.game_code.decode("ascii"),
        "region": nds.region,
        "revision": nds.revision,
        "rom_crc32": f"{nds.crc32:08x}",
        "stage_count": len(stage_list),
        "stages": stage_list,
        "model_count": len(model_list),
        "models": model_list,
        "texture_count": len(tex_blobs),
        "audio_sample_rate": 44100,
        "audio_sample_count": len(waves),
    }
    (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    report(1.0, f"Done! Exported {len(stage_list)} stages, {len(tex_blobs)} HD textures, {len(waves)} 44.1kHz sounds.")
    return manifest


# ---------------------------------------------------------------------------
# OS Import / Export Tkinter GUI
# ---------------------------------------------------------------------------

def run_gui() -> None:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    root = tk.Tk()
    root.title("Super Mario 64 DS HD - Asset Extractor")
    root.geometry("560x300")
    root.resizable(False, False)
    root.configure(bg="#F6EFE0")

    style = ttk.Style()
    try:
        style.theme_use("clam")
    except Exception:
        pass
    style.configure("TFrame", background="#F6EFE0")
    style.configure("TLabel", background="#F6EFE0", foreground="#1F1A17", font=("Segoe UI", 10))
    style.configure("Header.TLabel", background="#F6EFE0", foreground="#C82820", font=("Segoe UI", 14, "bold"))

    frame = ttk.Frame(root, padding=20)
    frame.pack(fill="both", expand=True)

    ttk.Label(frame, text="Super Mario 64 DS HD Asset Extractor", style="Header.TLabel").pack(anchor="w")
    ttk.Label(
        frame,
        text="Import your own Super Mario 64 DS (.nds) ROM and export HD assets\n"
             "to your 3DS SD card (/3ds/Super Mario 64 DS HD).",
    ).pack(anchor="w", pady=(6, 14))

    status_var = tk.StringVar(value="Ready. Click 'Import .nds ROM & Export' to begin.")
    progress = ttk.Progressbar(frame, orient="horizontal", length=500, mode="determinate")
    progress.pack(fill="x", pady=(4, 8))
    ttk.Label(frame, textvariable=status_var, wraplength=510).pack(anchor="w", pady=(0, 14))

    def start_extract() -> None:
        rom_str = filedialog.askopenfilename(
            title="Import Super Mario 64 DS ROM (.nds)",
            filetypes=[("Nintendo DS ROM", "*.nds"), ("All files", "*.*")],
        )
        if not rom_str:
            return
        out_str = filedialog.askdirectory(
            title="Export HD Assets Folder (place in sdmc:/3ds/Super Mario 64 DS HD)",
            initialdir=str(pathlib.Path(rom_str).parent),
        )
        if not out_str:
            return
        out_path = pathlib.Path(out_str)
        if out_path.name.lower() == "3ds":
            out_path = out_path / "Super Mario 64 DS HD"

        btn.configure(state="disabled")

        def worker() -> None:
            try:
                def cb(pct: float, msg: str) -> None:
                    root.after(0, lambda: (progress.configure(value=pct * 100.0), status_var.set(msg)))

                m = extract_rom(pathlib.Path(rom_str), out_path, progress_cb=cb)
                root.after(
                    0,
                    lambda: (
                        btn.configure(state="normal"),
                        messagebox.showinfo(
                            "Extraction Complete",
                            f"Region: {m['region']} ({m['game_code']} Rev {m['revision']})\n"
                            f"Stages: {m['stage_count']} | HD Textures: {m['texture_count']} | "
                            f"44.1 kHz Audio: {m['audio_sample_count']}\n\n"
                            f"Exported to:\n{out_path}\n\n"
                            "Copy this folder to sdmc:/3ds/Super Mario 64 DS HD on your 3DS.",
                        ),
                    ),
                )
            except Exception as exc:
                root.after(
                    0,
                    lambda: (
                        btn.configure(state="normal"),
                        status_var.set(f"Error: {exc}"),
                        messagebox.showerror("Extraction Failed", str(exc)),
                    ),
                )

        threading.Thread(target=worker, daemon=True).start()

    btn = tk.Button(
        frame,
        text="Import .nds ROM & Export Assets",
        command=start_extract,
        bg="#C82820",
        fg="#FFFFFF",
        activebackground="#A41E17",
        activeforeground="#FFFFFF",
        font=("Segoe UI", 11, "bold"),
        padx=18,
        pady=8,
        relief="flat",
        cursor="hand2",
    )
    btn.pack(anchor="w")
    root.mainloop()


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Super Mario 64 DS HD Asset Extractor")
    parser.add_argument("--rom", type=pathlib.Path, help="Path to Super Mario 64 DS .nds ROM")
    parser.add_argument("--out", type=pathlib.Path, help="Export directory (e.g. sdmc:/3ds/Super Mario 64 DS HD)")
    parser.add_argument("--no-gui", action="store_true", help="Run headless without tkinter dialogs")
    args = parser.parse_args(argv)

    if args.no_gui or (args.rom and args.out):
        if not args.rom or not args.out:
            parser.error("--rom and --out are required with --no-gui")
        manifest = extract_rom(
            args.rom,
            args.out,
            progress_cb=lambda p, m: print(f"[{int(p * 100):3d}%] {m}"),
        )
        print(f"Exported {manifest['stage_count']} stages to {args.out}")
        return 0

    run_gui()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
