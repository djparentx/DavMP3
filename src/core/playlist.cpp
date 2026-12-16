#include "core/playlist.h"

#include <unistd.h>

#include <algorithm>
#include <filesystem>

#include "common/util.h"

namespace fs = std::filesystem;

namespace dav {

std::string serializeM3u8(const std::vector<PlaylistEntry>& items) {
  std::string o = "#EXTM3U\n";
  for (auto& e : items) {
    std::string label = e.artist.empty() ? e.title : e.artist + " - " + e.title;
    o += "#EXTINF:" + std::to_string(e.durSec) + "," + sanitize(label) + "\n";
    o += sanitize(e.path) + "\n";
  }
  return o;
}

std::vector<PlaylistEntry> parseM3u8(const std::string& text, const std::string& baseDir) {
  std::vector<PlaylistEntry> out;
  PlaylistEntry pending;
  bool have = false;
  std::string t = text;
  if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t.erase(0, 3);  // BOM
  for (auto& raw : split(t, '\n')) {
    std::string l = raw;
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    if (l.empty()) continue;
    if (l.compare(0, 8, "#EXTINF:") == 0) {
      pending = PlaylistEntry();
      size_t comma = l.find(',');
      pending.durSec = atoll(l.c_str() + 8);
      if (comma != std::string::npos) {
        std::string label = l.substr(comma + 1);
        size_t dash = label.find(" - ");
        if (dash != std::string::npos) {
          pending.artist = label.substr(0, dash);
          pending.title = label.substr(dash + 3);
        } else {
          pending.title = label;
        }
      }
      have = true;
      continue;
    }
    if (l[0] == '#') continue;
    PlaylistEntry e = have ? pending : PlaylistEntry();
    have = false;
    e.path = l[0] == '/' ? l : (fs::path(baseDir) / l).lexically_normal().string();
    out.push_back(e);
  }
  return out;
}

Playlists::Playlists(std::string dir) : dir_(std::move(dir)) {
  mkdirs(dir_);
  reloadFavorites();
}

std::string Playlists::fileFor(const std::string& name) const {
  std::string base = dir_ + "/" + name;
  if (fileExists(base + ".m3u8")) return base + ".m3u8";
  if (fileExists(base + ".m3u")) return base + ".m3u";
  return base + ".m3u8";
}

std::vector<std::string> Playlists::list() {
  std::vector<std::string> names;
  std::error_code ec;
  for (auto& e : fs::directory_iterator(dir_, ec)) {
    std::string ext = lower(e.path().extension().string());
    if (ext != ".m3u8" && ext != ".m3u") continue;
    std::string n = e.path().stem().string();
    if (n != favoritesName() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
  }
  std::sort(names.begin(), names.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
  names.insert(names.begin(), favoritesName());
  return names;
}

bool Playlists::load(const std::string& name, std::vector<PlaylistEntry>& out) {
  std::string txt;
  std::string f = fileFor(name);
  if (!readFile(f, txt)) {
    out.clear();
    return name == favoritesName();  // Favorites exists virtually before the first favourite
  }
  out = parseM3u8(txt, dir_);
  return true;
}

bool Playlists::save(const std::string& name, const std::vector<PlaylistEntry>& items) {
  if (name.empty() || name.find('/') != std::string::npos) return false;
  mkdirs(dir_);
  bool r = writeFileAtomic(dir_ + "/" + name + ".m3u8", serializeM3u8(items));
  if (r && name == favoritesName()) reloadFavorites();
  return r;
}

bool Playlists::rename(const std::string& from, const std::string& to) {
  if (from == favoritesName() || to.empty() || to.find('/') != std::string::npos) return false;
  std::string src = fileFor(from);
  std::string dst = dir_ + "/" + to + ".m3u8";
  if (fileExists(dst)) return false;
  return ::rename(src.c_str(), dst.c_str()) == 0;
}

bool Playlists::remove(const std::string& name) {
  if (name == favoritesName()) return false;
  return unlink(fileFor(name).c_str()) == 0;
}

void Playlists::reloadFavorites() {
  favs_.clear();
  std::vector<PlaylistEntry> v;
  if (load(favoritesName(), v))
    for (auto& e : v) favs_.insert(e.path);
}

bool Playlists::toggleFavorite(const PlaylistEntry& e, bool* nowFav) {
  std::vector<PlaylistEntry> v;
  load(favoritesName(), v);
  auto it = std::find_if(v.begin(), v.end(), [&](const PlaylistEntry& x) { return x.path == e.path; });
  bool add = it == v.end();
  if (add) v.push_back(e);
  else v.erase(it);
  if (!save(favoritesName(), v)) return false;
  if (nowFav) *nowFav = add;
  return true;
}

}  // namespace dav
