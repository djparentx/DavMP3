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
#include "ui/power.h"
#include "ui/visplugin.h"

namespace dav {

// ---- input ----
enum class Act { None, Up, Down, Left, Right, Confirm, Back, Fav, Random, Menu, Vis, PlayPause, Exit, L1, R1, SelX, SelY, StickVol, StickSeek, Mute };
struct InputEvent {
  Act a = Act::None;
  int repeats = 0;  // 0 = first press, n = nth auto-repeat while held
  int dir = 0;      // StickVol/StickSeek: -1 = up/left, +1 = down/right
};

class Controls {
 public:
  // pads: (name, GUID) of the opened joysticks, used to find this device in es_input.cfg
  void load(const std::string& cfgPath, bool invertAB, const std::vector<std::pair<std::string, std::string>>& pads = {});
  void translate(const SDL_Event& e, std::vector<InputEvent>& out);
  void tick(int64_t nowMs, std::vector<InputEvent>& out);  // key repeat
  std::string label(Act a) const;                            // "A", "B", "X", "Y"
  bool l1r1Tracks = true;
  bool stickVolume = true, stickSeek = true;  // right stick up/down = volume, left stick left/right = seek
  void chordUsed() { r3Used_ = true; }  // Power was pressed while R3 was held: that was the chord, not a mute
  bool fnHeld() const { return fn_; }  // Fn or R3: the hotkey chord used with Power
  bool locked = false;                 // screen off: ignore every button
  int seekDelayMs = 380, seekRateMs = 80;  // left-stick seek: hold delay and repeat interval (the screen on top sets them)
  int seekDir() const { return sseek_.dir; }          // left stick held: -1 left, +1 right, 0 centred
  int64_t seekSince() const { return sseek_.since; }  // when it was pushed

 private:
  void press(Act a, int64_t now, std::vector<InputEvent>& out);
  void release(Act a);
  bool select_ = false, selectUsed_ = false, fn_ = false, r3Down_ = false, r3Used_ = false;
  std::map<int, std::string> joy_;       // button index -> name
  std::map<int, std::string> keys_;      // SDL keycode -> name
  std::map<std::string, int> names_;
  bool invert_ = false;
  Act held_ = Act::None;
  int axLX_ = 0, axRY_ = 3;               // SDL axis numbers (override in controls.cfg: axis_lx, axis_ry)
  struct Stick { int dir = 0, rep = 0; int64_t since = 0, last = 0; } svol_, sseek_;  // tap, then repeat like the D-pad
  void stickStep(Stick& s, int dir, Act act, int64_t now, std::vector<InputEvent>& out);
  void stickTick(Stick& s, Act act, int64_t now, std::vector<InputEvent>& out, int delayMs = 380, int rateMs = 80);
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
  int idx = -1, qlen = 0, xf = 0, vol = -1, level = 100;
  bool mute = false;
  uint32_t qver = 0;
  bool shuffle = false, gapless = true, eq = false, sleepDisp = false;
  float gains[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  int bands = 5;  // 5 or 10 band equalizer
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
  virtual const char* themeKey() const { return ""; }  // theme.ini view name ("" = main interface)
  // Left-stick seek: first step, extra ms per held repeat, cap, hold delay before repeating, repeat interval (all ms)
  struct SeekCfg { int stepMs = 5000, rampMs = 1500, maxMs = 60000, delayMs = 380, rateMs = 80; };
  virtual SeekCfg seekCfg(App& a) const { return {}; }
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
  void exitAndStop() { cmd("STOP"); cmd("QUIT"); stopped_ = true; quit_ = true; }  // real Exit: exit code 10 tells the launcher
  void poll_now() { poll(true); }
  int dimPercent = 95;  // dim_level in settings.ini (10..95): the screen dims BY this percent
  int dimSecs = 0;  // "Dim" in the main menu: 0 = off, else seconds without input before the backlight halves
  void noteInput();  // any button, stick or Power press: wakes a dimmed screen and restarts the idle timer
  void noteVolumeSet() { volSetAt_ = nowMs(); }  // the app itself changed the volume: no "outside change" toast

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

  // While a button press is being handled, screen changes are queued and applied afterwards, so a screen
  // is never destroyed while its own callback is still running.
  void push(std::unique_ptr<Screen> s);
  void pop();
  void popToRoot();
  uint32_t epoch = 0;  // bumps on every push/pop so list screens can refresh themselves
  Screen* top() { return stack_.empty() ? nullptr : stack_.back().get(); }
  void toast(const std::string& msg);
  bool cmd(const std::string& line, std::vector<std::string>* out = nullptr);
  void refreshQueue();
  // replace queue + play; `source` names where the tracks came from (playlist or folder title, shown by plugins)
  void playRows(const std::vector<PlaylistEntry>& rows, int start, const std::string& source = "");
  void playTracks(const std::vector<Track>& tracks, int start, const std::string& source = "");
  std::string queueSource;
  void toggleFavoriteFor(const std::string& path, const std::string& title, const std::string& artist, int64_t durMs);
  int64_t livePos();   // position interpolated between polls
  void saveSettings() { settings.save(dataDir() + "/settings.ini"); }
  std::string visMode() { return settings.get("visualization", "Spectrum"); }
  // Visualizer plugins (visualizers/<name>/visualizer.ini): shown in the Visualization list after the built-in modes.
  const std::vector<std::string>& visModes() const { return visModes_; }
  VisPlugin* visPlugin(const std::string& name);
  VisPlugin::Track pluginTrack();
  void syncPlugin(VisPlugin* p);
  // A plugin choice stored in settings.ini under `key`: names come from name(i), i < n; the first is the default.
  std::string visChoice(const std::string& key, int n, const std::function<std::string(int)>& name);
  void stepVisChoice(const std::string& key, int n, const std::function<std::string(int)>& name, int dir);
  float spinRate();           // plugin animation speed: 1 playing, 0 not, 2..5 (negative = reverse) while the stick seeks
  std::string visColor();  // "Default" or "Pastel"; a theme can choose the starting value ([info] vis_color)

  // drawing helpers
  void drawChrome(const std::vector<Hint>& hints, bool showHeaderStatus = true);
  void drawHeader();
  void drawFooter(const std::vector<Hint>& hints);
  void loadTheme();  // read the "theme" setting and apply it
  // Theme folders: the user's themes directory, and "themes" next to the app folder (where themes shipped with a build live).
  std::vector<std::string> themeRoots() const { return {settings.get("themes_dir", settings.get("music_dir", "/roms/music") + "/themes"), exeDir() + "/../themes"}; }
  bool helpVisible() const { return settings.getBool("onscreen_help", true); }
  void drawArt(R box, const std::string& uri, const std::string& album);
  void drawArtReflection(R box, SDL_Texture* t);
  SDL_Texture* reflTex_ = nullptr;
  std::string reflKey_;
  void drawVis(R box, const std::string& mode);
  void drawTransportButton(R r, Icon ic, const std::string& label, bool focused, bool active = false);
  void drawScrollbar(R track, int cursor, int visible, int total);
  void drawProgress(R bar, bool focused);
  int drawBattery(int xr, Col tc);  // returns the width used
  bool locked() const { return controls.locked; }
  std::string trackTitle();
  std::string trackArtist();
  std::string trackAlbum();
  bool currentIsFavorite();
  std::string scanLabel();
  void startScan(bool full);
  void shellBackground(const std::string& cmd);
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
  bool dispatching_ = false;
  std::vector<std::function<void()>> pendingOps_;
  bool quit_ = false, stopped_ = false;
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
  PowerWatcher power_;
  std::vector<std::unique_ptr<VisPlugin>> visPlugins_;
  std::vector<std::string> visModes_;
  void scanVisPlugins();
  int64_t lastLockSync_ = 0;
  bool dimmed_ = false;
  std::string dimOrig_;
  int64_t lastInput_ = 0;
  int prevVol_ = -1, stickVolTarget_ = -1;  // volume seen last poll; where the stick last set it
  int64_t volSetAt_ = 0, stickVolAt_ = 0;   // when the app last changed the volume itself
  int batPct_ = -1;
  bool batCharging_ = false;
  int64_t batRead_ = 0;
  void handlePower();
};

// ---- screens (screens.cpp) ----
std::unique_ptr<Screen> makeNowPlaying();
std::unique_ptr<Screen> makeMainMenu();
std::unique_ptr<Screen> makeEqualizer();
std::unique_ptr<Screen> makeSavePresetPopup(App& a);
std::unique_ptr<Screen> makeQueueScreen();
std::unique_ptr<Screen> makeVisualizer();
std::unique_ptr<Screen> makeLibraryRoot();
std::unique_ptr<Screen> makeFolders(const std::string& dir);
std::unique_ptr<Screen> makeSettings();
std::unique_ptr<Screen> makeSleepTimer();
std::unique_ptr<Screen> makeVolume();
std::unique_ptr<Screen> makePlaylistsScreen();
std::unique_ptr<Screen> makeSearch();
std::unique_ptr<Screen> makeTextInput(const std::string& title, const std::string& initial, bool digitsOnly,
                                      std::function<void(App&, const std::string&)> onDone);
std::unique_ptr<Screen> makeConfirm(const std::string& message, std::function<void(App&)> onYes);
// Opens a playlist picker (Favorites, saved playlists, "New playlist...") and appends `items`.
void addToPlaylistFlow(App& a, std::vector<PlaylistEntry> items);

// ---- png.cpp ----
bool savePng(const std::string& path, const uint8_t* rgba, int w, int h);

}  // namespace dav
