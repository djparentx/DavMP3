// Music library: recursive scan, FFmpeg tag reading, SQLite storage and queries.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct sqlite3;

namespace dav {

struct Track {
  int64_t id = 0;
  std::string path, title, artist, album, albumArtist, genre;
  int trackNo = 0, discNo = 0, year = 0;
  int64_t durMs = 0;
};

struct ArtistRow { std::string artist; int albums = 0, tracks = 0; };
struct AlbumRow { std::string album, artist; int tracks = 0; int64_t firstTrackId = 0; };
struct DirEntry { std::string name; bool isDir = false; Track track; };

enum class SortBy { Title, Artist, Album, TrackNo };

struct ScanStats { int added = 0, updated = 0, removed = 0, total = 0, failed = 0; };

// Read tags + duration with FFmpeg (ID3v1/v2, Vorbis comments, MP4 atoms...).
bool readTags(const std::string& path, Track& out);
bool isAudioFile(const std::string& path);

class Library {
 public:
  ~Library();
  bool open(const std::string& dbPath);
  // full=true re-reads every file; otherwise only new/changed ones (size+mtime) are read.
  ScanStats scan(const std::string& musicDir, bool full, const std::function<void(int done, int total)>& progress = {},
                 const std::atomic<bool>* cancel = nullptr);
  int trackCount();
  std::vector<Track> tracks(SortBy by = SortBy::Title);
  std::vector<ArtistRow> artists();
  std::vector<AlbumRow> albums(const std::string& artist = "");
  std::vector<Track> tracksByAlbum(const std::string& album, const std::string& artist);
  std::vector<Track> tracksByArtist(const std::string& artist);
  std::vector<Track> search(const std::string& query, SortBy by = SortBy::Title);
  std::vector<DirEntry> listDir(const std::string& dir);  // subfolders (with tracks below) + tracks
  std::vector<Track> tracksUnder(const std::string& dir);  // recursive, ordered by path
  bool trackByPath(const std::string& path, Track& out);
  bool trackById(int64_t id, Track& out);

 private:
  std::vector<Track> query(const std::string& where, const std::vector<std::string>& args, const std::string& order);
  sqlite3* db_ = nullptr;
};

const char* orderClause(SortBy by);

}  // namespace dav
