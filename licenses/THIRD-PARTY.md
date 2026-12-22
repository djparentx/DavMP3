# Third-party licenses

DavMP3's own code is CC BY-NC-ND 4.0 (see `LICENSE`); the launcher scripts are CC0 1.0. The
parts below are not covered by that license and keep their own.

| Part | Where | License | Text |
|---|---|---|---|
| FFmpeg 7.1 (libavformat, libavcodec, libavutil, libswscale, libswresample) | Used from the system in the standard and Ports builds. Shipped in `davmp3/lib/` in the compatibility build (built without any GPL or nonfree parts) | LGPL 2.1 or later | `LGPL-2.1-or-later.txt` |
| SDL2 | Used from the system, not shipped | zlib | `Zlib.txt` |
| SDL2_ttf 2.22 | Used from the system; shipped in `davmp3/lib/` in the compatibility build | zlib | `Zlib.txt` |
| FreeType | Built into the SDL2_ttf shipped in the compatibility build | FreeType License (FTL) | `FTL.txt` |
| SQLite | Used from the system; built into the compatibility build | Public domain | none needed |
| Lua 5.4 | `third_party/lua/`, built into `davmp3` (runs visualizer plugin scripts) | MIT | `Lua-MIT.txt` |
| Pixel Operator fonts | `assets/fonts/` | CC0 1.0 | `CC0-1.0.txt` and `assets/fonts/LICENSE-PixelOperator-CC0.txt` |
| M PLUS Rounded 1c, Noto Sans CJK subsets | `assets/fonts/` | SIL OFL 1.1 | `assets/fonts/OFL-1.1.txt` |

## FFmpeg (LGPL) notes

- FFmpeg is linked dynamically. In the compatibility build the libraries are plain `.so` files
  in `davmp3/lib/` and can be replaced with your own build of a compatible FFmpeg (same
  major versions): copy your `libav*.so` and `libsw*.so` over them.
- Source code of the shipped FFmpeg: https://ffmpeg.org/ (release 7.1, git tag `n7.1` at
  https://github.com/FFmpeg/FFmpeg). The exact configure options are in `dist/compat/build.sh`
  of the compatibility-build branch of this repository.
- The `zlib` and `FTL` texts are the SPDX templates; the original copyright notices of
  those projects apply (SDL2_ttf: Sam Lantinga and contributors, https://libsdl.org;
  FreeType: The FreeType Project, https://freetype.org).
