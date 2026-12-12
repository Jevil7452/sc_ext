#!/usr/bin/env python3
"""
patch_steam_exe.py - make the July 2023 steam.exe (bootstrapper) always behave
as if -noverifyfiles was passed, so modified files in the Steam folder
(patched steamclient.dll etc.) don't fail the startup install verification.

  python patch_steam_exe.py steam.exe steam.patched.exe

Patch (VA 0x45EC3C):
    push "-noverifyfiles" ; call HasParam ; test al,al
    je   +4      ->  nop nop        (74 04 -> 90 90)
    mov  byte ptr [edi+0x50], 1     ; "skip verification" flag, now always set
"""
import sys

import pefile

VA = 0x45EC3C
EXPECT = bytes.fromhex("7404c6475001")   # je +4 ; mov byte [edi+50h],1
PATCH = bytes.fromhex("9090")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    pe = pefile.PE(sys.argv[1])
    off = pe.get_offset_from_rva(VA - pe.OPTIONAL_HEADER.ImageBase)
    data = bytearray(pe.__data__)
    cur = bytes(data[off:off + len(EXPECT)])
    if cur == PATCH + EXPECT[2:]:
        sys.exit("already patched")
    if cur != EXPECT:
        sys.exit(f"unexpected bytes {cur.hex()} - different steam.exe build?")
    data[off:off + 2] = PATCH
    out = pefile.PE(data=bytes(data))
    out.OPTIONAL_HEADER.CheckSum = out.generate_checksum()
    open(sys.argv[2], "wb").write(out.write())
    print(f"patched {sys.argv[2]}: verification always skipped (file offset {off:#x})")


if __name__ == "__main__":
    main()
