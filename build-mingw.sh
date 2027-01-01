#!/bin/sh
# Quick build on Linux, for trying things. The real one is built on Windows, see .github/workflows.
set -e; cd "$(dirname "$0")/src"; O=${2:-/tmp/cub}; mkdir -p $O
x86_64-w64-mingw32-windres app.rc -O coff -o $O/res.o
x86_64-w64-mingw32-g++-posix -std=c++17 -O2 -Wall -Wextra -Wno-cast-function-type $1 -municode -mwindows -static -s -fno-exceptions -fno-rtti -o $O/Stowaway.exe main.cpp model.cpp text.cpp games.cpp steamtags.cpp helper.cpp setup.cpp draw.cpp update.cpp space.cpp $O/res.o -lole32 -loleaut32 -luuid -lshell32 -lshlwapi -lcomctl32 -lshcore -lgdi32 -luser32 -ladvapi32 -lwinhttp -lbcrypt -lwindowscodecs
ls -la $O/Stowaway.exe
