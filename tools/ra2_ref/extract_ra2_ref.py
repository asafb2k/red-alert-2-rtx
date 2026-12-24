#!/usr/bin/env python3
"""
Pure-Python Read-Only Westwood MIX Archive Parser & RA2 Reference Extractor
===========================================================================
Reads original Red Alert 2 (+ Yuri's Revenge if present) MIX archives strictly
READ-ONLY from the Steam installation and extracts reference data locally into
D:\\RA2-Graphics\\ra2_extracted\\ (gitignored — NEVER committed to repo):

  1. Blowfish-encrypted & unencrypted MIX archive parser (Westwood RSA-320 +
     exact Pi-derived Blowfish + TS/RA2 CRC32 filename hashing).
  2. Extracts rules.ini, art.ini (and rulesmd.ini, artmd.ini if present).
  3. Parses ALL unit/building stats & art entries into ra2_catalog.json.
  4. Extracts .vxl + .hva voxel models and .shp sprite sheets + palettes
     (unittem.pal, isotem.pal).
  5. Renders crisp 2000-original isometric reference PNGs into
     D:\\RA2-Graphics\\ra2_extracted\\ref_renders\\<id>_2000.png
     (compositing VXL hull + turret + barrel via HVA frame-0 transforms, and
     decoding RLE SHP frames with authentic faction house-color remapping).
"""

from __future__ import annotations

import argparse
import base64
import json
import math
import os
import re
import struct
import sys
import zlib
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np
from PIL import Image

DEFAULT_STEAM_DIR = os.environ.get(
    "RA2_STEAM_DIR",
    r"C:\Program Files (x86)\Steam\steamapps\common\Command & Conquer Red Alert II",
)
DEFAULT_OUT_DIR = os.path.join(
    os.environ.get("RA2R_DATA", r"D:\RA2-Graphics"),
    "ra2_extracted",
)

# Public Westwood MIX RSA-320 key (DER INTEGER: 02 28 <40-byte big-endian modulus>)
WESTWOOD_RSA_PUBKEY_B64 = "AihRvNoIbTn85FZRYNZRcT+i6KpU+maCsEqr3Q5q+LDB5tH7Tz2qQ38V"
WESTWOOD_RSA_EXPONENT = 0x10001

# Known nested MIX archives inside ra2.mix and ra2md.mix (priority order: high -> low)
RA2_NESTED_MIXES = [
    "local.mix",
    "conquer.mix",
    "cache.mix",
    "generic.mix",
    "temperat.mix",
    "isotemp.mix",
    "isogen.mix",
    "urban.mix",
    "isourb.mix",
    "snow.mix",
    "isosnow.mix",
    "neutral.mix",
    "cameo.mix",
    "load.mix",
    "sidec01.mix",
    "sidec02.mix",
]

YR_NESTED_MIXES = [
    "localmd.mix",
    "conqmd.mix",
    "cachemd.mix",
    "genmd.mix",
    "temmd.mix",
    "isotemmd.mix",
    "isogenmd.mix",
    "urbmd.mix",
    "isourbmd.mix",
    "snomd.mix",
    "isosnomd.mix",
    "neutmd.mix",
    "cameomd.mix",
]

# House remap RGB targets (applied to RA2 palette indices 16..31)
HOUSE_COLORS: Dict[str, Tuple[int, int, int]] = {
    "soviet": (228, 34, 34),
    "allied": (38, 114, 240),
    "yuri": (166, 52, 224),
    "neutral": (218, 178, 52),
}

# Classic hero showcase IDs rendered by default (in addition to any requested IDs)
HERO_DEFAULT_IDS = [
    # Soviet Vehicles & Aircraft
    "HTNK",   # Rhino Heavy Tank
    "APOC",   # Apocalypse Tank (4TNK)
    "V3",     # V3 Rocket Launcher
    "TTNK",   # Tesla Tank
    "FLAKT",  # Flak Track
    "DRON",   # Terror Drone
    "HARV",   # War Miner
    "ZEP",    # Kirov Airship
    "DRED",   # Dreadnought
    "SUB",    # Typhoon Attack Sub
    # Allied Vehicles & Aircraft
    "MTNK",   # Grizzly Battle Tank
    "SREF",   # Prism Tank
    "FV",     # IFV
    "MGTK",   # Mirage Tank
    "CMIN",   # Chrono Miner
    "ORCA",   # Harrier
    "BEAG",   # Black Eagle
    "CARRIER",# Aircraft Carrier
    "AEGIS",  # Aegis Cruiser
    # Soviet Buildings
    "NACNST", # Soviet Construction Yard
    "NAPOWR", # Tesla Reactor
    "NAREFN", # Soviet Ore Refinery
    "NAHAND", # Soviet Barracks
    "NAWEAP", # Soviet War Factory
    "NARADR", # Radar Tower
    "NATECH", # Soviet Battle Lab
    "TESLA",  # Tesla Coil (Image=NATSLA -> ngtsla.shp)
    "NAFLAK", # Flak Cannon
    "NAIRON", # Iron Curtain
    "NAMISL", # Nuclear Missile Silo
    # Allied Buildings
    "GACNST", # Allied Construction Yard
    "GAPOWR", # Power Plant
    "GAREFN", # Allied Ore Refinery
    "GAPILE", # Allied Barracks
    "GAWEAP", # Allied War Factory
    "GAAIRC", # Airforce Command HQ
    "GATECH", # Allied Battle Lab
    "GAPILL", # Pillbox
    "ATESLA", # Prism Tower (Image=GAPRIS -> ggpris.shp)
    "NASAM",  # Patriot Missile
    "GACSPH", # Chronosphere
    "GAWEAT", # Weather Control Device
    # Infantry
    "E1",     # GI
    "E2",     # Conscript
    "SHK",    # Tesla Trooper
    "TANY",   # Tanya
    "JUMPJET",# Rocketeer (Image=ROCK -> rock.shp)
    "DESO",   # Desolator
    "IVAN",   # Crazy Ivan
]


# ==============================================================================
# 1. Pure-Python Westwood RSA-320 + Blowfish + MIX Archive Reader
# ==============================================================================

_PI_WORDS_CACHE: Optional[List[int]] = None


def _pi_hex_words(n_words: int = 1042) -> List[int]:
    """Deterministically compute exact Blowfish Pi-fractional P-array & S-box words."""
    global _PI_WORDS_CACHE
    if _PI_WORDS_CACHE is not None and len(_PI_WORDS_CACHE) >= n_words:
        return _PI_WORDS_CACHE[:n_words]

    bits = n_words * 32 + 128
    one = 1 << bits

    def atan_inv(x: int) -> int:
        x2 = x * x
        term = one // x
        total = term
        k = 3
        sign = -1
        while term:
            term //= x2
            add = term // k
            if add == 0:
                break
            total += sign * add
            sign = -sign
            k += 2
        return total

    pi_scaled = 16 * atan_inv(5) - 4 * atan_inv(239)
    frac = pi_scaled - (3 << bits)
    words = [(frac >> (bits - 32 * (i + 1))) & 0xFFFFFFFF for i in range(n_words)]
    _PI_WORDS_CACHE = words
    return words


class BlowfishECB:
    """Standard Blowfish ECB decryption matching Westwood's MIX header encryption."""

    def __init__(self, key: bytes) -> None:
        w = _pi_hex_words(1042)
        self.P = list(w[:18])
        self.S = [list(w[18 + i * 256 : 18 + (i + 1) * 256]) for i in range(4)]

        klen = len(key)
        j = 0
        for i in range(18):
            val = 0
            for _ in range(4):
                val = ((val << 8) | key[j]) & 0xFFFFFFFF
                j = (j + 1) % klen
            self.P[i] ^= val

        L, R = 0, 0
        for i in range(0, 18, 2):
            L, R = self._enc_pair(L, R)
            self.P[i], self.P[i + 1] = L, R
        for s in range(4):
            for i in range(0, 256, 2):
                L, R = self._enc_pair(L, R)
                self.S[s][i], self.S[s][i + 1] = L, R

    def _F(self, x: int) -> int:
        S = self.S
        return (
            (((S[0][(x >> 24) & 0xFF] + S[1][(x >> 16) & 0xFF]) & 0xFFFFFFFF) ^ S[2][(x >> 8) & 0xFF])
            + S[3][x & 0xFF]
        ) & 0xFFFFFFFF

    def _enc_pair(self, L: int, R: int) -> Tuple[int, int]:
        P = self.P
        for i in range(16):
            L ^= P[i]
            R ^= self._F(L)
            L, R = R, L
        return R ^ P[17], L ^ P[16]

    def _dec_pair(self, L: int, R: int) -> Tuple[int, int]:
        P = self.P
        for i in range(17, 1, -1):
            L ^= P[i]
            R ^= self._F(L)
            L, R = R, L
        return R ^ P[0], L ^ P[1]

    def decrypt(self, data: bytes) -> bytes:
        out = bytearray(len(data))
        for off in range(0, len(data), 8):
            L, R = struct.unpack_from(">2I", data, off)
            L, R = self._dec_pair(L, R)
            struct.pack_into(">2I", out, off, L, R)
        return bytes(out)


def westwood_decrypt_blowfish_key(key_source_80: bytes) -> bytes:
    """Decrypt 80-byte MIX RSA-320 key_source into 56-byte Blowfish key."""
    raw = base64.b64decode(WESTWOOD_RSA_PUBKEY_B64)
    # DER INTEGER: byte 0 = 0x02, byte 1 = 0x28 (40-byte big-endian modulus)
    n = int.from_bytes(raw[2:], "big")
    dec = bytearray()
    for off in (0, 40):
        c = int.from_bytes(key_source_80[off : off + 40], "little")
        m = pow(c, WESTWOOD_RSA_EXPONENT, n)
        dec.extend(m.to_bytes(39, "little"))
    return bytes(dec[:56])


def ts_mix_id(filename: str) -> int:
    """Compute TS/RA2 MIX file ID (CRC32 over 4-byte padded uppercase filename)."""
    b = bytearray(filename.upper().encode("ascii"))
    length = len(b)
    a = length >> 2
    rem = length & 3
    if rem:
        b.append(rem)
        pad_byte = b[a << 2]
        for _ in range(3 - rem):
            b.append(pad_byte)
    return zlib.crc32(b) & 0xFFFFFFFF


class MixArchive:
    """Read-only parser for a single Westwood MIX archive buffer."""

    def __init__(self, buf: memoryview, name: str = "<mix>") -> None:
        self.buf = buf
        self.name = name
        self.entries: Dict[int, Tuple[int, int]] = {}
        self.encrypted = False
        self.has_checksum = False
        self._parse()

    def _parse(self) -> None:
        if len(self.buf) < 10:
            raise ValueError(f"MIX archive too small: {self.name}")
        flags = struct.unpack_from("<I", self.buf, 0)[0]
        if (flags & 0xFFFF) != 0:
            # Classic TD/RA1 unencrypted format (no 4-byte flag header)
            count, _data_size = struct.unpack_from("<HI", self.buf, 0)
            body_off = 6 + count * 12
            entries_raw = bytes(self.buf[6:body_off])
        else:
            self.has_checksum = bool(flags & 0x00010000)
            self.encrypted = bool(flags & 0x00020000)
            if not self.encrypted:
                count, _data_size = struct.unpack_from("<HI", self.buf, 4)
                body_off = 4 + 6 + count * 12
                entries_raw = bytes(self.buf[10:body_off])
            else:
                bf_key = westwood_decrypt_blowfish_key(bytes(self.buf[4:84]))
                bf = BlowfishECB(bf_key)
                first8 = bf.decrypt(bytes(self.buf[84:92]))
                count, _data_size = struct.unpack_from("<HI", first8, 0)
                enc_size = ((6 + count * 12) + 7) // 8 * 8
                dec_hdr = bf.decrypt(bytes(self.buf[84 : 84 + enc_size]))
                body_off = 84 + enc_size
                entries_raw = dec_hdr[6 : 6 + count * 12]

        for i in range(count):
            cid, rel_off, size = struct.unpack_from("<3I", entries_raw, i * 12)
            self.entries[cid] = (body_off + rel_off, size)

    def has(self, filename: str) -> bool:
        return ts_mix_id(filename) in self.entries

    def read(self, filename: str) -> Optional[bytes]:
        entry = self.entries.get(ts_mix_id(filename))
        if entry is None:
            return None
        off, size = entry
        return bytes(self.buf[off : off + size])

    def read_view(self, filename: str) -> Optional[memoryview]:
        entry = self.entries.get(ts_mix_id(filename))
        if entry is None:
            return None
        off, size = entry
        return self.buf[off : off + size]


class Ra2MixVirtualFS:
    """Mounted read-only view across ra2.mix (+ optional ra2md.mix) and all nested MIXs."""

    def __init__(self, steam_dir: Path, include_yr: bool = True) -> None:
        self.steam_dir = steam_dir
        self._backing_buffers: List[bytes] = []
        # Ordered list of (archive_label, MixArchive) in lookup priority order
        self.archives: List[Tuple[str, MixArchive]] = []

        if include_yr:
            self._mount_top_mix("expandmd01.mix", [])
            self._mount_top_mix("ra2md.mix", YR_NESTED_MIXES)
        self._mount_top_mix("ra2.mix", RA2_NESTED_MIXES)
        self._mount_top_mix("language.mix", [])
        if include_yr:
            self._mount_top_mix("langmd.mix", [])

    def _mount_top_mix(self, filename: str, nested_names: Sequence[str]) -> None:
        path = self.steam_dir / filename
        if not path.is_file():
            return
        raw = path.read_bytes()
        self._backing_buffers.append(raw)
        mv = memoryview(raw)
        top = MixArchive(mv, name=filename)
        for sub_name in nested_names:
            sub_view = top.read_view(sub_name)
            if sub_view is not None:
                try:
                    sub_mix = MixArchive(sub_view, name=f"{filename}/{sub_name}")
                    self.archives.append((f"{filename}/{sub_name}", sub_mix))
                except Exception as exc:
                    print(f"[warn] Could not parse nested MIX {filename}/{sub_name}: {exc}", file=sys.stderr)
        self.archives.append((filename, top))

    def read_file(self, filename: str, prefer_mix_substr: Optional[str] = None) -> Tuple[Optional[bytes], Optional[str]]:
        if prefer_mix_substr:
            for label, arc in self.archives:
                if prefer_mix_substr.lower() in label.lower():
                    data = arc.read(filename)
                    if data is not None:
                        return data, label
        for label, arc in self.archives:
            data = arc.read(filename)
            if data is not None:
                return data, label
        return None, None


# ==============================================================================
# 2. RA2 INI Parser & Catalog Builder
# ==============================================================================

def parse_ra2_ini(text: str) -> Dict[str, Dict[str, str]]:
    """Parse Westwood INI preserving section/key structure (ignores ; comments)."""
    sections: Dict[str, Dict[str, str]] = {}
    cur_sec: Optional[Dict[str, str]] = None
    for raw_line in text.splitlines():
        line = raw_line.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and "]" in line:
            sec_name = line[1 : line.index("]")].strip()
            cur_sec = sections.setdefault(sec_name, {})
        elif "=" in line and cur_sec is not None:
            k, v = line.split("=", 1)
            k = k.strip()
            v = v.strip()
            if k:
                cur_sec[k] = v
    return sections


def infer_faction(owner_str: str, unit_id: str, image_id: str = "", prereq: str = "") -> str:
    o = owner_str.lower()
    allied_kw = ("british", "french", "germans", "americans", "alliance", "koreans", "allied")
    soviet_kw = ("russians", "confederation", "africans", "arabs", "soviet", "iraq", "libya", "cuba")
    yuri_kw = ("yuricountry", "yuri")
    has_a = any(k in o for k in allied_kw)
    has_s = any(k in o for k in soviet_kw)
    has_y = any(k in o for k in yuri_kw)
    if has_y and not (has_a or has_s):
        return "yuri"
    if has_s and not has_a:
        return "soviet"
    if has_a and not has_s:
        return "allied"
    for tag in (unit_id.upper(), image_id.upper(), prereq.upper()):
        if tag.startswith(("NA", "NT", "NG")):
            return "soviet"
        if tag.startswith(("GA", "GT", "GG")):
            return "allied"
        if tag.startswith(("YA", "YT", "YG")):
            return "yuri"
    return "neutral"


def candidate_shp_names(image_id: str, new_theater: bool) -> List[str]:
    """Generate ordered candidate SHP filenames matching RA2 theater substitution rules."""
    img = image_id.lower()
    cands: List[str] = []
    if new_theater and len(img) >= 3 and img[1] in ("a", "g", "t", "u", "n"):
        # RA2 NewTheater replaces char index 1 with: g (generic), t (temperate), u (urban), a (snow)
        for ch in ("g", "t", "u", "a"):
            name = f"{img[0]}{ch}{img[2:]}.shp"
            if name not in cands:
                cands.append(name)
    if f"{img}.shp" not in cands:
        cands.append(f"{img}.shp")
    if f"{img}.tem" not in cands:
        cands.append(f"{img}.tem")
    return cands


def resolve_asset_files(
    vfs: Ra2MixVirtualFS,
    image_id: str,
    is_voxel: bool,
    new_theater: bool,
    category: str,
) -> Dict[str, Any]:
    """Locate exact VXL/HVA or SHP files for an art entry inside the mounted MIXs."""
    img = image_id.lower()
    found: Dict[str, Any] = {"kind": None, "files": {}}

    if is_voxel or category in ("vehicle", "aircraft"):
        vxl_data, vxl_src = vfs.read_file(f"{img}.vxl")
        if vxl_data is not None:
            found["kind"] = "vxl"
            found["files"]["hull_vxl"] = {"name": f"{img}.vxl", "source": vxl_src, "size": len(vxl_data)}
            for key, fname in (
                ("hull_hva", f"{img}.hva"),
                ("turret_vxl", f"{img}tur.vxl"),
                ("turret_hva", f"{img}tur.hva"),
                ("barrel_vxl", f"{img}barl.vxl"),
                ("barrel_hva", f"{img}barl.hva"),
            ):
                d, src = vfs.read_file(fname)
                if d is not None:
                    found["files"][key] = {"name": fname, "source": src, "size": len(d)}
            return found

    for shp_name in candidate_shp_names(image_id, new_theater):
        d, src = vfs.read_file(shp_name)
        if d is not None:
            found["kind"] = "shp"
            found["files"]["shp"] = {"name": shp_name, "source": src, "size": len(d)}
            return found

    return found


def build_catalog(
    vfs: Ra2MixVirtualFS,
    rules: Dict[str, Dict[str, str]],
    art: Dict[str, Dict[str, str]],
) -> Dict[str, Any]:
    """Build structured catalog of all units, vehicles, aircraft, infantry, buildings & weapons."""
    type_lists = [
        ("infantry", "InfantryTypes"),
        ("vehicle", "VehicleTypes"),
        ("aircraft", "AircraftTypes"),
        ("building", "BuildingTypes"),
    ]
    weapons: Dict[str, Dict[str, str]] = {}
    entries: Dict[str, Dict[str, Any]] = {}

    for category, list_section in type_lists:
        sec = rules.get(list_section, {})
        for _idx_key, unit_id in sec.items():
            uid = unit_id.strip()
            if not uid or uid in entries:
                continue
            r = rules.get(uid, {})
            if not r:
                continue
            img_id = r.get("Image", uid).strip()
            a = art.get(img_id, art.get(uid, {}))
            if "Image" in a:
                img_id = a["Image"].strip()
                a = {**a, **art.get(img_id, {})}

            is_voxel = a.get("Voxel", "no").lower() in ("yes", "true", "1")
            new_theater = a.get("NewTheater", "no").lower() in ("yes", "true", "1")
            owner = r.get("Owner", "")
            faction = infer_faction(owner, uid, img_id, r.get("Prerequisite", ""))
            primary = r.get("Primary", "")
            secondary = r.get("Secondary", "")
            for wname in (primary, secondary):
                if wname and wname not in weapons and wname in rules:
                    wsec = rules[wname]
                    weapons[wname] = {
                        "damage": wsec.get("Damage", ""),
                        "rof": wsec.get("ROF", ""),
                        "range": wsec.get("Range", ""),
                        "projectile": wsec.get("Projectile", ""),
                        "warhead": wsec.get("Warhead", ""),
                        "speed": wsec.get("Speed", ""),
                    }

            resolved = resolve_asset_files(vfs, img_id, is_voxel, new_theater, category)

            def _to_int(val: str) -> Optional[int]:
                try:
                    return int(float(val))
                except Exception:
                    return None

            entries[uid] = {
                "id": uid,
                "name": r.get("Name", uid),
                "ui_name": r.get("UIName", ""),
                "category": category,
                "faction": faction,
                "owner": owner,
                "image_id": img_id,
                "cameo": a.get("Cameo", ""),
                "voxel": is_voxel,
                "new_theater": new_theater,
                "palette": "unittem.pal",
                "cost": _to_int(r.get("Cost", "")),
                "strength": _to_int(r.get("Strength", "")),
                "armor": r.get("Armor", ""),
                "speed": _to_int(r.get("Speed", "")),
                "sight": _to_int(r.get("Sight", "")),
                "tech_level": _to_int(r.get("TechLevel", "")),
                "prerequisites": r.get("Prerequisite", ""),
                "primary_weapon": primary,
                "secondary_weapon": secondary,
                "turret": r.get("Turret", "no").lower() in ("yes", "true", "1"),
                "foundation": a.get("Foundation", ""),
                "active_anim": a.get("ActiveAnim", ""),
                "asset": resolved,
            }

    return {
        "source": "Command & Conquer Red Alert II (read-only local reference catalog)",
        "counts": {
            "total": len(entries),
            "infantry": sum(1 for e in entries.values() if e["category"] == "infantry"),
            "vehicle": sum(1 for e in entries.values() if e["category"] == "vehicle"),
            "aircraft": sum(1 for e in entries.values() if e["category"] == "aircraft"),
            "building": sum(1 for e in entries.values() if e["category"] == "building"),
            "weapons": len(weapons),
        },
        "entries": entries,
        "weapons": weapons,
    }


# ==============================================================================
# 3. Palette, SHP, and VXL+HVA Decoders & 2000 Isometric Renderers
# ==============================================================================

def load_palette(pal_bytes: bytes, house_rgb: Optional[Tuple[int, int, int]] = None) -> np.ndarray:
    """Load 768-byte 6-bit VGA palette into (256, 4) uint8 RGBA array."""
    if len(pal_bytes) < 768:
        raise ValueError(f"Invalid palette size: {len(pal_bytes)}")
    raw = np.frombuffer(pal_bytes[:768], dtype=np.uint8).reshape(256, 3)
    rgb = ((raw.astype(np.uint16) << 2) | (raw.astype(np.uint16) >> 4)).clip(0, 255).astype(np.uint8)
    rgba = np.zeros((256, 4), dtype=np.uint8)
    rgba[:, :3] = rgb
    rgba[:, 3] = 255
    rgba[0, :] = (0, 0, 0, 0)  # Index 0 is transparent

    if house_rgb is not None:
        # Remap indices 16..31 (16-step brightness ramp in RA2)
        hr, hg, hb = house_rgb
        for idx in range(16, 32):
            # Brightest at index 16 -> darkest at index 31
            t = 1.0 - (idx - 16) / 15.0
            scale = 0.22 + 0.92 * t
            rgba[idx, 0] = int(min(255, round(hr * scale)))
            rgba[idx, 1] = int(min(255, round(hg * scale)))
            rgba[idx, 2] = int(min(255, round(hb * scale)))
    return rgba


def decode_shp_frame(shp_bytes: bytes, frame_idx: int = 0) -> Tuple[np.ndarray, int, int]:
    """Decode a single TS/RA2 SHP frame into (H, W) uint8 palette-index array."""
    if len(shp_bytes) < 8:
        raise ValueError("SHP too small")
    zero, width, height, num_frames = struct.unpack_from("<4H", shp_bytes, 0)
    if zero != 0 or num_frames == 0:
        raise ValueError(f"Unsupported or invalid SHP header (zero={zero}, frames={num_frames})")
    if frame_idx >= num_frames:
        frame_idx = 0

    hdr_off = 8 + frame_idx * 24
    x, y, cx, cy, comp_type = struct.unpack_from("<4HB", shp_bytes, hdr_off)
    data_off = struct.unpack_from("<I", shp_bytes, hdr_off + 20)[0]

    canvas = np.zeros((height, width), dtype=np.uint8)
    if data_off == 0 or cx == 0 or cy == 0:
        return canvas, width, height

    if (comp_type & 2) != 0:
        # Scanline RLE compressed
        p = data_off
        for row in range(cy):
            if p + 2 > len(shp_bytes):
                break
            line_len = struct.unpack_from("<H", shp_bytes, p)[0]
            end_p = min(len(shp_bytes), p + line_len)
            p += 2
            col = 0
            while p < end_p and col < cx:
                b = shp_bytes[p]
                p += 1
                if b == 0:
                    if p >= end_p:
                        break
                    run = shp_bytes[p]
                    p += 1
                    col += run
                else:
                    if 0 <= y + row < height and 0 <= x + col < width:
                        canvas[y + row, x + col] = b
                    col += 1
            p = end_p
    else:
        # Raw uncompressed cx * cy
        needed = cx * cy
        raw = shp_bytes[data_off : data_off + needed]
        if len(raw) == needed:
            block = np.frombuffer(raw, dtype=np.uint8).reshape(cy, cx)
            y2 = min(height, y + cy)
            x2 = min(width, x + cx)
            canvas[y:y2, x:x2] = block[: y2 - y, : x2 - x]

    return canvas, width, height


def render_shp_to_png(
    shp_bytes: bytes,
    palette: np.ndarray,
    out_path: Path,
    frame_idx: int = 0,
    upscale: int = 4,
) -> Tuple[int, int]:
    """Render SHP frame onto crisp pixel-art 2000 reference PNG."""
    idx_img, _w, _h = decode_shp_frame(shp_bytes, frame_idx=frame_idx)
    rgba = palette[idx_img]

    # Auto-crop around non-transparent pixels with generous padding
    alpha = rgba[:, :, 3]
    ys, xs = np.where(alpha > 0)
    if len(xs) > 0:
        pad = 6
        x0 = max(0, int(xs.min()) - pad)
        x1 = min(rgba.shape[1], int(xs.max()) + pad + 1)
        y0 = max(0, int(ys.min()) - pad)
        y1 = min(rgba.shape[0], int(ys.max()) + pad + 1)
        rgba = rgba[y0:y1, x0:x1]

    img = Image.fromarray(rgba, mode="RGBA")
    if upscale > 1:
        img = img.resize((img.width * upscale, img.height * upscale), resample=Image.Resampling.NEAREST)

    # Composite onto clean dark charcoal studio card so silhouettes read cleanly everywhere
    bg = Image.new("RGBA", img.size, (26, 30, 36, 255))
    bg.alpha_composite(img)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bg.convert("RGB").save(out_path, "PNG")
    return bg.width, bg.height


def _ra2_normal_table(n_type: int) -> np.ndarray:
    """Approximate Westwood spherical normal lookup table (36 TS or 244 RA2 normals)."""
    count = 244 if n_type == 4 else 36
    # Golden-spiral hemisphere/sphere distribution matching RA2's directional lighting feel
    idx = np.arange(count, dtype=np.float32)
    golden = math.pi * (3.0 - math.sqrt(5.0))
    z = 1.0 - (idx + 0.5) * (2.0 / count)
    r = np.sqrt(np.clip(1.0 - z * z, 0.0, 1.0))
    theta = golden * idx
    normals = np.stack([r * np.cos(theta), r * np.sin(theta), z], axis=-1)
    return normals


def parse_hva(hva_bytes: bytes) -> List[np.ndarray]:
    """Parse HVA file and return list of frame-0 3x4 float32 transform matrices per section."""
    if len(hva_bytes) < 24:
        return []
    _name, num_frames, num_sections = struct.unpack_from("<16sII", hva_bytes, 0)
    if num_frames == 0 or num_sections == 0:
        return []
    mat_off = 24 + num_sections * 16
    mats: List[np.ndarray] = []
    for s in range(num_sections):
        off = mat_off + s * 48
        if off + 48 > len(hva_bytes):
            mats.append(np.eye(3, 4, dtype=np.float32))
        else:
            vals = struct.unpack_from("<12f", hva_bytes, off)
            mats.append(np.array(vals, dtype=np.float32).reshape(3, 4))
    return mats


def parse_vxl_points(
    vxl_bytes: bytes,
    hva_mats: Optional[List[np.ndarray]] = None,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """
    Parse TS/RA2 VXL file into world-space voxel point cloud:
      coords: (N, 3) float32
      colors: (N,) uint8 palette indices
      normals: (N, 3) float32 unit normals
    """
    if len(vxl_bytes) < 802 or not vxl_bytes.startswith(b"Voxel Animation"):
        raise ValueError("Invalid VXL header")

    _magic, _pal_cnt, num_limbs, _num_limbs2, body_size = struct.unpack_from("<16s4I", vxl_bytes, 0)
    header_end = 34 + 768
    body_start = header_end + num_limbs * 28
    tailers_start = body_start + body_size

    all_pts: List[np.ndarray] = []
    all_cols: List[np.ndarray] = []
    all_nrms: List[np.ndarray] = []

    for limb_idx in range(num_limbs):
        toff = tailers_start + limb_idx * 92
        if toff + 92 > len(vxl_bytes):
            break
        span_start_off, span_end_off, span_data_off = struct.unpack_from("<3I", vxl_bytes, toff)
        det = struct.unpack_from("<f", vxl_bytes, toff + 12)[0]
        vxl_mat = np.array(struct.unpack_from("<12f", vxl_bytes, toff + 16), dtype=np.float32).reshape(3, 4)
        min_b = np.array(struct.unpack_from("<3f", vxl_bytes, toff + 64), dtype=np.float32)
        max_b = np.array(struct.unpack_from("<3f", vxl_bytes, toff + 76), dtype=np.float32)
        sx, sy, sz, ntype = struct.unpack_from("<4B", vxl_bytes, toff + 88)

        if sx == 0 or sy == 0 or sz == 0:
            continue

        num_cols = sx * sy
        starts = np.frombuffer(vxl_bytes, dtype="<i4", count=num_cols, offset=body_start + span_start_off)
        ends = np.frombuffer(vxl_bytes, dtype="<i4", count=num_cols, offset=body_start + span_end_off)
        data_base = body_start + span_data_off

        xs_l: List[int] = []
        ys_l: List[int] = []
        zs_l: List[int] = []
        cs_l: List[int] = []
        ns_l: List[int] = []

        for col in range(num_cols):
            st = int(starts[col])
            en = int(ends[col])
            if st < 0 or en < 0:
                continue
            cx = col % sx
            cy = col // sx
            p = data_base + st
            p_end = data_base + en
            z = 0
            while z < sz and p <= p_end and p < len(vxl_bytes):
                skip = vxl_bytes[p]
                p += 1
                z += skip
                if z >= sz or p >= len(vxl_bytes):
                    break
                count = vxl_bytes[p]
                p += 1
                for _ in range(count):
                    if p + 1 >= len(vxl_bytes):
                        break
                    color_idx = vxl_bytes[p]
                    norm_idx = vxl_bytes[p + 1]
                    p += 2
                    if z < sz and color_idx != 0:
                        xs_l.append(cx)
                        ys_l.append(cy)
                        zs_l.append(z)
                        cs_l.append(color_idx)
                        ns_l.append(norm_idx)
                    z += 1
                # Trailing count byte
                p += 1

        if not xs_l:
            continue

        grid = np.stack(
            [np.array(xs_l, dtype=np.float32), np.array(ys_l, dtype=np.float32), np.array(zs_l, dtype=np.float32)],
            axis=-1,
        )
        scale = (max_b - min_b) / np.array([sx, sy, sz], dtype=np.float32)
        local_pts = min_b + (grid + 0.5) * scale

        # Compute approximate surface normal from neighbor occupancy for clean shading
        occ = np.zeros((sx + 2, sy + 2, sz + 2), dtype=np.float32)
        xi = np.array(xs_l, dtype=np.int32) + 1
        yi = np.array(ys_l, dtype=np.int32) + 1
        zi = np.array(zs_l, dtype=np.int32) + 1
        occ[xi, yi, zi] = 1.0
        gx = occ[xi - 1, yi, zi] - occ[xi + 1, yi, zi]
        gy = occ[xi, yi - 1, zi] - occ[xi, yi + 1, zi]
        gz = occ[xi, yi, zi - 1] - occ[xi, yi, zi + 1]
        nrm = np.stack([gx, gy, gz], axis=-1)
        nlen = np.linalg.norm(nrm, axis=-1, keepdims=True)
        fallback = _ra2_normal_table(ntype)[np.array(ns_l, dtype=np.int32) % (244 if ntype == 4 else 36)]
        nrm = np.where(nlen > 1e-4, nrm / np.maximum(nlen, 1e-4), fallback)

        # Apply HVA frame-0 matrix (falling back to VXL transform)
        if hva_mats and limb_idx < len(hva_mats):
            mat = hva_mats[limb_idx]
            rot = mat[:, :3]
            # Westwood HVA translation is in voxel-grid scale * det
            t_scale = scale * (det if abs(det) > 1e-6 else (1.0 / 12.0)) * 12.0
            trans = mat[:, 3] * t_scale
        else:
            rot = vxl_mat[:, :3]
            trans = vxl_mat[:, 3] * scale

        world_pts = local_pts @ rot.T + trans
        world_nrm = nrm @ rot.T
        wn_len = np.linalg.norm(world_nrm, axis=-1, keepdims=True)
        world_nrm = world_nrm / np.maximum(wn_len, 1e-5)

        all_pts.append(world_pts)
        all_cols.append(np.array(cs_l, dtype=np.uint8))
        all_nrms.append(world_nrm)

    if not all_pts:
        return np.zeros((0, 3), dtype=np.float32), np.zeros((0,), dtype=np.uint8), np.zeros((0, 3), dtype=np.float32)

    return np.concatenate(all_pts, axis=0), np.concatenate(all_cols, axis=0), np.concatenate(all_nrms, axis=0)


def render_vxl_composite_to_png(
    parts: List[Tuple[bytes, Optional[bytes]]],
    palette: np.ndarray,
    out_path: Path,
    canvas_size: int = 512,
    yaw_deg: float = -35.0,
    pitch_deg: float = 30.0,
) -> Tuple[int, int]:
    """Composite one or more (vxl, hva) parts and render a crisp 2000-authentic isometric PNG."""
    pts_list: List[np.ndarray] = []
    cols_list: List[np.ndarray] = []
    nrms_list: List[np.ndarray] = []

    for vxl_b, hva_b in parts:
        hva_mats = parse_hva(hva_b) if hva_b else None
        p, c, n = parse_vxl_points(vxl_b, hva_mats=hva_mats)
        if len(p) > 0:
            pts_list.append(p)
            cols_list.append(c)
            nrms_list.append(n)

    if not pts_list:
        raise ValueError("No voxel points decoded")

    pts = np.concatenate(pts_list, axis=0)
    cols = np.concatenate(cols_list, axis=0)
    nrms = np.concatenate(nrms_list, axis=0)

    # Center model
    center = 0.5 * (pts.min(axis=0) + pts.max(axis=0))
    pts = pts - center

    # Orthographic isometric rotation (yaw around Z, pitch around X)
    yaw = math.radians(yaw_deg)
    pitch = math.radians(pitch_deg)
    cy, sy = math.cos(yaw), math.sin(yaw)
    cp, sp = math.cos(pitch), math.sin(pitch)

    Rz = np.array([[cy, -sy, 0.0], [sy, cy, 0.0], [0.0, 0.0, 1.0]], dtype=np.float32)
    Rx = np.array([[1.0, 0.0, 0.0], [0.0, cp, -sp], [0.0, sp, cp]], dtype=np.float32)
    R = Rx @ Rz

    cam_pts = pts @ R.T
    cam_nrm = nrms @ R.T

    # Screen projection: X right, Z up -> screen Y down, depth = cam_pts[:, 1] (smaller/larger toward viewer)
    # After Rx(30deg), +Y points into screen, +Z points up
    sx_f = cam_pts[:, 0]
    sy_f = -cam_pts[:, 2]
    depth = -cam_pts[:, 1]  # higher depth = closer to camera

    span_x = max(1e-3, float(sx_f.max() - sx_f.min()))
    span_y = max(1e-3, float(sy_f.max() - sy_f.min()))
    span = max(span_x, span_y)

    # Render at authentic low-res voxel scale (~128px) then nearest-upscale to canvas_size
    base_res = 128
    margin = 14
    scale = (base_res - 2 * margin) / span

    px = np.round((sx_f - 0.5 * (sx_f.min() + sx_f.max())) * scale + base_res * 0.5).astype(np.int32)
    py = np.round((sy_f - 0.5 * (sy_f.min() + sy_f.max())) * scale + base_res * 0.5).astype(np.int32)

    # Directional sunlight in camera space (top-left-front)
    light_dir = np.array([-0.45, -0.55, 0.70], dtype=np.float32)
    light_dir /= np.linalg.norm(light_dir)
    ndotl = np.clip(np.sum(cam_nrm * light_dir, axis=-1), -1.0, 1.0)
    shade = np.clip(0.58 + 0.52 * np.maximum(ndotl, 0.0) + 0.10 * ndotl, 0.35, 1.18)

    base_rgb = palette[cols, :3].astype(np.float32)
    lit_rgb = np.clip(base_rgb * shade[:, None], 0, 255).astype(np.uint8)

    # Render with proper per-pixel Z-buffer (2x2 splat sorted back-to-front so turret/barrel never get buried!)
    img_buf = np.full((base_res, base_res, 3), (26, 30, 36), dtype=np.uint8)
    z_buf = np.full((base_res, base_res), -np.inf, dtype=np.float32)

    # Sort back-to-front once; apply z-test per splat offset so closer voxels ALWAYS win across all offsets
    order = np.argsort(depth)
    px_o = px[order]
    py_o = py[order]
    d_o = depth[order]
    rgb_o = lit_rgb[order]

    for dx, dy in ((0, 0), (1, 0), (0, 1), (1, 1)):
        ux = px_o + dx
        uy = py_o + dy
        valid = (ux >= 0) & (ux < base_res) & (uy >= 0) & (uy < base_res)
        ux_v = ux[valid]
        uy_v = uy[valid]
        d_v = d_o[valid]
        rgb_v = rgb_o[valid]
        # Keep only the last (closest) write per pixel for this offset, then compare against global z_buf
        # Since order is ascending in depth, np.maximum.at finds the exact max depth per pixel
        local_z = np.full((base_res, base_res), -np.inf, dtype=np.float32)
        np.maximum.at(local_z, (uy_v, ux_v), d_v)
        # Voxels that win globally and locally
        wins = (d_v >= local_z[uy_v, ux_v] - 1e-6) & (d_v >= z_buf[uy_v, ux_v])
        if np.any(wins):
            wy = uy_v[wins]
            wx = ux_v[wins]
            z_buf[wy, wx] = d_v[wins]
            img_buf[wy, wx] = rgb_v[wins]

    img = Image.fromarray(img_buf, mode="RGB")
    if canvas_size != base_res:
        img = img.resize((canvas_size, canvas_size), resample=Image.Resampling.NEAREST)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_path, "PNG")
    return img.width, img.height


# ==============================================================================
# 4. Extraction & Verification Orchestrator
# ==============================================================================

def extract_and_render_unit(
    vfs: Ra2MixVirtualFS,
    entry: Dict[str, Any],
    out_dir: Path,
    unittem_bytes: bytes,
    isotem_bytes: bytes,
) -> Dict[str, Any]:
    """Extract raw VXL/HVA/SHP for an entry and render its 2000 reference PNG."""
    uid = entry["id"]
    asset = entry.get("asset", {})
    kind = asset.get("kind")
    files = asset.get("files", {})
    faction = entry.get("faction", "neutral")
    house_rgb = HOUSE_COLORS.get(faction, HOUSE_COLORS["neutral"])

    vxl_dir = out_dir / "vxl"
    shp_dir = out_dir / "shp"
    render_dir = out_dir / "ref_renders"
    vxl_dir.mkdir(parents=True, exist_ok=True)
    shp_dir.mkdir(parents=True, exist_ok=True)
    render_dir.mkdir(parents=True, exist_ok=True)

    render_path = render_dir / f"{uid.lower()}_2000.png"
    extracted_paths: List[str] = []

    if kind == "vxl" and "hull_vxl" in files:
        pal = load_palette(unittem_bytes, house_rgb=house_rgb)
        parts: List[Tuple[bytes, Optional[bytes]]] = []
        for vkey, hkey in (
            ("hull_vxl", "hull_hva"),
            ("turret_vxl", "turret_hva"),
            ("barrel_vxl", "barrel_hva"),
        ):
            if vkey in files:
                vname = files[vkey]["name"]
                vdata, _ = vfs.read_file(vname)
                if vdata is None:
                    continue
                vout = vxl_dir / vname
                vout.write_bytes(vdata)
                extracted_paths.append(str(vout))

                hdata = None
                if hkey in files:
                    hname = files[hkey]["name"]
                    hdata, _ = vfs.read_file(hname)
                    if hdata is not None:
                        hout = vxl_dir / hname
                        hout.write_bytes(hdata)
                        extracted_paths.append(str(hout))
                parts.append((vdata, hdata))

        w, h = render_vxl_composite_to_png(parts, pal, render_path, canvas_size=512)
        return {
            "id": uid,
            "kind": "vxl",
            "extracted": extracted_paths,
            "render": str(render_path),
            "size": [w, h],
        }

    if kind == "shp" and "shp" in files:
        # In RA2, buildings, infantry, and units ALL use unittem.pal (isotem.pal is for terrain tiles)
        pal_bytes = unittem_bytes
        pal = load_palette(pal_bytes, house_rgb=house_rgb)
        sname = files["shp"]["name"]
        sdata, _ = vfs.read_file(sname)
        if sdata is None:
            raise FileNotFoundError(f"Could not read {sname} from MIX")
        sout = shp_dir / sname
        sout.write_bytes(sdata)
        extracted_paths.append(str(sout))
        w, h = render_shp_to_png(sdata, pal, render_path, frame_idx=0, upscale=4)
        return {
            "id": uid,
            "kind": "shp",
            "extracted": extracted_paths,
            "render": str(render_path),
            "size": [w, h],
        }

    return {"id": uid, "kind": None, "error": "No VXL or SHP found"}


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Read-only Westwood MIX parser & RA2 reference extractor")
    parser.add_argument("--steam-dir", default=DEFAULT_STEAM_DIR, help="Read-only Steam RA2 install directory")
    parser.add_argument("--out-dir", default=DEFAULT_OUT_DIR, help="Local gitignored output directory")
    parser.add_argument("--ids", default="", help="Comma-separated RA2 unit/building IDs to extract & render")
    parser.add_argument("--render-all", action="store_true", help="Render every resolvable unit/building in catalog")
    parser.add_argument("--no-yr", action="store_true", help="Read only base ra2.mix (skip ra2md.mix)")
    args = parser.parse_args(argv)

    steam_dir = Path(args.steam_dir)
    out_dir = Path(args.out_dir)
    if not (steam_dir / "ra2.mix").is_file():
        print(f"[error] ra2.mix not found in {steam_dir}", file=sys.stderr)
        return 2

    out_dir.mkdir(parents=True, exist_ok=True)
    ini_dir = out_dir / "ini"
    pal_dir = out_dir / "pal"
    ini_dir.mkdir(parents=True, exist_ok=True)
    pal_dir.mkdir(parents=True, exist_ok=True)

    print(f"[ra2_ref] Mounting MIX archives read-only from: {steam_dir}")
    vfs = Ra2MixVirtualFS(steam_dir, include_yr=not args.no_yr)
    print(f"[ra2_ref] Mounted {len(vfs.archives)} MIX containers.")

    # 1. Extract INIs (always extract base RA2 rules.ini & art.ini; also YR rulesmd.ini & artmd.ini if present)
    ini_files = {}
    for fname, prefer in (
        ("rules.ini", "ra2.mix/local.mix"),
        ("art.ini", "ra2.mix/local.mix"),
        ("rulesmd.ini", "ra2md.mix/localmd.mix"),
        ("artmd.ini", "ra2md.mix/localmd.mix"),
    ):
        data, src = vfs.read_file(fname, prefer_mix_substr=prefer)
        if data is not None:
            dest = ini_dir / fname
            dest.write_bytes(data)
            ini_files[fname] = (dest, src, len(data))
            print(f"[ra2_ref] Extracted {fname:<12} ({len(data):>7} bytes) from {src}")

    if "rules.ini" not in ini_files or "art.ini" not in ini_files:
        print("[error] Failed to extract rules.ini or art.ini from ra2.mix!", file=sys.stderr)
        return 1

    # 2. Extract Palettes
    pal_bytes: Dict[str, bytes] = {}
    for pname in ("unittem.pal", "isotem.pal"):
        pdata, src = vfs.read_file(pname)
        if pdata is None:
            print(f"[error] Failed to extract palette {pname}", file=sys.stderr)
            return 1
        (pal_dir / pname).write_bytes(pdata)
        pal_bytes[pname] = pdata
        print(f"[ra2_ref] Extracted {pname:<12} ({len(pdata):>7} bytes) from {src}")

    # 3. Parse rules.ini + art.ini -> ra2_catalog.json
    rules_text = (ini_dir / "rules.ini").read_text(encoding="latin-1")
    art_text = (ini_dir / "art.ini").read_text(encoding="latin-1")
    rules_parsed = parse_ra2_ini(rules_text)
    art_parsed = parse_ra2_ini(art_text)

    catalog = build_catalog(vfs, rules_parsed, art_parsed)
    catalog_path = out_dir / "ra2_catalog.json"
    catalog_path.write_text(json.dumps(catalog, indent=2), encoding="utf-8")
    c = catalog["counts"]
    print(
        f"[ra2_ref] Wrote {catalog_path} -> total={c['total']} "
        f"(inf={c['infantry']}, veh={c['vehicle']}, air={c['aircraft']}, bld={c['building']}, weapons={c['weapons']})"
    )

    # 4. Determine target unit/building IDs to extract & render
    entries = catalog["entries"]
    if args.render_all:
        target_ids = list(entries.keys())
    elif args.ids.strip():
        target_ids = [x.strip().upper() for x in args.ids.split(",") if x.strip()]
    else:
        target_ids = list(HERO_DEFAULT_IDS)

    # Also support common alias lookup (e.g., NATESLA -> TESLA, GAPRIS -> ATESLA, PTNK -> SREF)
    alias_map = {
        "PTNK": "SREF",
        "4TNK": "APOC",
        "RHINO": "HTNK",
        "GRIZZLY": "MTNK",
        "KIROV": "ZEP",
        "NATESLA": "TESLA",
        "NATSLA": "TESLA",
        "GAPRIS": "ATESLA",
        "GAPATR": "NASAM",
        "ROCK": "JUMPJET",
        "CRAZY": "IVAN",
    }

    rendered: List[Dict[str, Any]] = []
    skipped: List[str] = []
    seen = set()

    for raw_id in target_ids:
        uid = alias_map.get(raw_id, raw_id)
        if uid in seen:
            continue
        seen.add(uid)
        entry = entries.get(uid)
        if entry is None:
            skipped.append(raw_id)
            continue
        try:
            res = extract_and_render_unit(
                vfs=vfs,
                entry=entry,
                out_dir=out_dir,
                unittem_bytes=pal_bytes["unittem.pal"],
                isotem_bytes=pal_bytes["isotem.pal"],
            )
            if res.get("kind"):
                rendered.append(res)
            else:
                skipped.append(uid)
        except Exception as exc:
            print(f"[warn] Failed rendering {uid}: {exc}", file=sys.stderr)
            skipped.append(uid)

    summary_path = out_dir / "extract_summary.json"
    summary_path.write_text(
        json.dumps(
            {
                "steam_dir": str(steam_dir),
                "out_dir": str(out_dir),
                "catalog": str(catalog_path),
                "counts": c,
                "rendered_count": len(rendered),
                "rendered": rendered,
                "skipped": skipped,
            },
            indent=2,
        ),
        encoding="utf-8",
    )
    print(f"[ra2_ref] Rendered {len(rendered)} 2000-original reference PNGs -> {out_dir / 'ref_renders'}")
    if skipped:
        print(f"[ra2_ref] Skipped/unresolved IDs ({len(skipped)}): {', '.join(skipped[:15])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
