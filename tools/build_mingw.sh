#!/bin/bash
# Builds sc_ext.dll (x86) and sc_ext64.dll (x64) with no CRT dependency, using clang + lld-link
# with mingw-w64 headers and kernel32/user32 import libs made by llvm-dlltool.
set -e
cd "$(dirname "$0")"
MINHOOK=${MINHOOK:-/home/claude/minhook}
MGW=${MGW:-/home/claude/mgw}
SRCS="sc_ext.cpp adapters.cpp shared.cpp callresults.cpp timeline.cpp nocrt.c $MINHOOK/src/buffer.c $MINHOOK/src/hook.c $MINHOOK/src/trampoline.c $MINHOOK/src/hde/hde32.c $MINHOOK/src/hde/hde64.c"
# version: <date>.<build number of that day>, kept in build_number.txt; goes into version.h (logged at
# startup) and into each DLL's VERSIONINFO resource (Explorer > Properties > Details)
TODAY=$(date -u +%Y.%-m.%-d)
if [ -f build_number.txt ] && [ "$(cut -d' ' -f1 build_number.txt)" = "$TODAY" ]; then N=$(( $(cut -d' ' -f2 build_number.txt) + 1 )); else N=1; fi
echo "$TODAY $N" > build_number.txt
VER="$TODAY.$N"; VERC=$(echo "$VER" | tr . ,); STAMP=$(date -u "+%Y-%m-%d %H:%M UTC")
cat > version.h <<VEOF
#pragma once
#define SC_EXT_VERSION "$VER"
#define SC_EXT_BUILT   "$STAMP"
VEOF
mkres() { # out-name description -> sc_ext_$1.res
  cat > obj_ver.rc <<REOF
1 VERSIONINFO
FILEVERSION $VERC
PRODUCTVERSION $VERC
FILEOS 0x40004
FILETYPE 0x2
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904B0"
    BEGIN
      VALUE "FileDescription", "$2"
      VALUE "FileVersion", "$VER"
      VALUE "ProductName", "sc_ext"
      VALUE "ProductVersion", "$VER"
      VALUE "OriginalFilename", "$1"
      VALUE "Comments", "built $STAMP"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
REOF
  llvm-rc /nologo /fo obj_ver_$3.res obj_ver.rc
}
build() { # triple machine entry out extra suffix
  rm -rf obj_$6 && mkdir obj_$6
  for s in $SRCS; do
    case $s in *.cpp) L="-x c++ -std=c++17 -fno-exceptions -fno-rtti";; *) L="-x c";; esac
    clang-18 $L -target $1 -c -O2 -fno-builtin -fno-stack-protector -fno-asynchronous-unwind-tables \
      -isystem $MGW/x86_64-w64-mingw32/include -I$MINHOOK/include -Isdk -w "$s" -o obj_$6/$(basename $s).o
  done
  mkres $4 "sc_ext - Steam client extension ($6)" $6
  lld-link /lldmingw /dll /nodefaultlib /entry:$3 /machine:$2 /subsystem:windows,6.01 \
    /dynamicbase /nxcompat $5 /out:$4 obj_$6/*.o obj_ver_$6.res $MGW/lib/libkernel32_$6.a $MGW/lib/libuser32_$6.a
  echo "built: $4 $(stat -c %s $4) (version $VER)"
}
build i686-w64-mingw32   X86 DllMain@12 sc_ext.dll   ""             x86
build x86_64-w64-mingw32 X64 DllMain    sc_ext64.dll /highentropyva x64
