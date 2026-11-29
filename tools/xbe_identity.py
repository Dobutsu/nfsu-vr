#!/usr/bin/env python3
"""Identify the supported NFSU1 NTSC-U executable by its code, not by its file hash.

Every XBE section header stores a SHA-1 of the section (Microsoft-signed with the
header). HDD-ready copies of the game change certificate fields (region, allowed
media) and leave those digests alone, so the file SHA-256 changes while the code
the address map depends on does not. An executable is accepted when every section
matches the retail layout and its stored and actual digests equal the retail ones.

One known HDD patch also flips the jge after the DVD authentication call
(0x1656A7, 7D -> EB). restore() undoes it; the .text digest proves the result.

    python3 tools/xbe_identity.py <default.xbe>                  # report
    python3 tools/xbe_identity.py <default.xbe> --restore <out>  # undo the DVD-check patch
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

REFERENCE_SHA256 = "f4b3dc578fa38abb59961c0c1c692f28514b2ca8bfbd43854c726a1636b34b22"

# name, virtual address, raw offset, raw size, signed SHA-1 of (u32 size || data)
REFERENCE_SECTIONS = (
    (".text", 0x00011000, 0x001000, 0x1BC55C, "1acc7ee644625186136901b99a5d7abdcfd4970b"),
    ("D3D", 0x001CD560, 0x1BE000, 0x0103C8, "02176124699ec4020d83c37eca9998551f9deaae"),
    ("XGRPH", 0x001E1200, 0x1CF000, 0x001670, "266e9a64439fbddc2316b3b061a6329ad03c844c"),
    ("DSOUND", 0x001E2880, 0x1D1000, 0x008FD4, "82711055c8a00cf8a6f68c81459ded673f49d956"),
    ("XPP", 0x001EBAC0, 0x1DA000, 0x007E84, "100206059d4aeb32802cf51ea43d98f1135f08a1"),
    (".rdata", 0x001F3960, 0x1E2000, 0x023FD0, "a6ce6de49dddca68bd052b9bafe92355c25897b3"),
    (".data", 0x00217940, 0x206000, 0x04931C, "1ae953d1fbb2f4de89fc13fc02c5dae9d99171e6"),
    ("DOLBY", 0x002E02C0, 0x250000, 0x00716C, "c8c9142dccbd31bdca9a2d94e0acc47c2048d615"),
    ("$$XTIMAGE", 0x002E7440, 0x258000, 0x002800, "0fd7ef8a9459bfbb3668139e43261894aed581d3"),
    (".XTLID", 0x002E9C40, 0x25B000, 0x0004C0, "166f5f95ae0397dbb43cab97d7320c9998526d46"),
)

# HDD patch of the DVD authentication result (file offset, retail byte, patched byte)
DVD_CHECK_PATCH = (0x1556A7, 0x7D, 0xEB)


def _sections(data):
    base = struct.unpack_from("<I", data, 0x104)[0]
    count, table = struct.unpack_from("<II", data, 0x11C)
    table -= base
    if count != len(REFERENCE_SECTIONS) or table < 0 or table + count * 0x38 > len(data):
        return None
    result = []
    for index in range(count):
        header = table + index * 0x38
        _, address, _, raw, size, name_address = struct.unpack_from("<6I", data, header)
        name_offset = name_address - base
        if not 0 <= name_offset < len(data) or raw + size > len(data):
            return None
        name = data[name_offset:name_offset + 16].split(b"\0")[0].decode("ascii", "replace")
        stored = data[header + 0x24:header + 0x38].hex()
        actual = hashlib.sha1(struct.pack("<I", size) + data[raw:raw + size]).hexdigest()
        result.append((name, address, raw, size, stored, actual))
    return result


def check(data):
    """Return (ok, reason). ok means the code and data sections equal the retail ones."""
    if data[:4] != b"XBEH" or len(data) < 0x180:
        return False, "not an XBE"
    if hashlib.sha256(data).hexdigest() == REFERENCE_SHA256:
        return True, "exact executable SHA-256"
    sections = _sections(data)
    if sections is None:
        return False, "section table differs from the retail layout"
    for reference, found in zip(REFERENCE_SECTIONS, sections):
        name, address, raw, size, digest = reference
        if found[:4] != (name, address, raw, size) or found[4] != digest:
            return False, f"section {found[0]} differs from the retail layout"
        if found[5] != digest:
            return False, f"section {name} content does not match its signed digest"
    return True, "all sections match their signed retail SHA-1 digests"


def restore(data):
    """Undo the known DVD-check patch when that alone makes .text retail again."""
    offset, retail, patched = DVD_CHECK_PATCH
    if check(data)[0] or len(data) <= offset or data[offset] != patched:
        return data
    fixed = bytearray(data)
    fixed[offset] = retail
    return bytes(fixed) if check(bytes(fixed))[0] else data


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("xbe", type=Path)
    parser.add_argument("--restore", type=Path, metavar="OUT")
    args = parser.parse_args()
    data = args.xbe.read_bytes()
    ok, reason = check(data)
    print(f"{args.xbe}: {'supported' if ok else 'unsupported'} ({reason})")
    if args.restore:
        fixed = restore(data)
        ok, reason = check(fixed)
        if not ok:
            sys.exit(f"cannot restore: {reason}")
        args.restore.write_bytes(fixed)
        print(f"{args.restore}: {'unchanged copy' if fixed == data else 'DVD-check patch undone'} ({reason})")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
