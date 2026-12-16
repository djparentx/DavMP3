// DavMP3 UI application: owns SDL, the engine connection, library and the screen stack.
#pragma once
#include <SDL.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "common/util.h"
#include "core/art.h"
#include "core/library.h"
#include "core/playlist.h"
#include "ui/gfx.h"

namespace dav {

// ---- input ----
enum class Act { None, Up, Down, Left, Right, Confirm, Back, Fav, Random, Menu, Vis, PlayPause, Exit, L1, R1 };
struct InputEvent {
  Act a = Act::None;
  int repeats = 0;  // 0 = first press, n = nth auto-repeat while held
};

class Controls {
 public:
  void load(const std::string& cfgPath, bool invertAB);
  void translate(const SDL_Event& e, std::vector<InputEvent>& out);
  void tick(int64_t nowMs, std::vector<InputEvent>& out);  // key repeat
  std::string label(Act a) const;                            // "A", "B", "X", "Y"
  bool l1r1Tracks = false;

 private:
  void press(Act a, int64_t now, std::vector<InputEvent>& out);
  void release(Act a);
  bool select_ = false, selectUsed_ = false;
  std::map<int, std::string> joy_;       // button index -> name
  std::map<int, std::string> keys_;      // SDL keycode -> name
  std::map<std::string, int> names_;
  bool invert_ = false;
  Act held_ = Act::None;
  int64_t heldSince_ = 0, lastRepeat_ = 0;
  int repeatCount_ = 0;
  Act fromName(const std::string& n) const;
};

// ---- state mirrored from the engine ----
struct Status {
  bool ok = false;
  std::string state = "stopped", repeat = "off", preset = "Flat", spk = "Flat", hp = "Flat", route = "spk", sleep = "off",
              uri;
  int64_t pos = 0, dur = 0;
  int idx = -1, qlen = 0, xf = 0, vol = -1;
  uint32_t qver = 0;
  bool shuffle = false, gapless = true, eq = false;
  float gains[5] = {0, 0, 0, 0, 0};
};
struct QRow {
  std::string path, title, artist, album;
  int64_t dur = 0;
};
struct VisData {
  uint8_t bars[32] = {0}, left = 0, right = 0;
  int8_t scope[64] = {0};
};

struct Hint {
  std::string key;    // "A".."Y" glyph, or "MENU"
  std::string label;
};

class App;
class Screen {
 public:
  virtual ~Screen() = default;
  virtual void draw(App& a) = 0;
  virtual void input(App& a, const InputEvent& e) = 0;
  virtual bool overlay() const { return false; }
  virtual bool wantsVis() const { return false; }
};

struct Options {
  bool demo = false;           // fake engine data, for screenshots
  std::string shotDir;         // write PNG screenshots of every screen and exit
  int w = 0, h = 0;            // 0 = native
  bool windowed = false;
};

class App {
 public:
  ~App();
  bool init(const Options& o);
  int run();
  void quit() { quit_ = true; }
  void poll_now() { poll(true); }

  // services used by screens
  Gfx gfx;
  Controls controls;
  EngineClient eng;
  Library lib;
  std::unique_ptr<Playlists> playlists;
  Ini settings;
  Status st;
  std::vector<QRow> queue;
  VisData vis;
  bool demo = false;

  void push(std::unique_ptr<Screen> s);
  void pop();
  Screen* top() { return stack_.empty() ? nullptr : stack_.back().get(); }
  void toast(const std::string& msg);
  bool cmd(const std::string& line, std::vector<std::string>* out = nullptr);
  void refreshQueue();
  void playRows(const std::vector<PlaylistEntry>& rows, int start);  // replace queue + play
  void playTracks(const std::vector<Track>& tracks, int start);
  void toggleFavoriteFor(const std::string& path, const std::string& title, const std::string& artist, int64_t durMs);
  int64_t livePos();   // position interpolated between polls
  void saveSettings() { settings.save(dataDir() + "/settings.ini"); }
  std::string visMode() { return settings.get("visualization", "Spectrum"); }

  // drawing helpers
  void drawChrome(const std::vector<Hint>& hints, bool showHeaderStatus = true);
  void drawHeader();
  void drawFooter(const std::vector<Hint>& hints);
  void drawArt(R box, const std::string& uri, const std::string& album);
  void drawVis(R box, const std::string& mode);
  void drawTransportButton(R r, Icon ic, const std::string& label, bool focused, bool active = false);
  void drawScrollbar(R track, int first, int visible, int total);
  void drawProgress(R bar, bool focused);
  std::string trackTitle();
  std::string trackArtist();
  std::string trackAlbum();
  bool currentIsFavorite();
  std::string scanLabel();
  void startScan(bool full);
  bool scanRunning() const { return scanning_; }

  // screenshot mode needs direct access
  void loadDemoData();
  void drawFrame();

 private:
  void poll(bool force);
  void handleInput(const InputEvent& e);
  void ensureArtWorker();
  SDL_Texture* artTexture(const std::string& path, const std::string& album, int px);
  void drawDefaultArt(R box);
  bool shootAll();

  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  std::vector<std::unique_ptr<Screen>> stack_;
  bool quit_ = false;
  int64_t lastPoll_ = 0, lastVisPoll_ = 0, lastPollPos_ = 0;
  std::string toast_;
  int64_t toastUntil_ = 0;
  std::string shotDir_;

  // art loader (decode on a worker thread, upload on the main thread)
  struct ArtReq { std::string key, path; int px; };
  struct ArtRes { std::string key; std::vector<uint8_t> rgba; int w = 0, h = 0; bool ok = false; };
  std::thread artTh_;
  std::mutex artMu_;
  std::vector<ArtReq> artReqs_;
  std::vector<ArtRes> artDone_;
  std::atomic<bool> artQuit_{false};
  std::string artKey_;            // key of the cached current art
  SDL_Texture* artTex_ = nullptr;
  bool artLoading_ = false;
  SDL_Texture* defaultArt_ = nullptr;
  int defaultArtPx_ = 0;

  // library scan
  std::thread scanTh_;
  std::atomic<int> scanDone_{0}, scanTotal_{0};
  std::atomic<bool> scanning_{false}, scanCancel_{false};
  std::string demoUri_;
  std::string pendingKey_;
};

// ---- screens (screens.cpp) ----
std::unique_ptr<Screen> makeNowPlaying();
std::unique_ptr<Screen> makeMainMenu();
std::unique_ptr<Screen> makeEqualizer();
std::unique_ptr<Screen> makeQueueScreen();
std::unique_ptr<Screen> makeVisualizer();
std::unique_ptr<Screen> makeLibraryRoot();
std::unique_ptr<Screen> makeFolders(const std::string& dir);

// ---- png.cpp ----
bool savePng(const std::string& path, const uint8_t* rgba, int w, int h);

}  // namespace dav
