// Minimal PNG writer (zlib) for CI screenshots.
#include <zlib.h>

#include <cstdio>
#include <vector>

#include "ui/app.h"

namespace dav {

static void be32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back(x >> 24);
  v.push_back(x >> 16);
  v.push_back(x >> 8);
  v.push_back(x);
}

static void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> hdr;
  be32(hdr, (uint32_t)data.size());
  fwrite(hdr.data(), 1, 4, f);
  fwrite(type, 1, 4, f);
  if (!data.empty()) fwrite(data.data(), 1, data.size(), f);
  uLong crc = crc32(0, (const Bytef*)type, 4);
  if (!data.empty()) crc = crc32(crc, data.data(), (uInt)data.size());
  std::vector<uint8_t> c;
  be32(c, (uint32_t)crc);
  fwrite(c.data(), 1, 4, f);
}

bool savePng(const std::string& path, const uint8_t* rgba, int w, int h) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) return false;
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr;
  be32(ihdr, (uint32_t)w);
  be32(ihdr, (uint32_t)h);
  ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});  // 8-bit RGBA
  chunk(f, "IHDR", ihdr);
  std::vector<uint8_t> raw;
  raw.reserve((size_t)h * (w * 4 + 1));
  for (int y = 0; y < h; y++) {
    raw.push_back(0);
    raw.insert(raw.end(), rgba + (size_t)y * w * 4, rgba + (size_t)(y + 1) * w * 4);
  }
  uLongf cl = compressBound((uLong)raw.size());
  std::vector<uint8_t> comp(cl);
  compress2(comp.data(), &cl, raw.data(), (uLong)raw.size(), 6);
  comp.resize(cl);
  chunk(f, "IDAT", comp);
  chunk(f, "IEND", {});
  fclose(f);
  return true;
}

}  // namespace dav
