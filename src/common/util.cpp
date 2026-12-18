#include "common/util.h"

#include <fcntl.h>
#include <atomic>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cstdarg>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

namespace dav {

static std::string envOr(const char* k, const std::string& def) {
  const char* v = getenv(k);
  return (v && *v) ? v : def;
}

std::string homeDir() { return envOr("HOME", "/home/ark"); }
std::string dataDir() { return envOr("DAVMP3_DATA", homeDir() + "/.local/share/DavMP3"); }
std::string cacheDir() { return envOr("DAVMP3_CACHE", homeDir() + "/.cache/DavMP3"); }

std::string exeDir() {
  char buf[4096];
  ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string p = buf;
  size_t s = p.rfind('/');
  return s == std::string::npos ? "." : p.substr(0, s);
}

std::string assetDir() {
  std::string e = envOr("DAVMP3_ASSETS", "");
  if (!e.empty()) return e;
  std::string d = exeDir();
  for (const char* rel : {"/assets", "/../assets", "/../../assets"})
    if (fileExists(d + rel + "/fonts/PixelOperator.ttf")) return d + rel;
  return d + "/assets";
}

std::string sockPath() { return envOr("DAVMP3_SOCK", "/tmp/davmp3d-" + std::to_string(getuid()) + ".sock"); }

std::string logDir() {
  std::string e = envOr("DAVMP3_LOGDIR", "");
  if (!e.empty()) return e;
  std::string d = exeDir();
  if (access(d.c_str(), W_OK) == 0) return d;
  return dataDir();
}

std::string backlightDir() { return envOr("DAVMP3_BACKLIGHT", "/sys/class/backlight/backlight"); }

bool mkdirs(const std::string& path) {
  if (path.empty()) return false;
  std::string cur;
  for (size_t i = 0; i <= path.size(); i++) {
    if (i == path.size() || path[i] == '/') {
      if (!cur.empty()) {
        if (mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) return false;
      }
    }
    if (i < path.size()) cur += path[i];
  }
  return true;
}

bool fileExists(const std::string& path) {
  struct stat st;
  return stat(path.c_str(), &st) == 0;
}

bool readFile(const std::string& path, std::string& out) {
  FILE* f = fopen(path.c_str(), "rb");
  if (!f) return false;
  out.clear();
  char buf[8192];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
  fclose(f);
  return true;
}

// Write to <path>.tmp, fsync, rename: a power cut leaves the old file or the new one.
bool writeFileAtomic(const std::string& path, const std::string& data) {
  std::string tmp = path + ".tmp";
  int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return false;
  size_t off = 0;
  while (off < data.size()) {
    ssize_t n = write(fd, data.data() + off, data.size() - off);
    if (n <= 0) {
      close(fd);
      unlink(tmp.c_str());
      return false;
    }
    off += (size_t)n;
  }
  fsync(fd);
  close(fd);
  if (rename(tmp.c_str(), path.c_str()) != 0) {
    unlink(tmp.c_str());
    return false;
  }
  return true;
}

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (;;) {
    size_t p = s.find(sep, start);
    if (p == std::string::npos) {
      out.push_back(s.substr(start));
      break;
    }
    out.push_back(s.substr(start, p - start));
    start = p + 1;
  }
  return out;
}

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

std::string lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

std::string sanitize(std::string s) {
  for (auto& c : s)
    if (c == '\t' || c == '\n' || c == '\r') c = ' ';
  return s;
}

std::string fmtTime(int64_t ms) {
  if (ms < 0) ms = 0;
  int64_t s = ms / 1000;
  char b[32];
  snprintf(b, sizeof(b), "%02d:%02d", (int)(s / 60), (int)(s % 60));
  return b;
}

int64_t nowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// ---- INI ----
bool Ini::load(const std::string& path) {
  std::string txt;
  if (!readFile(path, txt)) return false;
  for (auto& line : split(txt, '\n')) {
    std::string l = trim(line);
    if (l.empty() || l[0] == '#' || l[0] == ';') continue;
    size_t eq = l.find('=');
    if (eq == std::string::npos) continue;
    m_[trim(l.substr(0, eq))] = trim(l.substr(eq + 1));
  }
  return true;
}

bool Ini::save(const std::string& path) const {
  std::string out = "# DavMP3\n";
  for (auto& kv : m_) out += kv.first + "=" + kv.second + "\n";
  return writeFileAtomic(path, out);
}

std::string Ini::get(const std::string& k, const std::string& def) const {
  auto it = m_.find(k);
  return it == m_.end() ? def : it->second;
}
int Ini::getInt(const std::string& k, int def) const {
  auto it = m_.find(k);
  if (it == m_.end() || it->second.empty()) return def;
  return atoi(it->second.c_str());
}
bool Ini::getBool(const std::string& k, bool def) const {
  auto it = m_.find(k);
  if (it == m_.end()) return def;
  std::string v = lower(it->second);
  return v == "1" || v == "true" || v == "on" || v == "yes";
}

// ---- logging ----
static FILE* g_log = nullptr;
static std::mutex g_logMu;
static std::string g_logPath;
static std::atomic<bool> g_logOn{false};  // logging is off until switched on

void logOpen(const std::string& file) {
  std::lock_guard<std::mutex> l(g_logMu);
  if (g_log) fclose(g_log);
  g_log = nullptr;
  g_logPath = file;
  if (g_logOn) g_log = fopen(file.c_str(), "a");
}

void logEnable(bool on) {
  std::lock_guard<std::mutex> l(g_logMu);
  g_logOn = on;
  if (on && !g_log && !g_logPath.empty()) g_log = fopen(g_logPath.c_str(), "a");
  if (!on && g_log) { fclose(g_log); g_log = nullptr; }
}

bool logEnabled() { return g_logOn; }

void logf(const char* fmt, ...) {
  if (!g_logOn) return;
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  time_t t = time(nullptr);
  struct tm tmv;
  localtime_r(&t, &tmv);
  char ts[32];
  strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmv);
  std::lock_guard<std::mutex> l(g_logMu);
  if (g_log) {
    fprintf(g_log, "%s %s\n", ts, msg);
    fflush(g_log);
  }
  fprintf(stderr, "%s %s\n", ts, msg);
}

// ---- backlight ----
static std::string prevFile() { return "/tmp/davmp3-brightness-" + std::to_string(getuid()); }

bool screenOff() {
  std::string dir = backlightDir();
  std::string cur;
  if (!readFile(dir + "/brightness", cur)) return false;
  cur = trim(cur);
  if (cur != "0") writeFileAtomic(prevFile(), cur);  // do not remember 0 as the "on" level
  FILE* f = fopen((dir + "/brightness").c_str(), "w");
  if (!f) return false;
  fputs("0", f);
  fclose(f);
  return true;
}

bool screenOn() {
  std::string dir = backlightDir();
  std::string prev, mx;
  if (!readFile(prevFile(), prev) || trim(prev).empty() || trim(prev) == "0") {
    readFile(dir + "/max_brightness", mx);
    prev = mx.empty() ? "80" : trim(mx);
  }
  FILE* f = fopen((dir + "/brightness").c_str(), "w");
  if (!f) return false;
  fputs(trim(prev).c_str(), f);
  fclose(f);
  return true;
}

bool dimBacklight(std::string& original, int byPercent) {
  std::string path = backlightDir() + "/brightness", cur;
  if (!readFile(path, cur)) return false;
  int v = atoi(trim(cur).c_str());
  if (v <= 1) return false;  // already off or at the lowest level
  FILE* f = fopen(path.c_str(), "w");
  if (!f) return false;
  fputs(std::to_string(std::max(1, v * (100 - std::max(0, std::min(95, byPercent))) / 100)).c_str(), f);
  fclose(f);
  original = std::to_string(v);
  return true;
}

bool restoreBacklight(const std::string& original) {
  FILE* f = fopen((backlightDir() + "/brightness").c_str(), "w");
  if (!f) return false;
  fputs(original.c_str(), f);
  fclose(f);
  return true;
}

bool screenIsOff() {
  std::string cur;
  if (!readFile(backlightDir() + "/brightness", cur)) return false;
  return trim(cur) == "0";
}

}  // namespace dav
