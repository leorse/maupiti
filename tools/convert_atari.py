#!/usr/bin/env python3
"""Convertit les archives Atari extraites (extract_atari.py) en images PNG et en sons WAV.

Usage :
    python tools/convert_atari.py OUT_ATARI

OUT_ATARI : dossier produit par extract_atari.py (manifest.json, arcNN/)

Produit dans OUT_ATARI :
    images/arcNN/...png, images/index.json
    sounds/arc61_NNN.wav  sons numérisés (PCM 4 bits ; fréquence provisoire 8 kHz)
    rooms.json         lieux : archive et taille
"""
from __future__ import annotations

import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from maupiti.gfx import GfxError, decode_image, image_run, image_size, parse_palette, st_palette_to_rgb  # noqa: E402
from maupiti.png import write_indexed  # noqa: E402

GREY = [(i * 17, i * 17, i * 17) for i in range(16)]


def room_image_size(d: bytes) -> int:
    """Bloc de lieu (palettes A et B, puis grande image avec sa palette C) : taille de l'image, sinon 0."""
    if len(d) <= 100 or d[64] != 0:
        return 0
    try:
        n = image_size(d[64:])
        return n if 64 + n <= len(d) and decode_image(d[64:64 + n]).width >= 200 else 0
    except (GfxError, IndexError, ValueError):
        return 0


SOUND_ARCHIVES = (61,)       # 146 sons numérisés (l'archive 55 en est un sous-ensemble)
SOUND_RATE = 8000            # provisoire : à confirmer avec la routine de lecture (étape 7)


def write_wav_4bit(path: str, data: bytes, rate: int = SOUND_RATE) -> None:
    """Quartets non signés (poids fort d'abord) -> WAV 8 bits non signé."""
    pcm = bytearray()
    for b in data:
        pcm.append((b >> 4) * 17)
        pcm.append((b & 15) * 17)
    hdr = b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack(
        "<IHHIIHH", 16, 1, 1, rate, rate, 1, 8) + b"data" + struct.pack("<I", len(pcm))
    with open(path, "wb") as f:
        f.write(hdr + pcm)


class AtariConverter:
    def __init__(self, root: str):
        self.root = root
        self.manifest = json.load(open(os.path.join(root, "manifest.json"), encoding="utf-8"))
        self.index: dict[str, dict] = {}
        self.rooms: list[dict] = []

    def entry(self, arc: int, k: int) -> bytes | None:
        p = os.path.join(self.root, f"arc{arc:02d}", f"entry{k:03d}.bin")
        return open(p, "rb").read() if os.path.exists(p) else None

    def save(self, data: bytes, rel: str, name: str, palette, force=False) -> None:
        img = decode_image(data)
        own = img.palette if img.palette and any(img.palette[1:]) and not force else None
        words = own or palette
        pal = st_palette_to_rgb(words) if words else GREY
        tr = img.transparency if img.transparency < 16 else None
        d = os.path.join(self.root, "images", rel)
        os.makedirs(d, exist_ok=True)
        write_indexed(os.path.join(d, name + ".png"), img.width, img.height, img.pixels, pal, tr)
        self.index[f"{rel}/{name}.png"] = {"x": img.offset[0], "y": img.offset[1], "w": img.width,
                                           "h": img.height, "transparent": tr}

    def run(self) -> None:
        ctx = None
        for arc in self.manifest["archives"]:
            idx = arc["index"]
            entries = arc.get("entries", [])
            room_here = False
            for e in entries:
                if "file" not in e:
                    continue
                data = open(os.path.join(self.root, e["file"]), "rb").read()
                rel = f"arc{idx:02d}"
                if n := room_image_size(data):
                    img_data = data[64:64 + n]
                    im = decode_image(img_data)
                    ctx = parse_palette(data, 0)
                    for label, words in (("A", parse_palette(data, 0)), ("B", parse_palette(data, 32)),
                                         ("C", im.palette)):
                        self.save(img_data, rel, f"room_{label}", words, force=True)
                    self.rooms.append({"archive": idx, "size": [im.width, im.height]})
                    room_here = True
                elif run := image_run(data):
                    sub = f"{rel}/e{e['entry']:03d}"
                    for k, (off, n) in enumerate(run):
                        # sprites d'un lieu : affichés dans la palette du lieu
                        self.save(data[off:off + n], sub, f"{k:03d}", ctx, force=(e["entry"] == 1 and room_here))
        with open(os.path.join(self.root, "images", "index.json"), "w", encoding="utf-8") as f:
            json.dump(self.index, f, indent=1)
        self.sounds()
        with open(os.path.join(self.root, "rooms.json"), "w", encoding="utf-8") as f:
            json.dump(self.rooms, f, indent=1)
        print(f"{len(self.index)} images, {len(self.rooms)} lieux")

    def sounds(self) -> None:
        d = os.path.join(self.root, "sounds")
        os.makedirs(d, exist_ok=True)
        n = 0
        for arc in SOUND_ARCHIVES:
            for k in range(256):
                data = self.entry(arc, k)
                if data:
                    write_wav_4bit(os.path.join(d, f"arc{arc:02d}_{k:03d}.wav"), data)
                    n += 1
        print(f"{n} sons")


def main(argv):
    if len(argv) != 2:
        print(__doc__)
        return 2
    AtariConverter(argv[1]).run()
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
