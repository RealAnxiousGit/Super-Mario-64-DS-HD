#!/usr/bin/env python3
"""Unit and integration tests for extract_nds_rom.py."""

import json
import pathlib
import struct
import tempfile
import unittest

import extract_nds_rom as ex

ROOT = pathlib.Path(__file__).resolve().parent.parent
TEST_OUT = ROOT / ".tools" / "test_sdmc" / "3ds" / "Super Mario 64 DS HD"


class TestExtractor(unittest.TestCase):
    def test_invalid_rom_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            bad = pathlib.Path(td) / "not_sm64.nds"
            bad.write_bytes(b"BAD!" + b"\x00" * 0x200)
            with self.assertRaises(ValueError):
                ex.NdsRom(bad)

    def test_upscale_and_swizzle_dimensions(self):
        # 16x16 checkerboard RGBA8888 -> upscales 4x to 64x64, mip0 = 64*64*2 bytes
        raw = bytearray(16 * 16 * 4)
        for y in range(16):
            for x in range(16):
                v = 255 if ((x + y) & 1) else 0
                o = (y * 16 + x) * 4
                raw[o:o + 4] = bytes((v, 40, 20, 255))
        hd, hw, hh = ex.upscale_hd_texture(bytes(raw), 16, 16, max_dim=256)
        self.assertEqual((hw, hh), (64, 64))
        mips = ex.generate_mipmaps(hd, hw, hh, levels=4)
        self.assertEqual([ (m[1], m[2]) for m in mips ], [(64, 64), (32, 32), (16, 16), (8, 8)])
        sw = ex.swizzle_pica200_rgba5551(mips[0][0], 64, 64)
        self.assertEqual(len(sw), 64 * 64 * 2)

    def test_sinc_resample_preserves_rate_and_loop(self):
        # 16384 Hz sine wave, 16384 samples (1.0s), loop [4096, 8192)
        import math
        src = [int(16000 * math.sin(2.0 * math.pi * 440.0 * i / 16384.0)) for i in range(16384)]
        pcm, ls, ll = ex.resample_pcm16_sinc(src, 16384, 44100, loop_start=4096, loop_len=8192)
        self.assertEqual(len(pcm) // 2, 44100)
        self.assertAlmostEqual(ls / 44100.0, 0.25, delta=0.002)
        self.assertAlmostEqual(ll / 44100.0, 0.50, delta=0.002)

    def test_extracted_usa_rev1_bundle(self):
        manifest_path = TEST_OUT / "manifest.json"
        if not manifest_path.exists():
            self.skipTest("Run extract_nds_rom.py first to populate .tools/test_sdmc")
        m = json.loads(manifest_path.read_text(encoding="utf-8"))
        self.assertEqual(m["game_code"], "ASME")
        self.assertEqual(m["region"], "USA")
        self.assertEqual(m["revision"], 1)
        self.assertGreaterEqual(m["stage_count"], 40)
        self.assertGreater(m["texture_count"], 500)
        self.assertGreater(m["audio_sample_count"], 50)
        self.assertEqual(m["audio_sample_rate"], 44100)
        # Verify main_castle & bombhei_map have valid vertices and KCL collision triangles
        for st in ("main_castle", "bombhei_map"):
            data = (TEST_OUT / "stages" / f"{st}.sm64stage").read_bytes()
            magic, n_batches, n_verts, kcl_sz = struct.unpack_from("<4s3I", data, 0)
            self.assertEqual(magic, b"SMST")
            self.assertGreater(n_batches, 0)
            self.assertGreater(n_verts, 100)
            self.assertGreater(kcl_sz, 64)


if __name__ == "__main__":
    unittest.main()
