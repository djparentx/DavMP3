#!/bin/bash
# Compatibility build, run INSIDE a debian:buster container (glibc 2.28, gcc 8) from the repo root:
#   docker run --rm -v "$PWD":/src -w /src debian:buster bash dist/compat/build.sh
# It builds SDL2 (headers and link stub only, NOT shipped), SDL2_ttf with FreeType, SDL2_image, and a trimmed FFmpeg 7.1,
# SDL2_image (PNG/JPEG), builds DavMP3 against them, runs the tests, and writes the Ports package to stage/ports.
set -euo pipefail

DEPS=/opt/deps
JOBS=$(nproc)
FFMPEG_TAG=n7.1
SDL_VER=2.30.9
TTF_VER=2.22.0
IMG_VER=2.8.2
CMAKE_VER=3.27.9
SRC=/src
WORK=/tmp/compat-work
mkdir -p "$WORK" "$DEPS"

echo "== apt (buster is archived)"
cat > /etc/apt/sources.list <<'LIST'
deb http://archive.debian.org/debian buster main
deb http://archive.debian.org/debian-security buster/updates main
LIST
echo 'Acquire::Check-Valid-Until "false";' > /etc/apt/apt.conf.d/99archive
apt-get update
apt-get install -y --no-install-recommends \
  ca-certificates curl xz-utils git make gcc g++ pkg-config binutils file patchelf nasm \
  libasound2-dev zlib1g-dev libsqlite3-dev libdrm-dev libgbm-dev libudev-dev libegl1-mesa-dev libgles2-mesa-dev

fetch() {  # url dest
  curl -fL --retry 4 --retry-delay 3 -o "$2" "$1"
}

echo "== cmake $CMAKE_VER (buster's is too old)"
fetch "https://github.com/Kitware/CMake/releases/download/v$CMAKE_VER/cmake-$CMAKE_VER-linux-aarch64.tar.gz" "$WORK/cmake.tgz"
tar -C "$WORK" -xzf "$WORK/cmake.tgz"
export PATH="$WORK/cmake-$CMAKE_VER-linux-aarch64/bin:$PATH"
cmake --version | head -1

export PKG_CONFIG_PATH="$DEPS/lib/pkgconfig"
export LD_LIBRARY_PATH="$DEPS/lib"

echo "== SDL2 $SDL_VER (link stub and headers; the device's own SDL2 is used at run time)"
fetch "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-$SDL_VER.tar.gz" "$WORK/sdl.tgz"
tar -C "$WORK" -xzf "$WORK/sdl.tgz"
cmake -S "$WORK/SDL2-$SDL_VER" -B "$WORK/sdl-b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS" \
  -DSDL_STATIC=OFF -DSDL_TESTS=OFF -DSDL_X11=OFF -DSDL_WAYLAND=OFF -DSDL_PULSEAUDIO=OFF -DSDL_JACK=OFF \
  -DSDL_PIPEWIRE=OFF -DSDL_KMSDRM=ON -DSDL_OPENGLES=ON
cmake --build "$WORK/sdl-b" -j"$JOBS"
cmake --install "$WORK/sdl-b"

echo "== SDL2_ttf $TTF_VER with FreeType built in"
fetch "https://github.com/libsdl-org/SDL_ttf/releases/download/release-$TTF_VER/SDL2_ttf-$TTF_VER.tar.gz" "$WORK/ttf.tgz"
tar -C "$WORK" -xzf "$WORK/ttf.tgz"
cmake -S "$WORK/SDL2_ttf-$TTF_VER" -B "$WORK/ttf-b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS" \
  -DCMAKE_PREFIX_PATH="$DEPS" -DSDL2TTF_VENDORED=ON -DSDL2TTF_HARFBUZZ=OFF -DSDL2TTF_SAMPLES=OFF
cmake --build "$WORK/ttf-b" -j"$JOBS"
cmake --install "$WORK/ttf-b"
ls "$DEPS/lib/pkgconfig"
[ -e "$DEPS/lib/pkgconfig/SDL2_ttf.pc" ] || ln -s sdl2_ttf.pc "$DEPS/lib/pkgconfig/SDL2_ttf.pc"

echo "== SDL2_image $IMG_VER (PNG and JPEG only, decoders built in so no extra libraries are needed)"
fetch "https://github.com/libsdl-org/SDL_image/releases/download/release-$IMG_VER/SDL2_image-$IMG_VER.tar.gz" "$WORK/img.tgz"
tar -C "$WORK" -xzf "$WORK/img.tgz"
cmake -S "$WORK/SDL2_image-$IMG_VER" -B "$WORK/img-b" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$DEPS" \
  -DCMAKE_PREFIX_PATH="$DEPS" -DSDL2IMAGE_VENDORED=ON -DSDL2IMAGE_DEPS_SHARED=OFF -DSDL2IMAGE_SAMPLES=OFF \
  -DSDL2IMAGE_PNG=ON -DSDL2IMAGE_JPG=ON -DSDL2IMAGE_AVIF=OFF -DSDL2IMAGE_JXL=OFF -DSDL2IMAGE_TIF=OFF -DSDL2IMAGE_WEBP=OFF
cmake --build "$WORK/img-b" -j"$JOBS"
cmake --install "$WORK/img-b"
ls "$DEPS/lib/pkgconfig"
[ -e "$DEPS/lib/pkgconfig/SDL2_image.pc" ] || ln -s sdl2_image.pc "$DEPS/lib/pkgconfig/SDL2_image.pc"

echo "== FFmpeg $FFMPEG_TAG (audio only)"
fetch "https://codeload.github.com/FFmpeg/FFmpeg/tar.gz/refs/tags/$FFMPEG_TAG" "$WORK/ffmpeg.tgz"
tar -C "$WORK" -xzf "$WORK/ffmpeg.tgz"
cd "$WORK"/FFmpeg-*
./configure --prefix="$DEPS" --enable-shared --disable-static --enable-pic \
  --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-network \
  --disable-autodetect --enable-zlib --disable-everything \
  --enable-swscale --enable-swresample \
  --enable-protocol=file \
  --enable-demuxer=mp3,flac,ogg,wav,aac,mov,ape,asf,matroska,image2,image_jpeg_pipe,image_png_pipe \
  --enable-parser=mpegaudio,flac,vorbis,opus,aac,mjpeg,png \
  --enable-decoder=mp3float,mp3,flac,vorbis,opus,aac,alac,wmav1,wmav2,wmapro,ape,pcm_s16le,pcm_s24le,pcm_s32le,pcm_f32le,pcm_u8,mjpeg,png
make -j"$JOBS"
make install
cd "$SRC"

echo "== DavMP3"
rm -rf build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DDAVMP3_BUNDLED=ON -DDAVMP3_DEPS="$DEPS"
cmake --build build -j"$JOBS"
ctest --test-dir build --output-on-failure

echo "== screenshots"
for size in 640x480 1024x768 1280x720 720x720; do
  SDL_VIDEODRIVER=offscreen DAVMP3_ASSETS="$PWD/assets" DAVMP3_DATA=/tmp/davmp3-ci DAVMP3_LOGDIR=/tmp \
    ./build/davmp3 --screenshots screenshots --size "$size"
done

echo "== package"
rm -rf stage
cmake --install build --prefix stage/ports/davmp3
mv stage/ports/davmp3/DavMP3.sh stage/ports/DavMP3.sh
mkdir -p stage/ports/themes
cp -r themes/. stage/ports/themes/   # every theme; themes/ sits next to the davmp3 folder
mkdir -p stage/ports/visualizers   # visualizer plugins (Lua) are installed here, beside the davmp3 folder
echo "Put visualizer plugin folders here (each holds visualizer.ini, a Lua script and its images). See VISUALIZERS.md." > stage/ports/visualizers/README.txt
mkdir -p stage/ports/davmp3/lib
for pat in 'libavformat.so.*' 'libavcodec.so.*' 'libavutil.so.*' 'libswscale.so.*' 'libswresample.so.*' 'libSDL2_ttf-2.0.so.*' 'libSDL2_image-2.0.so.*'; do
  cp -a "$DEPS"/lib/$pat stage/ports/davmp3/lib/
done
for f in stage/ports/davmp3/lib/*.so.*; do
  [ -L "$f" ] && continue
  strip --strip-unneeded "$f"
  patchelf --set-rpath '$ORIGIN' "$f"   # bundled libraries find each other without LD_LIBRARY_PATH
done
strip --strip-unneeded stage/ports/davmp3/davmp3 stage/ports/davmp3/davmp3d stage/ports/davmp3/davmp3ctl
for b in davmp3 davmp3d davmp3ctl; do patchelf --set-rpath '$ORIGIN/lib' "stage/ports/davmp3/$b"; done  # drop the build-machine path

echo "== checks"
maxver() {  # highest version tag of a prefix needed by the given files
  { readelf -V "$@" 2>/dev/null | grep -oE "$PFX[0-9.]+" || true; } | sed "s/$PFX//" | sort -V | tail -1
}
PFX='GLIBC_'; echo "highest glibc needed:   $(maxver stage/ports/davmp3/davmp3 stage/ports/davmp3/davmp3d stage/ports/davmp3/lib/*.so.* )"
PFX='GLIBCXX_'; echo "highest libstdc++ tag:  $(maxver stage/ports/davmp3/davmp3 stage/ports/davmp3/davmp3d) (static, informational)"
PFX='GLIBC_'; g=$(maxver stage/ports/davmp3/davmp3 stage/ports/davmp3/davmp3d stage/ports/davmp3/lib/*.so.*)
if [ "$(printf '%s\n2.30\n' "$g" | sort -V | tail -1)" != "2.30" ]; then echo "ERROR: needs glibc $g, newer than 2.30"; exit 1; fi
echo "-- libraries the binaries load (bundled ones must resolve from lib/):"
LD_LIBRARY_PATH="$PWD/stage/ports/davmp3/lib" ldd stage/ports/davmp3/davmp3 stage/ports/davmp3/davmp3d | sort -u
echo "-- SDL2 functions used (need these in the device's SDL2; 2.0.12+ and 2.0.18+ flagged):"
nm -D --undefined-only stage/ports/davmp3/davmp3 | awk '/ SDL_/{print $2}' | sort -u | tr '\n' ' '; echo
nm -D --undefined-only stage/ports/davmp3/davmp3 | grep -E ' (SDL_RenderGeometry|SDL_SetTextureScaleMode)$' || true
echo "-- package size:"; du -sh stage/ports; du -sh stage/ports/davmp3/lib
