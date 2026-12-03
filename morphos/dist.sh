#!/bin/sh
# Package the same committed sources that are compiled into the executable.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
git diff --quiet HEAD -- || { echo "Commit tracked changes before packaging." >&2; exit 1; }
D=$root/build/dist
mkdir -p "$D"
tmp=$(mktemp -d "$D/package.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
version=$(awk '$1 == "Version:" {print $2}' morphos/OpenCMR2.readme)
N=OpenCMR2-MorphOS-$version
stage=$tmp/stage/OpenCMR2
mkdir -p "$stage"
git archive --format=tar.gz --prefix=OpenCMR2-src/ -o "$stage/OpenCMR2-src.tar.gz" HEAD \
    .gitignore LICENSE UPSTREAM 'game/*.cpp' 'game/*.h' \
    src/audio src/diagnostics src/input src/platform src/port src/video \
    'src/render/*.h' src/render/gfx_core.cpp src/render/gfx_tinygl.cpp \
    src/render/outline_font.cpp src/render/distance_field.cpp src/render/vector_sprite.cpp \
    third_party/potrace third_party/stb third_party/tex-gyre-heros \
    cmake/embed_spirv.cmake res/opencmr2_icon.bmp res/opencmr2_256.png \
    tests/math_tables.cpp tests/stage_probe.cpp tools/gen_disk_layouts.py \
    morphos/Makefile morphos/dist.sh morphos/install morphos/stubs.cpp morphos/shell.cpp \
    morphos/bitfield_check.cpp morphos/gfx_smoke.cpp morphos/README-MorphOS.txt morphos/OpenCMR2.readme
tar -xzf "$stage/OpenCMR2-src.tar.gz" -C "$tmp"
cd "$tmp/OpenCMR2-src"
set -- -f morphos/Makefile
if [ -f "$root/morphos/local.mk" ]; then set -- "$@" -f "$root/morphos/local.mk"; fi
make "$@" -j"${J:-4}" build/mos/opencmr2
make "$@" STRIPPED="$stage/opencmr2" strip
grep -aFq "\$VER: OpenCMR2-MorphOS $version (" "$stage/opencmr2" &&
grep -Fq "\$VER: OpenCMR2.install $version (" morphos/install/OpenCMR2.install &&
grep -Fxq "(set #app-version \"$version\")" morphos/install/OpenCMR2.install || {
    echo "MorphOS release versions disagree." >&2
    exit 1
}
cp morphos/README-MorphOS.txt LICENSE morphos/install/* "$stage/"
(cd "$tmp/stage" && lha aq "$tmp/$N.lha" OpenCMR2)
lha tq "$tmp/$N.lha"
cp morphos/OpenCMR2.readme "$D/$N.readme"
mv "$tmp/$N.lha" "$D/$N.lha"
echo "$D/$N.lha"
