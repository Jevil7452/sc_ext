#!/usr/bin/env python3
"""
add_import.py - add a DLL import to a PE file (x86 or x64) without touching
existing code or data.

  python add_import.py <in.dll> <out.dll> <import_dll_name> [function_name]

  e.g. python add_import.py steamclient.dll   steamclient.patched.dll   sc_ext.dll
       python add_import.py steamclient64.dll steamclient64.patched.dll sc_ext64.dll

What it does:
  * appends a new section ".scext" containing a copy of the original import
    descriptor array + one new descriptor (appended LAST, so the existing
    imports such as tier0_s.dll are loaded before it), plus its ILT/IAT and names
  * points the import data directory at the new array
    (original IAT / FirstThunks are untouched, so no code changes are needed)
  * strips the Authenticode overlay and clears the security directory
    (the signature is invalid after any modification anyway)
  * fixes NumberOfSections, SizeOfImage, SizeOfInitializedData and CheckSum
Requires: pip install pefile
"""
import struct
import sys

import pefile

IMAGE_SCN_CNT_INITIALIZED_DATA = 0x00000040
IMAGE_SCN_MEM_READ = 0x40000000
IMAGE_SCN_MEM_WRITE = 0x80000000
DIR_IMPORT, DIR_SECURITY, DIR_BOUND_IMPORT = 1, 4, 11


def align(v, a):
    return (v + a - 1) & ~(a - 1)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        sys.exit(1)
    src, dst, dllname = sys.argv[1], sys.argv[2], sys.argv[3]
    funcname = sys.argv[4] if len(sys.argv) > 4 else "ScExtInit"

    pe = pefile.PE(src)
    oh, fh = pe.OPTIONAL_HEADER, pe.FILE_HEADER
    is64 = oh.Magic == 0x20B
    thunk = 8 if is64 else 4

    # refuse to double-patch
    for e in pe.DIRECTORY_ENTRY_IMPORT:
        if e.dll.decode(errors="ignore").lower() == dllname.lower():
            sys.exit(f"{src} already imports {dllname}")
    if any(s.Name.rstrip(b"\0") == b".scext" for s in pe.sections):
        sys.exit(f"{src} already has a .scext section")

    data = bytearray(pe.__data__)
    last = pe.sections[-1]
    raw_end = last.PointerToRawData + last.SizeOfRawData
    data = data[:raw_end]  # drop overlay (Authenticode certificate(s))

    # room for one more section header?
    sec_table = pe.sections[0].get_file_offset()
    new_hdr_off = sec_table + 40 * fh.NumberOfSections
    first_raw = min(s.PointerToRawData for s in pe.sections if s.PointerToRawData)
    if new_hdr_off + 40 > min(first_raw, oh.SizeOfHeaders):
        sys.exit("no room for another section header")

    # original import descriptors
    imp_dir = oh.DATA_DIRECTORY[DIR_IMPORT]
    imp_off = pe.get_offset_from_rva(imp_dir.VirtualAddress)
    descs = []
    while True:
        d = bytes(data[imp_off + 20 * len(descs): imp_off + 20 * (len(descs) + 1)])
        if d == b"\0" * 20:
            break
        descs.append(d)

    new_rva = align(last.VirtualAddress + max(last.Misc_VirtualSize, last.SizeOfRawData),
                    oh.SectionAlignment)
    new_raw = align(len(data), oh.FileAlignment)

    # layout inside the new section
    n = len(descs) + 1
    off_desc = 0
    off_ilt = align(20 * (n + 1), 16)
    off_iat = off_ilt + 2 * thunk
    off_hint = off_iat + 2 * thunk
    hint = struct.pack("<H", 0) + funcname.encode() + b"\0"
    if len(hint) % 2:
        hint += b"\0"
    off_name = off_hint + len(hint)
    body = bytearray(off_name + len(dllname) + 1)

    for i, d in enumerate(descs):
        body[20 * i: 20 * i + 20] = d
    # OriginalFirstThunk, TimeDateStamp, ForwarderChain, Name, FirstThunk
    body[20 * len(descs): 20 * len(descs) + 20] = struct.pack(
        "<IIIII", new_rva + off_ilt, 0, 0, new_rva + off_name, new_rva + off_iat)
    tfmt = "<Q" if is64 else "<I"
    struct.pack_into(tfmt, body, off_ilt, new_rva + off_hint)
    struct.pack_into(tfmt, body, off_iat, new_rva + off_hint)
    body[off_hint: off_hint + len(hint)] = hint
    body[off_name: off_name + len(dllname)] = dllname.encode()

    vsize = len(body)
    rsize = align(vsize, oh.FileAlignment)
    body += b"\0" * (rsize - vsize)

    # section header
    hdr = struct.pack("<8sIIIIIIHHI", b".scext", vsize, new_rva, rsize, new_raw,
                      0, 0, 0, 0,
                      IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE)
    data[new_hdr_off: new_hdr_off + 40] = hdr
    data += b"\0" * (new_raw - len(data))
    data += body

    # re-parse header fields to patch them in place
    out = pefile.PE(data=bytes(data), fast_load=True)
    out.FILE_HEADER.NumberOfSections = fh.NumberOfSections + 1
    out.OPTIONAL_HEADER.SizeOfImage = align(new_rva + vsize, oh.SectionAlignment)
    out.OPTIONAL_HEADER.SizeOfInitializedData += rsize
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_IMPORT].VirtualAddress = new_rva + off_desc
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_IMPORT].Size = 20 * (n + 1)
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_SECURITY].VirtualAddress = 0
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_SECURITY].Size = 0
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_BOUND_IMPORT].VirtualAddress = 0
    out.OPTIONAL_HEADER.DATA_DIRECTORY[DIR_BOUND_IMPORT].Size = 0
    patched = bytearray(out.write())
    chk = pefile.PE(data=bytes(patched), fast_load=True)
    chk.OPTIONAL_HEADER.CheckSum = chk.generate_checksum()
    open(dst, "wb").write(chk.write())

    print(f"{dst}: {'x64' if is64 else 'x86'}, added import {dllname}!{funcname}, "
          f".scext at RVA {new_rva:#x} (raw {new_raw:#x}), {len(descs)} original imports kept")


if __name__ == "__main__":
    main()
