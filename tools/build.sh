#!/bin/bash
# Builds sc_ext.dll (x86) and sc_ext64.dll (x64) with no CRT dependency.
# Requires: pip install ziglang ; MinHook sources in $MINHOOK (default ../minhook)
set -e
cd "$(dirname "$0")"
MINHOOK=${MINHOOK:-../minhook}
Z="python3 -m ziglang"
SRCS="sc_ext.cpp adapters.cpp shared.cpp callresults.cpp timeline.cpp nocrt.c $MINHOOK/src/buffer.c $MINHOOK/src/hook.c $MINHOOK/src/trampoline.c $MINHOOK/src/hde/hde32.c $MINHOOK/src/hde/hde64.c"

# let zig generate kernel32/user32 import libs, then locate them
for t in x86 x86_64; do $Z cc -target $t-windows-gnu -shared nocrt.c -lkernel32 -luser32 -o /tmp/_probe_$t.dll >/dev/null 2>&1 || true; done
eval $(python3 - <<'PY'
import glob, os
cache = os.path.expanduser('~/.cache/zig/o')
for p in glob.glob(cache + '/*/*.lib'):
    n = os.path.basename(p)
    if n not in ('kernel32.lib', 'user32.lib'): continue
    d = open(p, 'rb').read()
    a = 'X86' if (b'_VirtualAlloc@16' in d or b'_wvsprintfA@12' in d) else 'X64'
    print(f"{n.split('.')[0].upper()}_{a}={p}")
PY
)

build() { # arch machine entry out extra
  rm -rf obj_$1 && mkdir obj_$1
  for s in $SRCS; do
    case $s in *.cpp) L="-x c++ -fno-exceptions -fno-rtti";; *) L="-x c";; esac
    $Z cc $L -target $1-windows-gnu -c -O2 -fno-builtin -fno-stack-protector \
      -fno-asynchronous-unwind-tables -I$MINHOOK/include -Isdk "$s" -o obj_$1/$(basename $s).o
  done
  $Z lld-link /lldmingw /dll /nodefaultlib /entry:$3 /machine:$2 /subsystem:windows,6.01 \
    /dynamicbase /nxcompat $5 /out:$4 obj_$1/*.o $6 $7
}
build x86    X86 DllMain@12 sc_ext.dll   ""              "$KERNEL32_X86" "$USER32_X86"
build x86_64 X64 DllMain    sc_ext64.dll /highentropyva  "$KERNEL32_X64" "$USER32_X64"
echo "built sc_ext.dll sc_ext64.dll"
