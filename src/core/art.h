// Album art: embedded picture first, then cover/folder images; decoded with FFmpeg (no SDL_image).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace dav {

// Returns a readable image file for a track's artwork ("" if none). Embedded art is
// extracted once into the cache directory, keyed by folder+album.
std::string artFileFor(const std::string& trackPath, const std::string& album);

// Decodes any image FFmpeg understands to RGBA, scaled to fit inside maxW x maxH.
bool decodeImage(const std::string& file, int maxW, int maxH, std::vector<uint8_t>& rgba, int& w, int& h);

}  // namespace dav
