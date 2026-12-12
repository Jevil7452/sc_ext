#!/usr/bin/env python3
"""
patch_libcef_flags.py - let Steam's browser open chrome://flags.

CEF (Alloy) only serves the chrome:// pages named in a fixed list in libcef.dll
(kAllowedWebUIHosts: accessibility, blob-internals, chrome-urls, credits, ...,
version, webrtc-internals, webui-hosts), compared case-insensitively one by one.
"flags" is not on it. This script points the list's "sandbox" entry (a diagnostics
page, which stops working instead) at a "flags" string already in libcef.dll. Nothing
else changes: one pointer, same image, so the relocation that covers it stays valid.

  python patch_libcef_flags.py libcef.dll libcef.patched.dll
  python patch_libcef_flags.py --undo libcef.patched.dll libcef.dll
      (puts the original entries back; same behaviour, though not always
       byte-identical - keep your original file anyway)

  --only extensions also swaps network-errors -> extensions. Tested: chrome://extensions
  opens but doesn't work under CEF's Alloy mode (no Chrome extension service), so it
  is left out by default; --undo removes it from a file patched with it.

Then replace bin\\cef\\cef.win7x64\\libcef.dll (or cef.win7 on 32-bit Windows) with
the output, Steam closed. Works on any libcef.dll that has the list (32- or 64-bit);
re-run it whenever you swap the CEF files. The file's Authenticode signature no longer
matches after the change. In Alloy mode flags set on chrome://flags may never be applied
at startup; steamwebhelper command-line switches always work.
"""
import struct
import sys

import pefile

ANCHORS = (b"chrome-urls", b"webui-hosts", b"license", b"version")
SWAPS = ((b"sandbox", b"flags"), (b"network-errors", b"extensions"))
DEFAULT = {b"flags"}     # chrome://extensions loads but doesn't work under Alloy - only on request


def main():
    args = sys.argv[1:]
    undo, only = False, None
    while args and args[0].startswith("--"):
        if args[0] == "--undo":
            undo = True; args = args[1:]
        elif args[0] == "--only" and len(args) > 1:
            only = {n.strip().encode() for n in args[1].split(",") if n.strip()}; args = args[2:]
        else:
            sys.exit(__doc__)
    if len(args) != 2:
        sys.exit(__doc__)
    src, dst = args
    pe = pefile.PE(src, fast_load=True)
    is64 = pe.FILE_HEADER.Machine == 0x8664
    psz = 8 if is64 else 4
    fmt = "<Q" if is64 else "<I"
    base = pe.OPTIONAL_HEADER.ImageBase
    raw = bytearray(open(src, "rb").read())

    secs = [(s.VirtualAddress, max(s.Misc_VirtualSize, s.SizeOfRawData), s.PointerToRawData, s.SizeOfRawData)
            for s in pe.sections]

    def va_to_off(va):
        rva = va - base
        for v, vs, p, rs in secs:
            if v <= rva < v + rs:
                return p + rva - v
        return None

    def off_to_va(off):
        for v, vs, p, rs in secs:
            if p <= off < p + rs:
                return base + v + off - p
        return None

    def cstr_at(va, limit=64):
        o = va_to_off(va)
        if o is None:
            return None
        s = bytes(raw[o:o + limit]).split(b"\0")[0]
        if not s or len(s) >= limit or not all(0x20 < c < 0x7F for c in s):
            return None
        return s

    def find_cstr(s):
        """VAs of every NUL-delimited copy of s."""
        out, i = [], 0
        while True:
            i = raw.find(b"\0" + s + b"\0", i)
            if i < 0:
                return out
            va = off_to_va(i + 1)
            if va is not None:
                out.append(va)
            i += 1

    # the list: a run of pointers to host names holding all the anchor names
    hits = []
    for sva in find_cstr(b"webui-hosts"):
        pat = struct.pack(fmt, sva)
        i = 0
        while True:
            i = raw.find(pat, i)
            if i < 0:
                break
            if i % psz == 0:
                lo = i
                while lo - psz >= 0 and cstr_at(struct.unpack_from(fmt, raw, lo - psz)[0]):
                    lo -= psz
                hi = i
                while hi + psz + psz <= len(raw) and cstr_at(struct.unpack_from(fmt, raw, hi + psz)[0]):
                    hi += psz
                names = [cstr_at(struct.unpack_from(fmt, raw, k)[0]) for k in range(lo, hi + psz, psz)]
                if all(a in names for a in ANCHORS) and 15 <= len(names) <= 80:
                    hits.append((lo, names))
            i += 1
    hits = {lo: n for lo, n in hits}
    if len(hits) != 1:
        sys.exit(f"found {len(hits)} candidate host lists (expected exactly 1) - not a libcef.dll this script knows")
    lo, names = next(iter(hits.items()))
    print(f"host list at file offset {lo:#x}, {len(names)} entries: " + ", ".join(n.decode() for n in names))

    changed = 0
    for out_name, in_name in SWAPS:
        if not undo and in_name not in (only or DEFAULT):
            continue
        if undo and only and in_name not in only:
            continue
        take, give = (in_name, out_name) if undo else (out_name, in_name)
        if give in names and take not in names:
            print(f"'{in_name.decode()}': already " + ("removed" if undo else "on the list"))
            continue
        if take not in names:
            print(f"'{in_name.decode()}': '{take.decode()}' is not on the list - skipped")
            continue
        targets = find_cstr(give)
        if not targets:
            print(f"'{in_name.decode()}': no '{give.decode()}' string in this libcef.dll - skipped")
            continue
        k = names.index(take)
        slot = lo + k * psz
        here = off_to_va(slot)
        pick = min(targets, key=lambda v: abs(v - here))     # the list's own strings sit right after it
        struct.pack_into(fmt, raw, slot, pick)
        names[k] = give
        changed += 1
        print(f"list entry at file offset {slot:#x} now '{give.decode()}' (was '{take.decode()}')")
    if not changed:
        sys.exit("nothing to change - no file written")
    open(dst, "wb").write(raw)
    print(f"wrote {dst}")

if __name__ == "__main__":
    main()
