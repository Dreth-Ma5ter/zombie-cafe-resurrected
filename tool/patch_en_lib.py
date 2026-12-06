#!/usr/bin/env python3
"""Checked binary patches for EN src/lib/armeabi/libZombieCafeAndroid.so.

Usage:
  python3 tool/patch_en_lib.py <input.so> <output.so>

Applies:
  1. DT_TEXTREL removal (23 bytes, Strategy A from docs/compat/textrel_patch_test_build.md)
     so modern Android dynamic linkers (targetSdkVersion >= 23) load the library.
  2. GameStateRaid::init raid-resume use-after-free fix (2 bytes):
     reads/writes r6 (new ObjectList) instead of freed r5 (FurnitureList).
  3. Null-terminated malloc(len + 1) helper in unused javaFiksuRecordPurchase (20 bytes)
     called from StringBuffer::toString and javaGet{AppVersion,DateString,String} + helper
     so Scudo/heap allocators never read past unterminated strings.
"""
import hashlib
import pathlib
import sys

PATCHES = [
    # 1. DT_TEXTREL removal (Strategy A)
    ("textrel: thunk -> bx lr", 0x05DDC0, "04008fe2", "1eff2fe1"),
    ("textrel: .rel.dyn[0] swap", 0x055490, "ccdd050017000000", "6caf1d0017000000"),
    ("textrel: .rel.dyn[3977] -> R_ARM_NONE", 0x05D0D8, "6caf1d0017000000", "ccdd050000000000"),
    ("textrel: DT_TEXTREL -> DT_RELCOUNT=3977", 0x1D4A70, "1600000000000000", "faffff6f890f0000"),
    ("textrel: old DT_RELCOUNT -> DT_NULL", 0x1D4A78, "faffff6f8a0f0000", "0000000000000000"),

    # 2. GameStateRaid::init raid-resume use-after-free fix (r5 -> r6)
    ("raid-resume: str r3, [r6, #0x10]", 0x0CFDE6, "2b61", "3361"),
    ("raid-resume: ldr r3, [r6, #0x10]", 0x0CFDEE, "2b69", "3369"),

    # 3. Safe malloc(len + 1) + buf[len] = 0 helper in unused javaFiksuRecordPurchase
    (
        "malloc_z helper in javaFiksuRecordPurchase",
        0x17EBC0,
        "f0b5474680b4144c061c84b07c4420688846171c",
        "10b5041c0130def626ee002801d00021015510bd",
    ),
    ("StringBuffer::toString -> malloc_z", 0x1428C6, "1af7a6ef", "3cf07bf9"),
    ("javaGetAppVersion -> malloc_z", 0x17EF70, "def650ec", "fff726fe"),
    ("javaGetDateString -> malloc_z", 0x17F03E, "def6eaeb", "fff7bffd"),
    ("javaGetBuffer@0x17f1c0 -> malloc_z", 0x17F20C, "def602eb", "fff7d8fc"),
    ("javaGetString -> malloc_z", 0x17F634, "def6eee8", "fff7c4fa"),

    # 4. Additional Scudo 48-byte / UTF-8 off-by-one malloc_z fixes
    ("javaMD5String -> malloc_z", 0x17F2FC, "def68aea", "fff760fc"),
    ("javaMD5Data -> malloc_z", 0x17F7C2, "def628e8", "fff7fdf9"),
    ("StringUtil::stringFromUtf8 -> malloc_z", 0x143422, "1af7f8e9", "3bf0cdfb"),

    # 5. Offline map support: allow GameStateMap::updateList to display populated FriendData cafes
    ("GameStateMap::updateList offline bypass", 0x0C4CE2, "36e2", "00bf"),

    # 6. Guard clearEnemyData in GameStateRaid::layoutState for synthetic random raids (idx >= 50)
    (
        "clearEnemyData_guard in javaFiksuPromptForRating",
        0x17DE40,
        "f0b504460d4616461f46",
        "322800d3704745f71bb9",
    ),
    ("GameStateRaid::layoutState -> clearEnemyData_guard (1)", 0x0CE062, "f5f70df8", "aff0edfe"),
    ("GameStateRaid::layoutState -> clearEnemyData_guard (2)", 0x0CE32C, "f4f7a8fe", "aff088fd"),
    (
        "raidCooldown_guard in javaFiksuPromptForRating",
        0x17DE4C,
        "2946a5f743fc20462946",
        "c82801d2d35843507047",
    ),
    ("GameStateRaid::layoutState -> raidCooldown_guard", 0x0CE02A, "d3584350", "aff00fff"),
]


def patch_bytes(raw: bytes) -> bytes:
    buf = bytearray(raw)
    for name, offset, expected_hex, new_hex in PATCHES:
        expected = bytes.fromhex(expected_hex)
        replacement = bytes.fromhex(new_hex)
        if len(expected) != len(replacement):
            raise AssertionError(f"{name}: length mismatch")
        actual = bytes(buf[offset : offset + len(expected)])
        if actual == replacement:
            continue
        if actual != expected:
            raise AssertionError(
                f"{name} @ {offset:#x}: expected {expected_hex}, got {actual.hex()}"
            )
        buf[offset : offset + len(replacement)] = replacement
    return bytes(buf)


def main() -> int:
    if len(sys.argv) != 3:
        print("Usage: patch_en_lib.py <input.so> <output.so>", file=sys.stderr)
        return 2
    src = pathlib.Path(sys.argv[1])
    dst = pathlib.Path(sys.argv[2])
    raw = src.read_bytes()
    patched = patch_bytes(raw)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(patched)
    print(
        f"Patched {src} -> {dst} ({len(patched)} bytes, sha256={hashlib.sha256(patched).hexdigest()})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
