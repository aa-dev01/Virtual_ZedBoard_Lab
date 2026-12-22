#!/bin/bash
# Builds the Linux download: build/package/virtual-zedboard-<version>-linux-x86_64.tar.xz
# Needs podman. Everything is compiled in an Ubuntu 24.04 container from a copy of the working
# tree, so neither this checkout nor its .deps/ is touched. A second run reuses the dependencies.
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."
version=${1:-$(sed -n 's/^project(.* VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)}
jobs=${JOBS:-8}
out=$PWD/build/package
tree=$out/tree
name=virtual-zedboard-$version-linux-x86_64

echo "== Source and build environment"
mkdir -p "$tree/.deps/downloads"
# Start from a fresh copy; only .deps and build are kept between runs.
find "$tree" -mindepth 1 -maxdepth 1 ! -name .deps ! -name build -exec rm -rf {} +
git ls-files -z -co --exclude-standard -- CMakeLists.txt CMakePresets.json '*.lock.json' LICENSE THIRD_PARTY.md \
    apps assets cmake designs include packaging plugins scripts src tests tools docs/STUDENT_GUIDE.md docs/STUDENT_GUIDE.de.md |
    rsync -a --from0 --files-from=- ./ "$tree/"
[ ! -d .deps/downloads ] || cp -n .deps/downloads/{systemc,verilator,ghdl,sdl3,imgui}-* "$tree/.deps/downloads/" 2>/dev/null || true
podman build -q -t vzlab-package-build packaging >/dev/null

echo "== Dependencies and programs (the first run takes several minutes)"
podman run --rm -v "$tree:/src:Z" -w /src vzlab-package-build bash -euc "
    python3 scripts/bootstrap_desktop.py --verify-only >/dev/null 2>&1 || python3 scripts/bootstrap_desktop.py --jobs $jobs
    python3 scripts/bootstrap.py --jobs $jobs
    cmake -S . -B build/app -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DVZLAB_PORTABLE=ON \
        -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON -DVZLAB_PMOD=ON -DVZLAB_GEM=OFF >/dev/null
    cmake --build build/app -j $jobs --target \
        vzlabctl vzlab-plsim vzlab-bench-3d vzlab_pmod_oled vzlab_pmod_acl vzlab_pmod_ssd
    build/app/vzlabctl --launch-info > build/app/launch-info.json
"

echo "== Collect the download"
dist=$out/$name
rm -rf "$dist"
mkdir -p "$dist/build/app" "$dist/licenses" "$dist/.deps/install/verilator/share/verilator"
cp packaging/virtual-zedboard "$dist/"
cp LICENSE THIRD_PARTY.md docs/STUDENT_GUIDE.md docs/STUDENT_GUIDE.de.md "$dist/"
cp -r packaging/example "$dist/example"
for file in scripts/lab.py tools/{user_rtl,vivado_xpr,zedboard_xdc}.py src/model/{private_abi.h,user_shim_{common,pl,arm}.hpp} src/arm/model_abi.h; do
    install -D -m 644 "$file" "$dist/$file"
done
app=$tree/build/app
cp "$app"/{vzlabctl,vzlab-plsim,vzlab-bench-3d} "$dist/build/app/"
python3 -c '
import json, os, sys
for item in json.load(open(sys.argv[1] + "/launch-info.json"))["profiles"]["pl"]["files"]:
    if item["kind"] == "library": print(os.path.join(sys.argv[1], os.path.basename(item["path"])))' "$app" |
    xargs -d '\n' cp -t "$dist/build/app/"
cp "$app"/vzlab_pmod_{oled,acl,ssd}.so "$dist/build/app/"
cp -r "$app/assets" "$dist/build/app/"
for target in vzlabctl vzlab-plsim vzlab-bench-3d; do
    install -D -m 644 "$app/phase1c_receipts/$target/record.json" "$dist/build/app/phase1c_receipts/$target/record.json"
done
deps=$tree/.deps/install
for library in sdl3 systemc; do
    mkdir -p "$dist/.deps/install/$library/lib"
    cp -P "$deps/$library"/lib/*.so* "$dist/.deps/install/$library/lib/"
done
# Verilator: the compiler itself and the headers a compiled design needs. A two-line script stands
# in for its Perl front end, which would need more Perl modules than a fresh system has.
install -D "$deps/verilator/bin/verilator_bin" "$dist/.deps/install/verilator/bin/verilator_bin"
strip "$dist/.deps/install/verilator/bin/verilator_bin"
printf '#!/bin/sh\nexec "$(dirname "$0")/verilator_bin" "$@"\n' > "$dist/.deps/install/verilator/bin/verilator"
chmod +x "$dist/.deps/install/verilator/bin/verilator"
cp -r "$deps/verilator/share/verilator/include" "$dist/.deps/install/verilator/share/verilator/"
mkdir -p "$dist/.deps/install/ghdl/bin" "$dist/.deps/install/ghdl/lib/ghdl"
cp "$deps/ghdl/bin/ghdl" "$dist/.deps/install/ghdl/bin/"
cp -r "$deps"/ghdl/lib/ghdl/{std,ieee,src} "$dist/.deps/install/ghdl/lib/ghdl/"
for source in "$tree"/.deps/src/{systemc,verilator,sdl3,imgui}-*; do
    [ -d "$source" ] || continue
    short=$(basename "$source"); short=${short%%-*}
    for file in "$source"/{LICENSE,LICENSE.txt,NOTICE,LICENSES}; do
        [ -e "$file" ] && cp -r "$file" "$dist/licenses/$short-$(basename "$file")"
    done
done
cp packaging/licenses/* "$dist/licenses/"

tar -C "$out" --sort=name --owner=0 --group=0 --numeric-owner -c "$name" | xz -T0 -6 > "$out/$name.tar.xz"
(cd "$out" && sha256sum "$name.tar.xz" > "$name.tar.xz.sha256")
du -sh "$dist" "$out/$name.tar.xz"
