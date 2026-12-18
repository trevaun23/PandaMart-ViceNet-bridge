#!/bin/sh
# Builds PandaMartViceNet.asi with clang + lld-link: no Windows SDK needed (imports only kernel32; no C runtime).
set -e
cd "$(dirname "$0")"
mkdir -p build
for d in kernel32; do llvm-dlltool -m i386:x86-64 -d $d.def -l build/$d.lib; done
clang++ --target=x86_64-pc-windows-msvc -std=c++17 -O2 -Wall -Wno-unused-function -Wno-unused-variable -Wframe-larger-than=3000 \
  -ffreestanding -fno-exceptions -fno-rtti -fno-stack-protector -mno-stack-arg-probe -fno-threadsafe-statics \
  -c pandamartvicenet.cpp -o build/pandamartvicenet.obj
lld-link /nologo /dll /nodefaultlib /entry:DllMain /machine:x64 /subsystem:windows /dynamicbase /nxcompat \
  /out:build/PandaMartViceNet.asi build/pandamartvicenet.obj build/kernel32.lib
echo "Built build/PandaMartViceNet.asi"
