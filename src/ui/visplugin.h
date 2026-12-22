// Visualizer plugins: a folder under visualizers/ holding plugin.lua and the images and fonts it uses.
// The player is only the host: the script does all the drawing through the small `dav` API (see VISUALIZERS.md).
// The script runs in a sandbox (base, string, table, math, utf8 only; no io/os/debug; files only from its own folder;
// memory and instruction limits). A script that fails is logged and the plugin is skipped (the built-in spectrum shows).
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>

#include <map>
#include <string>
#include <vector>

#include "common/util.h"
#include "ui/gfx.h"

struct lua_State;

namespace dav {

class VisPlugin {
 public:
  ~VisPlugin();
  // Runs <dir>/plugin.lua's top level (it returns the plugin table, with its name); false = missing or unusable.
  bool open(const std::string& dir);
  bool ok() const { return L_ != nullptr && !failed_; }
  const std::string& name() const { return name_; }

  // Menu rows the plugin offers under Visualization (script: P.options = {{key=, title=, values={...}}}).
  struct Option { std::string key, title, icon; std::vector<std::string> values; };  // icon: disc (default), list, note, bars
  int optionCount() const { return (int)opts_.size(); }
  const Option& option(int i) const { return opts_[(size_t)i]; }
  void setOption(const std::string& key, const std::string& value) { optVal_[key] = value; }
  void setPastel(bool on) { pastel_ = on; }  // the "Visualizer Colour" setting

  // Buttons of the full screen (script: P.buttons = {"prev","play","pause","next"}, P.default_focus).
  int buttonCount() const { return (int)buttons_.size(); }
  int defaultFocus() const { return defFocus_; }

  // Stick seek on the full screen (script: P.seek_step_ms, seek_ramp_ms, seek_max_ms, seek_delay_ms, seek_rate_ms).
  struct Seek { int stepMs = 1000, rampMs = 1500, maxMs = 60000, delayMs = 380, rateMs = 80; };
  const Seek& seek() const { return seek_; }
  const std::string& action(int i) const { return buttons_[(size_t)i]; }

  // What the player knows about the track; the script builds its label from it.
  struct Track { std::string artist, title, source; };
  // The full screen drawn into `box`. spin: 1 normal, 0 still, negative = reverse; left/right: levels 0..255.
  void draw(Gfx& g, R box, const Track& t, float spin, bool playing, int left, int right, int focus, int64_t nowMs);
  // The full screen has just been opened (or switched to): calls the script's optional on_open(options).
  void opened();
  // The small version in `box` (main view); false = the plugin has none.
  bool drawBar(Gfx& g, R box, int left, int right, int64_t nowMs);

 private:
  friend struct LuaApi;
  struct Img { SDL_Texture* t = nullptr; int w = 0, h = 0; };
  struct Anim { std::vector<SDL_Texture*> frames; std::vector<int> delays; int w = 0, h = 0, total = 1; };
  struct TextTex { SDL_Texture* t = nullptr; int w = 0, h = 0; };

  bool call(const char* fn, int nargs, int nres);  // false = error (plugin switched off)
  void pushCtx(R box, int left, int right, int64_t now);
  void pushOptions();  // table: chosen value of each option
  void fail(const char* what);
  static bool safePath(const std::string& rel);

  lua_State* L_ = nullptr;
  Gfx* g_ = nullptr;  // valid only during a call into the script
  std::string dir_, name_;
  bool failed_ = false, pastel_ = false;
  std::vector<Option> opts_;
  std::map<std::string, std::string> optVal_;
  std::vector<std::string> buttons_;
  int defFocus_ = 0;
  Seek seek_;
  Track track_;
  float spin_ = 1.f;
  bool playing_ = false;
  int focus_ = -1;
  size_t memUsed_ = 0;

  std::vector<Img> imgs_;
  std::map<std::string, int> imgByPath_;
  std::vector<Anim> anims_;
  std::map<std::string, int> animByPath_;
  std::vector<TTF_Font*> fonts_;
  std::map<std::pair<std::string, int>, int> fontByKey_;
  std::map<std::string, TextTex> texts_;
  SDL_Texture *roundGlow_ = nullptr, *squareGlow_ = nullptr;
  static void* alloc(void* ud, void* ptr, size_t osize, size_t nsize);
};

// Plugins found under the given roots (each root holds one folder per plugin).
std::vector<std::string> findVisPlugins(const std::vector<std::string>& roots);

}  // namespace dav
