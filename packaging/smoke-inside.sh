#!/bin/bash
# Runs inside the clean container started by smoke.sh.
set -euo pipefail
step() { echo "== $*"; }
if command -v apt-get >/dev/null; then
    apt-get update -qq && export DEBIAN_FRONTEND=noninteractive
    install() { apt-get install -y -qq "$@" >/dev/null 2>&1; }
    unpack=(xz-utils) guide=(python3 g++ libfreetype6 libgl1) desktop=(libgl1-mesa-dri libegl1 libegl-mesa0)
else
    install() { dnf install -y -q "$@" >/dev/null 2>&1; }
    unpack=(tar xz util-linux shadow-utils) guide=(python3 gcc-c++ freetype libglvnd-glx) desktop=(mesa-dri-drivers mesa-libEGL libglvnd-egl)
fi
install "${unpack[@]}"
useradd -m student 2>/dev/null || true
home="/home/student/Übung 1" # spaces and umlauts are normal in a student's folders
mkdir -p "$home" && tar -C "$home" -xf /download.tar.xz
chown -R student "$home"
cd "$home"/virtual-zedboard-*
run() { su student -c 'cd "$1" && shift && "$@"' -- bash "$PWD" "$@"; }

step "Without the packages the start script says what to install"
if run ./virtual-zedboard --headless --duration 1 > /tmp/missing 2>&1; then echo "expected a refusal"; exit 1; fi
cat /tmp/missing; grep -q "sudo .* install" /tmp/missing

step "Built-in design"
install "${guide[@]}"
run ./virtual-zedboard --headless --duration 2

step "Example design"
run ./virtual-zedboard example --headless --duration 2 | tee /tmp/example
grep -q "compiled: top=switches_and_leds" /tmp/example
for project in /project/*; do
    [ -e "$project" ] || continue
    step "Vivado project $(basename "$project")"
    run ./virtual-zedboard "$project" --headless --duration 2
done

step "Studio window"
install "${desktop[@]}"
run env SDL_VIDEO_DRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 ./build/app/vzlab-bench-3d --demo --screenshot /tmp/studio.png
[ "$(stat -c %s /tmp/studio.png)" -gt 100000 ]
step "The whole path with the studio attached"
run env SDL_VIDEO_DRIVER=offscreen DISPLAY=:unused LIBGL_ALWAYS_SOFTWARE=1 ./virtual-zedboard example --software --duration 3 --frame-timeout 60
echo "ALL PASSED"
