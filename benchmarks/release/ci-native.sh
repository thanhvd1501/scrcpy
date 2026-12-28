#!/usr/bin/env bash
# Shared native-host CI entrypoint; does not use ADB or an Android server.
set -euo pipefail

# The test runner uses assert() and Meson intentionally omits tests from release.
# Keep two directories so release flags never land in the debug test binaries.
export SDL_VIDEODRIVER=dummy
export SDL_AUDIODRIVER=dummy
printf 'Meson: '; meson --version
printf 'Ninja: '; ninja --version
for lib in libavformat libavcodec libavutil libswresample libswscale sdl3 libusb-1.0; do
  printf '%s: ' "$lib"
  pkg-config --modversion "$lib"
done
meson setup build-ci-debug --buildtype=debug -Dcompile_server=false -Ddecoder_probe=true
meson compile -C build-ci-debug
meson test -C build-ci-debug --print-errorlogs
meson setup build-ci-release --buildtype=release -Dcompile_server=false -Db_lto=true
meson compile -C build-ci-release
client=build-ci-release/app/scrcpy
if [[ -f "$client.exe" ]]; then client="$client.exe"; fi
"$client" --version
"$client" --help
