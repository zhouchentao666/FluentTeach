#!/usr/bin/env bash
# FluentTeach build script. Usage: ./build.sh [windows|linux|macos|selftest|all]
set -e
cd "$(dirname "$0")"
ROOT=$(pwd)
OUT="$ROOT/dist"
mkdir -p "$OUT"

CORE="src/ft_core.cpp src/ft_ink.cpp src/ft_ui.cpp src/ft_input.cpp src/ft_tools.cpp src/main.cpp"
CXXFLAGS="-std=c++17 -Os -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -s -Isrc"

build_windows() {
  echo "==> Windows x86_64 (mingw-w64) ==>"
  CXX=${MINGW:-x86_64-w64-mingw32-g++}
  $CXX $CXXFLAGS -D_WIN32_WINNT=0x0602 -mwindows src/platform_win.cpp $CORE \
      -o "$OUT/FluentTeach.exe" \
      -static -static-libgcc -static-libstdc++ -Wl,--gc-sections \
      -luser32 -lgdi32 -lshell32 -lkernel32 -lole32 -loleaut32 -luuid
  x86_64-w64-mingw32-strip -s "$OUT/FluentTeach.exe" 2>/dev/null || true
  ls -lh "$OUT/FluentTeach.exe"
}
build_linux() {
  echo "==> Linux x86_64 (X11) ==>"
  XINC=""
  [ -d /data/workspace/toolchain/root/usr/include/X11 ] && XINC="-I/data/workspace/toolchain/root/usr/include"
  g++ $CXXFLAGS $XINC src/platform_x11.cpp $CORE -o "$OUT/FluentTeach" \
      -Wl,--gc-sections /usr/lib/x86_64-linux-gnu/libX11.so.6 -ldl
  strip -s "$OUT/FluentTeach" 2>/dev/null || true
  ls -lh "$OUT/FluentTeach"
}
build_macos() {
  echo "==> macOS (Cocoa) ==>"
  clang++ -std=c++17 -Os -fno-exceptions -fno-rtti -Isrc -x objective-c++ -c src/platform_mac.mm -o "$OUT/mac_platform.o"
  clang++ $CXXFLAGS $CORE "$OUT/mac_platform.o" -o "$OUT/FluentTeach-mac" \
      -framework Cocoa -framework QuartzCore
  rm -f "$OUT/mac_platform.o"
  ls -lh "$OUT/FluentTeach-mac"
}
build_selftest() {
  echo "==> Render sharpness selftest ==>"
  g++ -std=c++17 -O2 -Isrc tools/render_selftest.cpp src/ft_core.cpp -o /tmp/ft_render_selftest
  /tmp/ft_render_selftest /tmp/ft_render_selftest.png >/dev/null
  python3 tools/check_render.py /tmp/ft_render_selftest.png
  echo "==> Multi-touch gesture selftest ==>"
  if [ ! -x "$OUT/FluentTeach" ]; then echo "SKIP (Linux binary unavailable)"; return; fi
  if command -v xvfb-run >/dev/null 2>&1; then
    xvfb-run -a "$OUT/FluentTeach" --selftest-touch | tail -12
  elif command -v Xvfb >/dev/null 2>&1; then
    Xvfb :97 -screen 0 1440x900x24 -nolisten tcp >/dev/null 2>&1 &
    XPID=$!; sleep 1.2
    DISPLAY=:97 "$OUT/FluentTeach" --selftest-touch | tail -12
    kill $XPID 2>/dev/null || true
  else
    echo "SKIP (no virtual display)"
  fi
}
case "${1:-all}" in
  windows) build_windows ;;
  linux) build_linux ;;
  macos) build_macos ;;
  selftest) build_selftest ;;
  all) python3 tools/svg_icons.py; build_windows; build_linux; build_selftest ;;
esac
