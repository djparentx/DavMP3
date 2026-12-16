// Saved playlists as M3U8 (UTF-8). Written atomically so a power cut cannot corrupt them.
#pragma once
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace dav {

struct PlaylistEntry {
  std::string path, title, artist;
  int64_t durSec = -1;
};

std::string serializeM3u8(const std::vector<PlaylistEntry>& items);
// baseDir resolves relative entries.
std::vector<PlaylistEntry> parseM3u8(const std::string& text, const std::string& baseDir);

class Playlists {
 public:
  explicit Playlists(std::string dir);
  const std::string& dir() const { return dir_; }
  std::vector<std::string> list();  // names without extension; "Favorites" always first
  bool load(const std::string& name, std::vector<PlaylistEntry>& out);
  bool save(const std::string& name, const std::vector<PlaylistEntry>& items);
  bool rename(const std::string& from, const std::string& to);
  bool remove(const std::string& name);

  // Favorites (Favorites.m3u8)
  bool isFavorite(const std::string& path) const { return favs_.count(path) != 0; }
  bool toggleFavorite(const PlaylistEntry& e, bool* nowFavorite);  // false on write error
  void reloadFavorites();
  static const char* favoritesName() { return "Favorites"; }

 private:
  std::string fileFor(const std::string& name) const;
  std::string dir_;
  std::set<std::string> favs_;
};

}  // namespace dav
