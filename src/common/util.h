// Small shared helpers: paths, files, strings, INI, logging, engine client.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dav {

constexpr int kRate = 44100;  // fixed engine output rate

// ---- paths ----
std::string homeDir();
std::string dataDir();      // ~/.local/share/DavMP3 (env DAVMP3_DATA overrides)
std::string cacheDir();     // art cache
std::string exeDir();       // directory of the running executable
std::string assetDir();     // fonts etc.
std::string sockPath();     // engine socket (env DAVMP3_SOCK overrides)
std::string logDir();       // exeDir if writable, else dataDir
std::string backlightDir(); // /sys/class/backlight/backlight

// ---- files ----
bool mkdirs(const std::string& path);
bool readFile(const std::string& path, std::string& out);
bool writeFileAtomic(const std::string& path, const std::string& data);
bool fileExists(const std::string& path);

// ---- strings ----
std::vector<std::string> split(const std::string& s, char sep);
std::string trim(const std::string& s);
std::string lower(std::string s);
std::string sanitize(std::string s);  // tabs/newlines -> spaces (protocol safe)
std::string fmtTime(int64_t ms);      // mm:ss
int64_t nowMs();                      // monotonic

// ---- INI (flat key=value, '#' comments) ----
class Ini {
 public:
  bool load(const std::string& path);
  bool save(const std::string& path) const;
  std::string get(const std::string& k, const std::string& def = "") const;
  int getInt(const std::string& k, int def) const;
  bool getBool(const std::string& k, bool def) const;
  void set(const std::string& k, const std::string& v) { m_[k] = v; }
  void setInt(const std::string& k, int v) { m_[k] = std::to_string(v); }
  void setBool(const std::string& k, bool v) { m_[k] = v ? "1" : "0"; }
  bool has(const std::string& k) const { return m_.count(k) != 0; }
  const std::map<std::string, std::string>& all() const { return m_; }

 private:
  std::map<std::string, std::string> m_;
};

// ---- logging ----
void logOpen(const std::string& file);  // sets the log file; nothing is written until logEnable(true)
void logEnable(bool on);                // settings.ini "logging" (default off)
bool logEnabled();
void logf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// ---- backlight (screen off needs no root: brightness is group-writable) ----
bool screenOff();   // remembers brightness, writes 0
bool screenOn();    // restores remembered brightness
bool screenIsOff();
bool dimBacklight(std::string& original, int byPercent = 50);  // lowers the brightness by byPercent, returns the old one
bool restoreBacklight(const std::string& original);  // writes it back

// ---- engine client (used by UI and davmp3ctl) ----
class EngineClient {
 public:
  ~EngineClient();
  bool connectNow();                       // false if no engine is listening
  bool connected() const { return fd_ >= 0; }
  void close();
  // Sends one command; fills `lines` with every reply line (last is OK.../ERR...).
  bool cmd(const std::string& line, std::vector<std::string>* lines = nullptr, int timeoutMs = 1500);
  // Convenience: returns key=value fields of an OK reply.
  static std::map<std::string, std::string> fields(const std::string& okLine);

 private:
  int fd_ = -1;
  std::string buf_;
};

// Starts davmp3d (next to this executable) if nobody is listening, then connects.
bool ensureEngine(EngineClient& c);

}  // namespace dav
