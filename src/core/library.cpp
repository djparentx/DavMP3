#include "core/library.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}
#include <sqlite3.h>
#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <set>

#include "common/util.h"

namespace fs = std::filesystem;

namespace dav {

static const char* kExts[] = {".mp3", ".flac", ".ogg", ".opus", ".wav", ".aac", ".m4a"};

bool isAudioFile(const std::string& path) {
  std::string ext = lower(fs::path(path).extension().string());
  for (auto e : kExts)
    if (ext == e) return true;
  return false;
}

static std::string tag(AVDictionary* a, AVDictionary* b, const char* key) {
  for (AVDictionary* d : {a, b}) {
    if (!d) continue;
    AVDictionaryEntry* e = av_dict_get(d, key, nullptr, 0);  // case-insensitive
    if (e && e->value && *e->value) return trim(e->value);
  }
  return "";
}

static int leadingInt(const std::string& s) { return atoi(s.c_str()); }

bool readTags(const std::string& path, Track& t) {
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return false;
  avformat_find_stream_info(fmt, nullptr);
  int si = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  if (si < 0) {
    avformat_close_input(&fmt);
    return false;
  }
  AVDictionary* sm = fmt->streams[si]->metadata;  // Ogg/FLAC keep tags here
  AVDictionary* fm = fmt->metadata;
  t.path = path;
  t.title = tag(fm, sm, "title");
  t.artist = tag(fm, sm, "artist");
  t.album = tag(fm, sm, "album");
  t.albumArtist = tag(fm, sm, "album_artist");
  if (t.albumArtist.empty()) t.albumArtist = tag(fm, sm, "albumartist");
  t.genre = tag(fm, sm, "genre");
  t.trackNo = leadingInt(tag(fm, sm, "track"));
  t.discNo = leadingInt(tag(fm, sm, "disc"));
  t.year = leadingInt(tag(fm, sm, "date"));
  if (!t.year) t.year = leadingInt(tag(fm, sm, "year"));
  t.durMs = fmt->duration > 0 ? fmt->duration / 1000 : 0;
  avformat_close_input(&fmt);
  if (t.title.empty()) t.title = fs::path(path).stem().string();
  if (t.artist.empty()) t.artist = t.albumArtist.empty() ? "Unknown Artist" : t.albumArtist;
  if (t.album.empty()) t.album = "Unknown Album";
  if (t.albumArtist.empty()) t.albumArtist = t.artist;
  return true;
}

// ---- sqlite helpers ----
namespace {
struct Stmt {
  sqlite3_stmt* s = nullptr;
  Stmt(sqlite3* db, const std::string& sql) { sqlite3_prepare_v2(db, sql.c_str(), -1, &s, nullptr); }
  ~Stmt() { sqlite3_finalize(s); }
  void bind(int i, const std::string& v) { sqlite3_bind_text(s, i, v.c_str(), -1, SQLITE_TRANSIENT); }
  void bind(int i, int64_t v) { sqlite3_bind_int64(s, i, v); }
  bool step() { return sqlite3_step(s) == SQLITE_ROW; }
  std::string str(int c) { auto p = sqlite3_column_text(s, c); return p ? (const char*)p : ""; }
  int64_t i64(int c) { return sqlite3_column_int64(s, c); }
};

Track rowToTrack(Stmt& s) {
  Track t;
  t.id = s.i64(0);
  t.path = s.str(1);
  t.title = s.str(2);
  t.artist = s.str(3);
  t.album = s.str(4);
  t.albumArtist = s.str(5);
  t.genre = s.str(6);
  t.trackNo = (int)s.i64(7);
  t.discNo = (int)s.i64(8);
  t.year = (int)s.i64(9);
  t.durMs = s.i64(10);
  return t;
}
const char* kCols = "id,path,title,artist,album,albumartist,genre,trackno,discno,year,dur_ms";
}  // namespace

Library::~Library() {
  if (db_) sqlite3_close(db_);
}

bool Library::open(const std::string& dbPath) {
  mkdirs(fs::path(dbPath).parent_path().string());
  if (sqlite3_open(dbPath.c_str(), &db_) != SQLITE_OK) return false;
  sqlite3_busy_timeout(db_, 2000);
  const char* schema =
      "PRAGMA synchronous=NORMAL;"
      "CREATE TABLE IF NOT EXISTS tracks("
      " id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, mtime INTEGER, size INTEGER,"
      " title TEXT, artist TEXT, album TEXT, albumartist TEXT, genre TEXT,"
      " trackno INTEGER, discno INTEGER, year INTEGER, dur_ms INTEGER);"
      "CREATE INDEX IF NOT EXISTS idx_artist ON tracks(artist COLLATE NOCASE);"
      "CREATE INDEX IF NOT EXISTS idx_album ON tracks(album COLLATE NOCASE);";
  return sqlite3_exec(db_, schema, nullptr, nullptr, nullptr) == SQLITE_OK;
}

ScanStats Library::scan(const std::string& musicDir, bool full, const std::function<void(int, int)>& progress,
                        const std::atomic<bool>* cancel) {
  ScanStats st;
  struct F { std::string path; int64_t mtime, size; };
  std::vector<F> files;
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(musicDir, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (cancel && cancel->load()) return st;
    if (!it->is_regular_file(ec) || !isAudioFile(it->path().string())) continue;
    struct stat sb;
    if (stat(it->path().c_str(), &sb) != 0) continue;
    files.push_back({it->path().string(), (int64_t)sb.st_mtime, (int64_t)sb.st_size});
  }
  st.total = (int)files.size();

  std::set<std::string> seen;
  sqlite3_exec(db_, "BEGIN", nullptr, nullptr, nullptr);
  int done = 0;
  for (auto& f : files) {
    if (cancel && cancel->load()) break;
    seen.insert(f.path);
    bool known = false, changed = true;
    {
      Stmt q(db_, "SELECT mtime,size FROM tracks WHERE path=?");
      q.bind(1, f.path);
      if (q.step()) {
        known = true;
        changed = full || q.i64(0) != f.mtime || q.i64(1) != f.size;
      }
    }
    if (changed) {
      Track t;
      if (readTags(f.path, t)) {
        Stmt u(db_,
               "INSERT INTO tracks(path,mtime,size,title,artist,album,albumartist,genre,trackno,discno,year,dur_ms)"
               " VALUES(?,?,?,?,?,?,?,?,?,?,?,?)"
               " ON CONFLICT(path) DO UPDATE SET mtime=excluded.mtime,size=excluded.size,title=excluded.title,"
               "artist=excluded.artist,album=excluded.album,albumartist=excluded.albumartist,genre=excluded.genre,"
               "trackno=excluded.trackno,discno=excluded.discno,year=excluded.year,dur_ms=excluded.dur_ms");
        u.bind(1, f.path);
        u.bind(2, f.mtime);
        u.bind(3, f.size);
        u.bind(4, t.title);
        u.bind(5, t.artist);
        u.bind(6, t.album);
        u.bind(7, t.albumArtist);
        u.bind(8, t.genre);
        u.bind(9, (int64_t)t.trackNo);
        u.bind(10, (int64_t)t.discNo);
        u.bind(11, (int64_t)t.year);
        u.bind(12, t.durMs);
        u.step();
        known ? st.updated++ : st.added++;
      } else {
        st.failed++;
        logf("scan: cannot read %s", f.path.c_str());
      }
    }
    if (progress && (++done % 25 == 0 || done == st.total)) progress(done, st.total);
  }
  if (!(cancel && cancel->load())) {  // drop rows whose files are gone
    std::vector<std::string> gone;
    {
      Stmt q(db_, "SELECT path FROM tracks");
      while (q.step()) {
        std::string p = q.str(0);
        if (!seen.count(p)) gone.push_back(p);
      }
    }
    for (auto& p : gone) {
      Stmt d(db_, "DELETE FROM tracks WHERE path=?");
      d.bind(1, p);
      d.step();
      st.removed++;
    }
  }
  sqlite3_exec(db_, "COMMIT", nullptr, nullptr, nullptr);
  return st;
}

const char* orderClause(SortBy by) {
  switch (by) {
    case SortBy::Title: return "title COLLATE NOCASE, artist COLLATE NOCASE";
    case SortBy::Artist: return "artist COLLATE NOCASE, album COLLATE NOCASE, discno, trackno, title COLLATE NOCASE";
    case SortBy::Album: return "album COLLATE NOCASE, discno, trackno, title COLLATE NOCASE";
    case SortBy::TrackNo: return "trackno, title COLLATE NOCASE";
  }
  return "title";
}

std::vector<Track> Library::query(const std::string& where, const std::vector<std::string>& args, const std::string& order) {
  std::string sql = std::string("SELECT ") + kCols + " FROM tracks " + (where.empty() ? "" : "WHERE " + where) + " ORDER BY " + order;
  Stmt s(db_, sql);
  for (size_t i = 0; i < args.size(); i++) s.bind((int)i + 1, args[i]);
  std::vector<Track> out;
  while (s.step()) out.push_back(rowToTrack(s));
  return out;
}

int Library::trackCount() {
  Stmt s(db_, "SELECT COUNT(*) FROM tracks");
  return s.step() ? (int)s.i64(0) : 0;
}

std::vector<Track> Library::tracks(SortBy by) { return query("", {}, orderClause(by)); }

std::vector<ArtistRow> Library::artists() {
  Stmt s(db_, "SELECT artist, COUNT(DISTINCT album), COUNT(*) FROM tracks GROUP BY artist COLLATE NOCASE ORDER BY artist COLLATE NOCASE");
  std::vector<ArtistRow> out;
  while (s.step()) out.push_back({s.str(0), (int)s.i64(1), (int)s.i64(2)});
  return out;
}

std::vector<AlbumRow> Library::albums(const std::string& artist) {
  std::string sql = "SELECT album, albumartist, COUNT(*), MIN(id) FROM tracks ";
  if (!artist.empty()) sql += "WHERE artist=? COLLATE NOCASE OR albumartist=? COLLATE NOCASE ";
  sql += "GROUP BY album COLLATE NOCASE, albumartist COLLATE NOCASE ORDER BY album COLLATE NOCASE";
  Stmt s(db_, sql);
  if (!artist.empty()) {
    s.bind(1, artist);
    s.bind(2, artist);
  }
  std::vector<AlbumRow> out;
  while (s.step()) out.push_back({s.str(0), s.str(1), (int)s.i64(2), s.i64(3)});
  return out;
}

std::vector<Track> Library::tracksByAlbum(const std::string& album, const std::string& artist) {
  if (artist.empty()) return query("album=? COLLATE NOCASE", {album}, "discno, trackno, title COLLATE NOCASE");
  return query("album=? COLLATE NOCASE AND albumartist=? COLLATE NOCASE", {album, artist}, "discno, trackno, title COLLATE NOCASE");
}

std::vector<Track> Library::tracksByArtist(const std::string& artist) {
  return query("artist=? COLLATE NOCASE", {artist}, orderClause(SortBy::Artist));
}

std::vector<Track> Library::search(const std::string& q, SortBy by) {
  std::string like = "%" + q + "%";
  return query("title LIKE ? OR artist LIKE ? OR album LIKE ?", {like, like, like}, orderClause(by));
}

std::vector<DirEntry> Library::listDir(const std::string& dirIn) {
  std::string dir = dirIn;
  while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
  std::string prefix = dir + "/";
  std::set<std::string> subdirs;
  std::vector<DirEntry> files;
  Stmt s(db_, std::string("SELECT ") + kCols + " FROM tracks WHERE substr(path,1,?)=? ORDER BY path COLLATE NOCASE");
  s.bind(1, (int64_t)prefix.size());
  s.bind(2, prefix);
  while (s.step()) {
    Track t = rowToTrack(s);
    std::string rest = t.path.substr(prefix.size());
    size_t slash = rest.find('/');
    if (slash == std::string::npos) {
      DirEntry e;
      e.name = rest;
      e.track = t;
      files.push_back(e);
    } else {
      subdirs.insert(rest.substr(0, slash));
    }
  }
  std::vector<DirEntry> out;
  for (auto& d : subdirs) {
    DirEntry e;
    e.name = d;
    e.isDir = true;
    out.push_back(e);
  }
  std::sort(out.begin(), out.end(), [](const DirEntry& a, const DirEntry& b) { return lower(a.name) < lower(b.name); });
  out.insert(out.end(), files.begin(), files.end());
  return out;
}

std::vector<Track> Library::tracksUnder(const std::string& dirIn) {
  std::string dir = dirIn;
  while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
  std::string prefix = dir + "/";
  Stmt s(db_, std::string("SELECT ") + kCols + " FROM tracks WHERE substr(path,1,?)=? ORDER BY path COLLATE NOCASE");
  s.bind(1, (int64_t)prefix.size());
  s.bind(2, prefix);
  std::vector<Track> out;
  while (s.step()) out.push_back(rowToTrack(s));
  return out;
}

bool Library::trackByPath(const std::string& path, Track& out) {
  auto v = query("path=?", {path}, "id");
  if (v.empty()) return false;
  out = v[0];
  return true;
}

bool Library::trackById(int64_t id, Track& out) {
  auto v = query("id=?", {std::to_string(id)}, "id");
  if (v.empty()) return false;
  out = v[0];
  return true;
}

}  // namespace dav
