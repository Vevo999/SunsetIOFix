#!/usr/bin/env bash
# Builds XInput9_1_0.dll (SunsetIOFix) with mingw-w64 on Linux/WSL.
# Requires: git, x86_64-w64-mingw32-gcc/g++ and x86_64-w64-mingw32-windres
#   Debian/Ubuntu: sudo apt install git g++-mingw-w64-x86-64 binutils-mingw-w64-x86-64
set -euo pipefail
cd "$(dirname "$0")"
MH=third_party/minhook
if [ ! -d "$MH" ]; then
  # pinned to the exact MinHook commit used for the release builds
  git clone https://github.com/TsudaKageyu/minhook.git "$MH"
  git -C "$MH" checkout 6c159f4e551edaff1bc00b4dd267fa53bfabca74
fi
mkdir -p build && cd build
for f in hook buffer trampoline; do
  x86_64-w64-mingw32-gcc -O2 -c ../$MH/src/$f.c -I../$MH/include -o $f.o
done
x86_64-w64-mingw32-gcc -O2 -c ../$MH/src/hde/hde64.c -I../$MH/include -o hde64.o
x86_64-w64-mingw32-windres ../src/version.rc -O coff -o version.o
x86_64-w64-mingw32-g++ -O2 -std=c++17 -shared -static -static-libgcc -static-libstdc++ \
  -I../$MH/include ../src/iofix.cpp hook.o buffer.o trampoline.o hde64.o version.o ../src/xinput.def \
  -o XInput9_1_0.dll -Wl,--kill-at -ldxguid
sha256sum XInput9_1_0.dll
echo "Built build/XInput9_1_0.dll"
