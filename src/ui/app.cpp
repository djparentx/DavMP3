#include "ui/app.h"

#include <algorithm>
#include "common/i18n.h"
#include <cmath>
#include <cstdlib>
#include <unistd.h>

namespace dav {

namespace {
Col hsv(float h, float sat, float v) {
  float c = v * sat, hp = h / 60.f, x = c * (1.f - std::fabs(std::fmod(hp, 2.f) - 1.f)), r = 0, g = 0, b = 0;
  if (hp < 1) { r = c; g = x; }
  else if (hp < 2) { r = x; g = c; }
  else if (hp < 3) { g = c; b = x; }
  else if (hp < 4) { g = x; b = c; }
  else if (hp < 5) { r = x; b = c; }
  else { r = c; b = x; }
  float m = v - c;
  return Col{(uint8_t)((r + m) * 255), (uint8_t)((g + m) * 255), (uint8_t)((b + m) * 255)};
}
bool esInvertButtons() {
  for (std::string p : {homeDir() + "/.emulationstation/es_settings.cfg", std::string("/etc/emulationstation/es_settings.cfg")}) {
    std::string t;
    if (!readFile(p, t)) continue;
    size_t k = t.find("InvertButtons");
    if (k == std::string::npos) continue;
    size_t e = t.find('>', k);
    return t.substr(k, e - k).find("true") != std::string::npos;
  }
  return false;
}
}  // namespace

App::~App() {
  power_.stop();  // hand the Power button back to ogage
  if (dimmed_) restoreBacklight(dimOrig_);
  if (controls.locked) screenOn();
  logf("davmp3 exit");
  artQuit_ = true;
  if (artTh_.joinable()) artTh_.join();
  scanCancel_ = true;
  if (scanTh_.joinable()) scanTh_.join();
  if (artTex_) SDL_DestroyTexture(artTex_);
  if (defaultArt_) SDL_DestroyTexture(defaultArt_);
  stack_.clear();
  if (ren_) SDL_DestroyRenderer(ren_);
  if (win_) SDL_DestroyWindow(win_);
  SDL_Quit();
}

bool App::init(const Options& o) {
  demo = o.demo || !o.shotDir.empty();
  shotDir_ = o.shotDir;
  mkdirs(dataDir());
  logOpen(logDir() + "/davmp3.log");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) != 0) {
    logf("SDL_Init failed: %s", SDL_GetError());
    return false;
  }
  Uint32 wf = SDL_WINDOW_SHOWN;
  int w = o.w, h = o.h;
  if (!w || !h) {
    wf |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    w = 640;
    h = 480;
  }
  SDL_ShowCursor(SDL_DISABLE);
  win_ = SDL_CreateWindow("DavMP3", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, w, h, wf);
  if (!win_) {
    logf("window failed: %s", SDL_GetError());
    return false;
  }
  bool soft = !shotDir_.empty() || getenv("DAVMP3_SOFTWARE");
  ren_ = SDL_CreateRenderer(win_, -1, soft ? SDL_RENDERER_SOFTWARE : (SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC));
  if (!ren_) ren_ = SDL_CreateRenderer(win_, -1, SDL_RENDERER_SOFTWARE);
  if (!ren_) {
    logf("renderer failed: %s", SDL_GetError());
    return false;
  }
  SDL_GetRendererOutputSize(ren_, &w, &h);
  logf("display %dx%d renderer=%s", w, h, [&] { SDL_RendererInfo i; SDL_GetRendererInfo(ren_, &i); return i.name; }());
  if (!gfx.init(ren_, w, h, assetDir())) {
    logf("font init failed (assets: %s)", assetDir().c_str());
    return false;
  }

  settings.load(dataDir() + "/settings.ini");
  logEnable(settings.getBool("logging", false));
  std::vector<std::pair<std::string, std::string>> pads;
  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    char guid[64] = {0};
    SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid, sizeof guid);
    pads.push_back({SDL_JoystickNameForIndex(i) ? SDL_JoystickNameForIndex(i) : "", guid});
  }
  controls.load(dataDir() + "/controls.cfg", esInvertButtons(), pads);
  controls.l1r1Tracks = settings.getBool("l1r1_tracks", true);
  controls.stickVolume = settings.getBool("stick_volume", true);
  loadTheme();
  scanVisPlugins();
  i18n::setLanguage(settings.get("language", "auto"), assetDir());
  dimSecs = settings.getInt("dim_seconds", 0);
  dimPercent = std::max(10, std::min(95, settings.getInt("dim_level", 95)));
  if (!settings.has("dim_level")) { settings.set("dim_level", "95"); saveSettings(); }  // make the setting visible in settings.ini
  lastInput_ = nowMs();
  controls.stickSeek = settings.getBool("stick_seek", true);
  for (int i = 0; i < SDL_NumJoysticks(); i++) SDL_JoystickOpen(i);

  if (demo) {
    playlists = std::make_unique<Playlists>("/tmp/davmp3-demo-playlists");
    lib.open(":memory:");
    loadDemoData();
  } else {
    playlists = std::make_unique<Playlists>(settings.get("playlists_dir", "/roms/music/playlists"));
    lib.open(dataDir() + "/library.db");
    if (!ensureEngine(eng)) logf("could not start davmp3d");
    poll(true);
    ensureArtWorker();
    if (settings.getBool("scan_on_start", true)) startScan(false);
    if (!getenv("DAVMP3_NO_POWER")) power_.start();
  }
  ensureArtWorker();
  push(makeNowPlaying());
  return true;
}

// ---------------------------------------------------------------- engine link

bool App::cmd(const std::string& line, std::vector<std::string>* out) {
  if (demo) return true;
  if (!eng.connected() && !eng.connectNow()) return false;
  return eng.cmd(line, out);
}

void App::poll(bool force) {
  if (demo) return;
  int64_t now = nowMs();
  if (!force && now - lastPoll_ < 100) return;
  lastPoll_ = now;
  std::vector<std::string> lines;
  if (!cmd("STATUS", &lines) || lines.empty()) {
    st.ok = false;
    static int64_t lastTry = 0;
    if (now - lastTry > 2000) {  // engine gone (crashed or Exit from elsewhere): try to bring it back
      lastTry = now;
      ensureEngine(eng);
    }
    return;
  }
  auto f = EngineClient::fields(lines.back());
  auto num = [&](const char* k, long long d) { auto it = f.find(k); return it == f.end() ? d : atoll(it->second.c_str()); };
  auto str = [&](const char* k, const char* d) { auto it = f.find(k); return it == f.end() ? std::string(d) : it->second; };
  st.ok = true;
  st.state = str("state", "stopped");
  st.pos = num("pos", 0);
  lastPollPos_ = st.pos;
  st.dur = num("dur", 0);
  st.idx = (int)num("idx", -1);
  st.qlen = (int)num("qlen", 0);
  uint32_t qv = (uint32_t)num("qver", 0);
  st.shuffle = num("shuffle", 0);
  st.repeat = str("repeat", "off");
  st.gapless = num("gapless", 1);
  st.xf = (int)num("xf", 0);
  st.eq = num("eq", 0);
  st.preset = str("preset", "Flat");
  st.spk = str("spk", "Flat");
  st.hp = str("hp", "Flat");
  st.route = str("route", "spk");
  st.vol = (int)num("vol", -1);
  st.level = (int)num("lvl", 100);
  st.mute = num("mute", 0);
  if (st.vol >= 0 && prevVol_ >= 0 && st.vol != prevVol_ && nowMs() - volSetAt_ > 600) toast(i18n::f("Volume {1}%", {std::to_string(st.vol)}));  // changed by the volume keys
  prevVol_ = st.vol;
  st.sleep = str("sleep", "off");
  st.sleepDisp = num("sleepdisp", 0);
  st.uri = str("uri", "");
  auto g = split(str("gains", "0,0,0,0,0"), ',');
  st.bands = num("bands", 5) == 10 ? 10 : 5;
  for (int i = 0; i < 10; i++) st.gains[i] = i < (int)g.size() ? (float)atof(g[(size_t)i].c_str()) : 0.f;
  if (qv != st.qver || (st.qlen != (int)queue.size())) {
    st.qver = qv;
    refreshQueue();
  }
  Screen* t = top();
  if (t && t->wantsVis() && now - lastVisPoll_ >= 33) {
    lastVisPoll_ = now;
    std::vector<std::string> vl;
    if (cmd("VIS", &vl) && !vl.empty()) {
      auto vf = EngineClient::fields(vl.back());
      auto hexv = [&](const std::string& s, size_t i) { return (uint8_t)strtol(s.substr(i * 2, 2).c_str(), nullptr, 16); };
      std::string bars = vf["bars"], scope = vf["scope"];
      for (size_t i = 0; i < 32 && bars.size() >= (i + 1) * 2; i++) vis.bars[i] = hexv(bars, i);
      for (size_t i = 0; i < 64 && scope.size() >= (i + 1) * 2; i++) vis.scope[i] = (int8_t)hexv(scope, i);
      vis.left = (uint8_t)atoi(vf["l"].c_str());
      vis.right = (uint8_t)atoi(vf["r"].c_str());
    }
  }
}

void App::refreshQueue() {
  if (demo) return;
  std::vector<std::string> lines;
  if (!cmd("QLIST", &lines)) return;
  queue.clear();
  for (auto& l : lines) {
    if (l.compare(0, 2, "Q\t") != 0) continue;
    auto f = split(l, '\t');
    if (f.size() < 7) continue;
    queue.push_back({f[2], f[3], f[4], f[5], atoll(f[6].c_str())});
  }
}

int64_t App::livePos() {
  if (st.state != "playing") return st.pos;
  int64_t p = lastPollPos_ + (nowMs() - lastPoll_);
  return st.dur > 0 ? std::min(p, st.dur) : p;
}

void App::playRows(const std::vector<PlaylistEntry>& rows, int start, const std::string& source) {
  if (rows.empty()) return;
  queueSource = source;
  cmd("QCLEAR");
  for (auto& r : rows) {
    cmd("QADD\t" + sanitize(r.path) + "\t" + sanitize(r.title) + "\t" + sanitize(r.artist) + "\t\t" +
        std::to_string(std::max<int64_t>(0, r.durSec) * 1000));
  }
  cmd("PLAY\t" + std::to_string(start));
  poll(true);
  refreshQueue();
}

void App::playTracks(const std::vector<Track>& tracks, int start, const std::string& source) {
  if (tracks.empty()) return;
  queueSource = source;
  cmd("QCLEAR");
  for (auto& t : tracks)
    cmd("QADD\t" + sanitize(t.path) + "\t" + sanitize(t.title) + "\t" + sanitize(t.artist) + "\t" + sanitize(t.album) + "\t" +
        std::to_string(t.durMs));
  cmd("PLAY\t" + std::to_string(start));
  poll(true);
  refreshQueue();
}

void App::toggleFavoriteFor(const std::string& path, const std::string& title, const std::string& artist, int64_t durMs) {
  if (path.empty()) return;
  bool now = false;
  PlaylistEntry e{path, title, artist, durMs / 1000};
  if (playlists->toggleFavorite(e, &now)) toast(now ? "Added to Favorites" : "Removed from Favorites");
  else toast("Could not write Favorites.m3u8");
}

bool App::currentIsFavorite() { return playlists && !st.uri.empty() && playlists->isFavorite(st.uri); }

std::string App::trackTitle() {
  if (st.idx >= 0 && st.idx < (int)queue.size()) {
    const QRow& q = queue[(size_t)st.idx];
    if (!q.title.empty()) return q.title;
    std::string p = q.path;
    size_t s = p.rfind('/');
    return s == std::string::npos ? p : p.substr(s + 1);
  }
  return "Nothing playing";
}
std::string App::trackArtist() {
  return st.idx >= 0 && st.idx < (int)queue.size() ? queue[(size_t)st.idx].artist : "";
}
std::string App::trackAlbum() {
  return st.idx >= 0 && st.idx < (int)queue.size() ? queue[(size_t)st.idx].album : "";
}

std::string App::scanLabel() {
  if (!scanning_) return "";
  return i18n::f("Scanning {1}", {std::to_string(scanDone_.load()) + "/" + std::to_string(scanTotal_.load())});
}

// ---------------------------------------------------------------- scan

void App::startScan(bool full) {
  if (scanning_) return;
  if (scanTh_.joinable()) scanTh_.join();
  scanning_ = true;
  scanCancel_ = false;
  std::string dir = settings.get("music_dir", "/roms/music");
  scanTh_ = std::thread([this, dir, full] {
    Library l;  // own connection: the UI keeps reading while this writes
    if (l.open(dataDir() + "/library.db")) {
      auto s = l.scan(dir, full, [this](int d, int t) { scanDone_ = d; scanTotal_ = t; }, &scanCancel_);
      logf("scan %s: %d files, +%d new, %d updated, -%d removed, %d unreadable", dir.c_str(), s.total, s.added, s.updated,
           s.removed, s.failed);
    }
    scanning_ = false;
  });
}

// ---------------------------------------------------------------- screens / input

void App::push(std::unique_ptr<Screen> s) {
  if (dispatching_) {
    auto h = std::make_shared<std::unique_ptr<Screen>>(std::move(s));
    pendingOps_.push_back([this, h] { stack_.push_back(std::move(*h)); epoch++; });
    return;
  }
  stack_.push_back(std::move(s));
  epoch++;
}
void App::pop() {
  if (dispatching_) {
    pendingOps_.push_back([this] { pop(); });
    return;
  }
  if (stack_.size() > 1) stack_.pop_back();
  epoch++;
}
void App::popToRoot() {
  if (dispatching_) {
    pendingOps_.push_back([this] { popToRoot(); });
    return;
  }
  while (stack_.size() > 1) stack_.pop_back();
  epoch++;
}
void App::toast(const std::string& m) {
  toast_ = m;
  toastUntil_ = nowMs() + 1900;
}

void App::handleInput(const InputEvent& e) {
  if (e.a == Act::Exit) {
    exitAndStop();  // Exit stops the music; Minimize (in the menu) keeps it playing
    return;
  }
  if (e.a == Act::Mute) {
    cmd("MUTE\ttoggle");
    st.mute = !st.mute;
    toast(st.mute ? "Muted" : "Unmuted");
    return;
  }
  if (e.a == Act::StickVol) {  // right stick up = louder
    // Step from the value the stick set last (the engine reads back a rounded value, which made down steps jump)
    int64_t now = nowMs();
    int base = stickVolTarget_ >= 0 && now - stickVolAt_ < 1500 ? stickVolTarget_ : st.vol;
    if (base >= 0) {
      int v = std::max(0, std::min(100, base - e.dir));
      stickVolTarget_ = v;
      stickVolAt_ = now;
      noteVolumeSet();
      cmd("VOL\t" + std::to_string(v));
      st.vol = v;
      toast(i18n::f("Volume {1}%", {std::to_string(v)}));
    }
    return;
  }
  if (e.a == Act::StickSeek) {  // left stick left/right
    const Screen::SeekCfg sc = top() ? top()->seekCfg(*this) : Screen::SeekCfg{};  // 5 s steps by default; a visualizer plugin sets its own
    const int first = sc.stepMs;
    int64_t step = e.repeats == 0 ? first : std::min<int64_t>(sc.maxMs, (first > 3000 ? first - 2000 : first) + (int64_t)e.repeats * sc.rampMs);  // held: speeds up
    cmd("SEEKREL\t" + std::to_string(e.dir * step));
    poll(true);
    return;
  }
  if (e.a == Act::PlayPause) {
    cmd("TOGGLE");
    poll(true);
    return;
  }
  if (Screen* t = top()) {
    dispatching_ = true;
    t->input(*this, e);
    dispatching_ = false;
    auto ops = std::move(pendingOps_);  // apply screen changes now that the callback has returned
    pendingOps_.clear();
    for (auto& op : ops) op();
  }
}

void App::noteInput() {
  lastInput_ = nowMs();
  if (dimmed_) {
    restoreBacklight(dimOrig_);
    dimmed_ = false;
  }
}

int App::run() {
  if (!shotDir_.empty()) return shootAll() ? 0 : 1;
  while (!quit_) {
    SDL_Event ev;
    std::vector<InputEvent> in;
    bool touched = false;
    while (SDL_PollEvent(&ev)) {
      if (ev.type == SDL_JOYBUTTONDOWN || ev.type == SDL_JOYHATMOTION || ev.type == SDL_KEYDOWN ||
          (ev.type == SDL_JOYAXISMOTION && std::abs((int)ev.jaxis.value) > 13000)) touched = true;
      if (ev.type == SDL_QUIT) quit_ = true;
      else if (ev.type == SDL_JOYDEVICEADDED) SDL_JoystickOpen(ev.jdevice.which);
      else controls.translate(ev, in);
    }
    {
      Screen::SeekCfg sc = top() ? top()->seekCfg(*this) : Screen::SeekCfg{};
      controls.seekDelayMs = sc.delayMs;
      controls.seekRateMs = sc.rateMs;
    }
    controls.tick(nowMs(), in);
    if (touched || !in.empty()) noteInput();
    handlePower();
    if (dimSecs > 0 && !dimmed_ && !controls.locked && nowMs() - lastInput_ > (int64_t)dimSecs * 1000)
      dimmed_ = dimBacklight(dimOrig_, dimPercent);
    for (auto& e : in) handleInput(e);
    if (controls.locked) {  // screen is off: no drawing, slow polling
      SDL_Delay(120);
      poll(false);
      continue;
    }
    poll(false);
    drawFrame();
    SDL_RenderPresent(ren_);
    SDL_Delay(6);
  }
  return stopped_ ? 10 : 0;  // 10 = Exit (music stopped, engine quitting), 0 = Minimize
}

void App::shellBackground(const std::string& c) {
  // PATH lookup so /usr/local/bin/finish.sh (what ogage runs) is found
  pid_t pid = fork();
  if (pid == 0) {
    setsid();
    execl("/bin/sh", "sh", "-c", c.c_str(), (char*)nullptr);
    _exit(127);
  }
}

void App::handlePower() {
  int n = power_.takePresses();
  if (n > 0) noteInput();  // a dimmed screen goes back to full brightness before Power turns it off
  for (int i = 0; i < n; i++) {
    if (controls.fnHeld()) controls.chordUsed();
    if (controls.fnHeld()) {  // Fn + Power: shutdown dialog script, like ogage does
      logf("Fn+Power: running finish.sh");
      shellBackground("finish.sh");
    } else if (controls.locked) {
      screenOn();
      controls.locked = false;
    } else {
      screenOff();
      controls.locked = true;
    }
  }
  int64_t now = nowMs();
  if (now - lastLockSync_ > 1000) {  // the engine's sleep timer can also switch the display off
    lastLockSync_ = now;
    bool off = screenIsOff();
    if (off != controls.locked && !demo) controls.locked = off;
  }
}

void App::loadTheme() {
  std::string n = settings.get("theme", "Default");
  if (n == "0") n = "Default";  // older versions stored a number
  else if (n == "1") n = "Dark";
  else if (n == "2") n = "Light";
  if (!theme::load(n, themeRoots())) settings.set("theme", "Default");
  gfx.setFontSets(theme::fontSets());
}

void App::drawFrame() {
  gfx.xtra = helpVisible() ? 0.f : 94.f;  // footer starts at 992 of 1086 design units
  gfx.useFontSet(theme::use(""));
  gfx.fill({0, 0, gfx.W, gfx.H}, theme::bg);
  size_t base = stack_.size();
  while (base > 1 && stack_[base - 1]->overlay()) base--;
  if (base == 0) return;
  for (size_t i = base - 1; i < stack_.size(); i++) {
    gfx.useFontSet(theme::use(stack_[i]->themeKey()));
    if (i == base - 1) {  // a view may have its own background colour and picture
      gfx.fill({0, 0, gfx.W, gfx.H}, theme::bg);
      gfx.drawBackground();
    }
    stack_[i]->draw(*this);
  }
  gfx.useFontSet(theme::use(""));
  if (!toast_.empty() && nowMs() < toastUntil_) {
    int w = gfx.textW(toast_, Font::Body) + gfx.px(60), h = gfx.px(76);
    R b{(gfx.W - w) / 2, gfx.H - gfx.px(200), w, h};
    gfx.rrectBorder(b, gfx.px(16), gfx.px(3), theme::accent, Col{theme::bgDeep.r, theme::bgDeep.g, theme::bgDeep.b, 240});
    gfx.textCenter(toast_, b.cx(), b.y + (h - gfx.fontH(Font::Body)) / 2, Font::Body, theme::text);
  }
}

// ---------------------------------------------------------------- art

void App::ensureArtWorker() {
  if (artTh_.joinable()) return;
  artTh_ = std::thread([this] {
    while (!artQuit_) {
      ArtReq rq;
      bool have = false;
      {
        std::lock_guard<std::mutex> l(artMu_);
        if (!artReqs_.empty()) {
          rq = artReqs_.back();  // newest request wins; older ones are stale
          artReqs_.clear();
          have = true;
        }
      }
      if (!have) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        continue;
      }
      ArtRes r;
      r.key = rq.key;
      std::string file = artFileFor(rq.key, rq.path);
      if (!file.empty()) r.ok = decodeImage(file, rq.px, rq.px, r.rgba, r.w, r.h);
      std::lock_guard<std::mutex> l(artMu_);
      artDone_.push_back(std::move(r));
    }
  });
}

SDL_Texture* App::artTexture(const std::string& uri, const std::string& album, int px) {
  {
    std::lock_guard<std::mutex> l(artMu_);
    for (auto& r : artDone_) {
      if (r.key == uri && r.ok) {
        if (artTex_) SDL_DestroyTexture(artTex_);
        artTex_ = gfx.textureFromRgba(r.rgba.data(), r.w, r.h);
        artKey_ = uri;
      } else if (r.key == uri) {
        artKey_ = uri;  // no art for this track: remember, show default
        if (artTex_) SDL_DestroyTexture(artTex_);
        artTex_ = nullptr;
      }
      if (r.key == pendingKey_) pendingKey_.clear();
    }
    artDone_.clear();
  }
  if (artKey_ == uri) return artTex_;
  if (pendingKey_ != uri) {
    pendingKey_ = uri;
    std::lock_guard<std::mutex> l(artMu_);
    artReqs_.push_back({uri, album, px});
  }
  return nullptr;
}

void App::drawDefaultArt(R b) {
  gfx.clip(b);
  const float w = (float)b.w, h = (float)b.h;
  const int hor = b.y + (int)(h * 0.64f);
  gfx.vgrad({b.x, b.y, b.w, hor - b.y}, Col{26, 14, 86}, Col{222, 64, 150});
  // sun with stripes
  float sx = b.x + w * 0.5f, sy = b.y + h * 0.46f, sr = w * 0.27f;
  for (int i = 0; i < 24; i++) {
    float y0 = sy - sr + 2 * sr * i / 24, y1 = sy - sr + 2 * sr * (i + 1) / 24, ym = (y0 + y1) / 2;
    float dy = std::fabs(ym - sy), half = std::sqrt(std::max(0.f, sr * sr - dy * dy));
    bool gap = ym > sy && (i % 3 == 2);
    if (gap || y1 > hor) continue;
    float t = (ym - (sy - sr)) / (2 * sr);
    gfx.fill({(int)(sx - half), (int)y0, (int)(2 * half), std::max(1, (int)(y1 - y0))},
             Col{255, (uint8_t)(220 - 120 * t), (uint8_t)(90 + 80 * t)});
  }
  // mountains
  gfx.poly({{(float)b.x, (float)hor}, {b.x + w * 0.12f, b.y + h * 0.5f}, {b.x + w * 0.27f, hor - h * 0.08f}, {b.x + w * 0.42f, b.y + h * 0.42f},
            {b.x + w * 0.6f, hor - h * 0.05f}, {b.x + w * 0.8f, b.y + h * 0.47f}, {b.x + w, hor - h * 0.04f}, {b.x + w, (float)hor}},
           Col{34, 18, 80});
  // grid floor
  gfx.fill({b.x, hor, b.w, b.y + b.h - hor}, Col{20, 8, 52});
  Col g{225, 60, 200};
  for (int i = -8; i <= 8; i++) gfx.line(sx, (float)hor, sx + i * w * 0.18f, (float)(b.y + b.h), std::max(1.f, w * 0.005f), g);
  for (int i = 0; i < 7; i++) {
    float t = (float)(i * i) / 36.f, y = hor + t * (b.y + b.h - hor);
    gfx.line((float)b.x, y, (float)(b.x + b.w), y, std::max(1.f, w * 0.005f), g);
  }
  gfx.unclip();
}

void App::drawArt(R box, const std::string& uri, const std::string& album) {
  const bool themed = gfx.themeImage("art_frame");
  if (!themed) gfx.rrect({box.x - gfx.px(4), box.y - gfx.px(4), box.w + gfx.px(8), box.h + gfx.px(8)}, gfx.px(6), theme::artFrame);
  auto frame = [&] {  // a theme's frame is drawn over the art; its corner size is how far it reaches outside
    if (!themed) return;
    int e = gfx.imageSlicePx("art_frame");
    gfx.drawNine("art_frame", {box.x - e, box.y - e, box.w + 2 * e, box.h + 2 * e});
  };
  SDL_Texture* t = (demo || uri.empty()) ? nullptr : artTexture(uri, album, box.w);
  if (!t) {
    drawDefaultArt(box);
    frame();
    drawArtReflection(box, t);
    return;
  }
  int tw, th;
  SDL_QueryTexture(t, nullptr, nullptr, &tw, &th);
  float sc = std::min((float)box.w / tw, (float)box.h / th);
  SDL_Rect d{box.cx() - (int)(tw * sc / 2), box.cy() - (int)(th * sc / 2), (int)(tw * sc), (int)(th * sc)};
  gfx.fill(box, theme::artBg);
  SDL_RenderCopy(ren_, t, nullptr, &d);
  frame();
  drawArtReflection(box, t);
}

// Theme option [nowplaying] reflection = on: a faded, mirrored strip under the art. It is read back from the
// screen once per picture (not every frame) and cached as a texture.
void App::drawArtReflection(R box, SDL_Texture* t) {
  if (theme::option("nowplaying", "reflection", "off") != "on") return;
  const int rh = box.h * 22 / 100;
  if (rh < 4 || box.y + box.h + rh > gfx.H) return;
  char key[160];
  snprintf(key, sizeof(key), "%p/%d/%d/%d/%d/%s", (void*)t, box.x, box.y, box.w, box.h, st.uri.c_str());
  if (!reflTex_ || reflKey_ != key) {
    std::vector<uint8_t> px((size_t)box.w * rh * 4);
    SDL_Rect src{box.x, box.y + box.h - rh, box.w, rh};
    if (SDL_RenderReadPixels(ren_, &src, SDL_PIXELFORMAT_ABGR8888, px.data(), box.w * 4) != 0) return;
    std::vector<uint8_t> out(px.size());
    for (int y = 0; y < rh; y++) {  // flip vertically, fade with distance
      const uint8_t* s = &px[(size_t)(rh - 1 - y) * box.w * 4];
      uint8_t* o = &out[(size_t)y * box.w * 4];
      float f = 1.f - (float)y / rh;
      uint8_t al = (uint8_t)(110.f * f * f);
      for (int x = 0; x < box.w; x++) { o[x * 4] = s[x * 4]; o[x * 4 + 1] = s[x * 4 + 1]; o[x * 4 + 2] = s[x * 4 + 2]; o[x * 4 + 3] = al; }
    }
    if (reflTex_) SDL_DestroyTexture(reflTex_);
    reflTex_ = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, box.w, rh);
    if (!reflTex_) return;
    SDL_UpdateTexture(reflTex_, nullptr, out.data(), box.w * 4);
    SDL_SetTextureBlendMode(reflTex_, SDL_BLENDMODE_BLEND);
    reflKey_ = key;
  }
  SDL_Rect d{box.x, box.y + box.h + gfx.px(3), box.w, rh};
  SDL_RenderCopy(ren_, reflTex_, nullptr, &d);
}

// ---------------------------------------------------------------- shared drawing

int App::drawBattery(int xr, Col tc) {
  int64_t now = nowMs();
  if (now - batRead_ > 10000) {
    batRead_ = now;
    batPct_ = -1;
    for (int i = 0; i < 4; i++) {
      std::string base = "/sys/class/power_supply/";
      std::string dirs[] = {"battery", "BAT0", "BAT1", "rk817-battery"};
      std::string t, c, s;
      std::string d = base + dirs[i];
      if (!readFile(d + "/capacity", c)) continue;
      batPct_ = atoi(c.c_str());
      readFile(d + "/status", s);
      batCharging_ = trim(s) == "Charging";
      break;
    }
  }
  if (demo) { batPct_ = 78; batCharging_ = false; }
  if (batPct_ < 0) return 0;
  std::string txt = std::to_string(batPct_) + "%";
  Font f = gfx.dw < 1200 ? Font::BattSmall : Font::Batt;
  int tw = gfx.textW(txt, f);
  gfx.textRight(txt, xr, gfx.px(gfx.dw < 1200 ? 28 : 26), f, tc);
  int bx = xr - tw - gfx.px(78), by = gfx.px(26), bw = gfx.px(62), bh = gfx.px(36);
  Col c = batPct_ < 20 ? theme::batLow : batPct_ < 40 ? theme::batMid : theme::batOk;
  gfx.rrectBorder({bx, by, bw, bh}, gfx.px(6), std::max(2, gfx.px(4)), theme::textDim, theme::bg);
  gfx.fill({bx + gfx.px(10), by + gfx.px(10), bw - gfx.px(20) < 0 ? 0 : (bw - gfx.px(20)) * std::max(2, batPct_) / 100, bh - gfx.px(20)}, c);
  gfx.fill({bx + bw, by + gfx.px(10), gfx.px(7), bh - gfx.px(20)}, theme::textDim);
  if (batCharging_) {
    // lightning bolt from the supplied SVG (viewBox 326.387 x 326.387), centred on the battery
    static const float sv[6][2] = {{252.086f, 178.355f}, {171.154f, 144.27f}, {231.9f, 0.f},
                                   {74.301f, 148.018f},  {155.236f, 182.104f}, {94.487f, 326.387f}};
    const float s = (bh * 1.35f) / 326.387f, mx = (float)bx + bw / 2.f, my = (float)by + bh / 2.f;
    SDL_FPoint p[6];
    for (int i = 0; i < 6; i++) p[i] = {mx + (sv[i][0] - 163.2f) * s, my + (sv[i][1] - 163.2f) * s};
    // gfx.poly() is a triangle fan (convex only); the bolt is concave, so it is drawn as four triangles
    static const int tri[4][3] = {{2, 3, 1}, {3, 4, 1}, {1, 4, 0}, {4, 5, 0}};
    for (auto& t : tri) gfx.poly({p[t[0]], p[t[1]], p[t[2]]}, theme::batBolt);
  }
  return xr - bx + gfx.px(26);
}

void App::drawHeader() {
  gfx.drawStretched("header", {0, 0, gfx.W, gfx.px(88)});
  const Col ht = theme::optionColor("header", "text", theme::text);
  Col hd = theme::textDim;  // dimmed icons: a theme with its own header text colour gets a faded copy of it
  if (!theme::option("header", "text").empty()) hd = Col{ht.r, ht.g, ht.b, 150};
  const int dw = gfx.dw;
  const bool narrow = dw < 1200;
  const Font hf = narrow ? Font::Small : Font::Body;
  const int ty = gfx.px(narrow ? 26 : 20);
  drawIcon(gfx, Icon::Note, gfx.rect(40, 18, 62, 62), theme::accent);
  gfx.text("DavMP3", gfx.px(128), gfx.px(10), Font::Time, ht);
  int x = gfx.px((float)dw - 38);
  x -= drawBattery(x, ht);
  std::string rep = i18n::f("Repeat: {1}", {i18n::tr(st.repeat == "all" ? "All" : st.repeat == "one" ? "One" : "Off")});
  gfx.textRight(rep, x, ty, hf, ht);
  x -= gfx.textW(rep, hf) + gfx.px(30);
  gfx.fill({x, gfx.px(22), std::max(2, gfx.px(4)), gfx.px(46)}, theme::line);
  x -= gfx.px(30);
  std::string eq = i18n::f("EQ: {1}", {i18n::tr(st.eq ? "On" : "Off")});
  gfx.textRight(eq, x, ty, hf, st.eq ? theme::accent : ht);
  x -= gfx.textW(eq, hf) + gfx.px(30);
  gfx.fill({x, gfx.px(22), std::max(2, gfx.px(4)), gfx.px(46)}, theme::line);
  x -= gfx.px(26);
  int filled = st.vol < 0 ? 5 : (st.vol * 5 + 50) / 100;
  for (int i = 4; i >= 0; i--) {
    int bh = gfx.px(14 + i * 8);
    R b{x - gfx.px(12), gfx.px(66) - bh, gfx.px(12), bh};
    gfx.fill(b, i < filled ? theme::accent : theme::btnFocus);
    x -= gfx.px(19);
  }
  x -= gfx.px(60);
  if (st.mute) drawIcon(gfx, Icon::Mute, {x, gfx.px(22), gfx.px(48), gfx.px(46)}, theme::muteCol);
  {
    if (!st.mute) drawIcon(gfx, st.route == "hp" ? Icon::Headphones : Icon::Speaker, {x, gfx.px(22), gfx.px(48), gfx.px(46)}, hd);
    if (st.shuffle || theme::option("header", "shuffle", "auto") == "always")
      drawIcon(gfx, Icon::Shuffle, {x - gfx.px(58), gfx.px(24), gfx.px(42), gfx.px(42)}, st.shuffle ? theme::accent : hd);
  }
  std::string sl = scanLabel();
  if (!sl.empty()) gfx.textCenter(sl, gfx.W / 2 - gfx.px(narrow ? 80 : 0), gfx.px(26), Font::Small, theme::textDim);
  gfx.fill({gfx.px(16), gfx.px(83), gfx.W - gfx.px(32), std::max(2, gfx.px(5))}, theme::headerLine);
}

void App::drawFooter(const std::vector<Hint>& hints) {
  if (!helpVisible()) return;
  const float fy = theme::optionNum("footer", "y", 992), fh = theme::optionNum("footer", "height", -1);
  const int y0 = std::min(gfx.H - 1, gfx.px(fy));
  const int bh = fh > 0 ? std::min(gfx.px(fh), gfx.H - y0) : gfx.H - y0;
  if (!gfx.drawStretched("footer", {0, y0 - gfx.px(3), gfx.W, bh + gfx.px(3)})) {
    gfx.fill({0, y0, gfx.W, bh}, theme::footer);
    gfx.fill({0, y0 - gfx.px(3), gfx.W, std::max(2, gfx.px(3))}, theme::line);
  }
  const int cy = y0 + bh / 2;
  const Col ft = theme::optionColor("footer", "text", theme::text);
  const int rad = gfx.px(theme::optionNum("footer", "glyph_radius", 26));
  const int gap = gfx.px(theme::optionNum("footer", "gap", 34));
  const int margin = gfx.px(theme::optionNum("footer", "x", 50));
  const bool showMenu = theme::option("footer", "menu", "show") != "hide";
  const std::string align = theme::option("footer", "align", "left");
  // which hints fit (keeping clear of "Menu"), and how wide the row is
  struct Item { const Hint* h; int w; };
  std::vector<Item> items;
  int total = 0;
  for (auto& h : hints) {
    if (h.key == "MENU") continue;
    int w = gfx.textW(h.label, Font::Body);
    int adv = gfx.px(48) + w + gap + rad;
    if (margin + total + gfx.px(48) + w > gfx.W - (showMenu ? gfx.px(300) : gfx.px(40))) break;
    items.push_back({&h, w});
    total += adv;
  }
  if (!items.empty()) total -= gap + rad;
  int x = margin;
  if (align == "center") x = (gfx.W - total) / 2 + 0;
  else if (align == "right") x = gfx.W - margin - total;
  for (auto& it : items) {
    int tx = x + gfx.px(48);
    drawButtonGlyph(gfx, it.h->key, x, cy, rad);
    gfx.text(it.h->label, tx, cy - gfx.fontH(Font::Body) / 2, Font::Body, ft);
    x = tx + it.w + gap + rad;
  }
  if (!showMenu) return;
  int xr = gfx.W - gfx.px(32);
  int w = gfx.textRight("Menu", xr, cy - gfx.fontH(Font::Body) / 2, Font::Body, ft);
  // Start button look: a small pill with START on it
  R pill{xr - w - gfx.px(160), cy - gfx.px(22), gfx.px(120), gfx.px(44)};
  if (!gfx.drawContained("start_pill", pill)) {
    gfx.rrectBorder(pill, pill.h / 2, std::max(2, gfx.px(4)), theme::glyphRing, theme::glyphBg);
    gfx.textCenter("START", pill.cx(), pill.cy() - gfx.fontH(Font::Small) / 2, Font::Small, theme::glyphText);
  }
}

void App::drawChrome(const std::vector<Hint>& hints, bool) {
  drawHeader();
  drawFooter(hints);
}

void App::drawTransportButton(R r, Icon ic, const std::string& label, bool focused, bool active) {
  Col border = focused ? theme::btnFocusBorder : theme::btnBorder;
  Col fillc = focused ? theme::btnFocus : theme::btnFill;
  const int rad = gfx.px(theme::optionNum("buttons", "radius", 18));
  const int bw = std::max(2, gfx.px(focused ? theme::optionNum("buttons", "border_focus", 6) : theme::optionNum("buttons", "border", 4)));
  if (gfx.themeImage("button")) {
    gfx.drawNine(focused && gfx.themeImage("button_focus") ? "button_focus" : "button", r);
    if (focused && !gfx.themeImage("button_focus")) gfx.rrectBorder(r, rad, bw, border, Col{0, 0, 0, 0});
  } else {
    gfx.rrectBorder(r, rad, bw, border, fillc);
  }
  const bool labels = theme::option("buttons", "labels", "show") != "hide";
  const float scale = std::max(10.f, std::min(300.f, theme::optionNum("buttons", "icon_scale", 100))) / 100.f;
  int ih = (int)(r.h * 0.42f * scale);
  Col ic_c = active ? theme::accent : theme::text;
  int iy = labels ? r.y + (int)(r.h * 0.12f) : r.cy() - ih / 2;
  drawIcon(gfx, ic, {r.cx() - ih / 2 - ih / 8, iy, ih + ih / 4, ih}, ic_c);
  if (labels) {
    std::string l = gfx.fit(label, Font::BodyBold, r.w - gfx.px(16));
    gfx.textCenter(l, r.cx(), r.y + r.h - gfx.fontH(Font::BodyBold) - (int)(r.h * 0.08f), Font::BodyBold, theme::text);
  }
}

// Scrollbar for a list: nothing is drawn when every row fits. The pill's size shows how much of the list is on screen and
// its position follows the cursor row, so it moves with every Up/Down press.
void App::drawScrollbar(R t, int cursor, int visible, int total) {
  if (total <= visible || total <= 1 || t.h <= 0) return;
  gfx.rrect(t, gfx.px(6), theme::sliderTrack);
  int th = std::max(gfx.px(30), t.h * visible / total);
  th = std::min(th, t.h);
  int c = std::max(0, std::min(cursor, total - 1));
  int ty = t.y + (int)((int64_t)(t.h - th) * c / (total - 1));
  gfx.rrect({t.x, ty, t.w, th}, gfx.px(6), theme::accent);
}

void App::drawProgress(R bar, bool focused) {
  const int pr = gfx.px(theme::optionNum("nowplaying", "progress_radius", 0));
  auto box = [&](R r, Col c) { if (pr && r.w > 0) gfx.rrect(r, std::min(pr, std::min(r.w, r.h) / 2), c); else gfx.fill(r, c); };
  box(bar, theme::track);
  int64_t pos = livePos();
  int fw = st.dur > 0 ? (int)((double)bar.w * std::min<int64_t>(pos, st.dur) / st.dur) : 0;
  box({bar.x, bar.y, fw, bar.h}, theme::progressFill);
  if (focused) {
    gfx.rrectBorder({bar.x - gfx.px(6), bar.y - gfx.px(6), bar.w + gfx.px(12), bar.h + gfx.px(12)}, gfx.px(6), gfx.px(4),
                    theme::btnFocusBorder, Col{0, 0, 0, 0});
    // re-draw the bar over the (opaque) focus fill
    box(bar, theme::track);
    box({bar.x, bar.y, fw, bar.h}, theme::progressFill);
    gfx.rrect({bar.x + fw - gfx.px(8), bar.y - gfx.px(10), gfx.px(16), bar.h + gfx.px(20)}, gfx.px(5), theme::progressHandle);
  }
}

void App::scanVisPlugins() {
  visModes_ = {"Spectrum", "Bars", "Oscilloscope", "VU Meter"};
  visPlugins_.clear();
  const std::vector<std::string> roots = {settings.get("visualizers_dir", settings.get("music_dir", "/roms/music") + "/visualizers"),
                                          exeDir() + "/../visualizers"};
  for (auto& dir : findVisPlugins(roots)) {
    auto p = std::make_unique<VisPlugin>();
    if (!p->open(dir)) continue;
    bool dup = false;
    for (auto& q : visPlugins_) if (q->name() == p->name()) dup = true;
    if (dup) continue;  // unusable, or an earlier root already has that name
    visModes_.push_back(p->name());
    visPlugins_.push_back(std::move(p));
  }
}

VisPlugin* App::visPlugin(const std::string& name) {
  for (auto& p : visPlugins_) if (p->name() == name && p->ok()) return p.get();  // a script that failed counts as absent
  return nullptr;
}

// Hands the plugin the current menu choices and the Visualizer Colour setting.
void App::syncPlugin(VisPlugin* p) {
  for (int i = 0; i < p->optionCount(); i++) {
    const auto& o = p->option(i);
    p->setOption(o.key, visChoice("visualizer_" + o.key, (int)o.values.size(), [&o](int k) { return o.values[(size_t)k]; }));
  }
  p->setPastel(visColor() == "Pastel");
}

float App::spinRate() {
  const int d = controls.seekDir();
  if (d) return d * (2.f + std::min(3.f, (float)(nowMs() - controls.seekSince()) / 1000.f));
  return st.state == "playing" ? 1.f : 0.f;
}

std::string App::visChoice(const std::string& key, int n, const std::function<std::string(int)>& name) {
  const std::string cur = settings.get(key, "");
  for (int i = 0; i < n; i++) if (name(i) == cur) return cur;
  return n > 0 ? name(0) : "";
}

void App::stepVisChoice(const std::string& key, int n, const std::function<std::string(int)>& name, int dir) {
  if (n < 2) return;
  const std::string cur = visChoice(key, n, name);
  int i = 0;
  for (int k = 0; k < n; k++) if (name(k) == cur) i = k;
  settings.set(key, name((i + dir + n) % n));
  saveSettings();
}

VisPlugin::Track App::pluginTrack() { return {trackArtist(), trackTitle(), queueSource}; }  // the plugin builds its own label

std::string App::visColor() {
  std::string v = settings.get("vis_color", theme::option("info", "vis_color", "Default"));
  return v == "Pastel" ? v : "Default";
}

void App::drawVis(R b, const std::string& mode) {
  if (VisPlugin* p = visPlugin(mode))  // a plugin's small version (draw_bar); else the spectrum below
    if (syncPlugin(p), p->drawBar(gfx, b, vis.left, vis.right, nowMs())) return;
  if (mode == "Oscilloscope") {
    gfx.fill(b, theme::visPanel);
    gfx.fill({b.x, b.cy(), b.w, std::max(1, gfx.px(2))}, theme::visGrid);
    float px0 = (float)b.x, py0 = (float)b.cy();
    for (int i = 0; i < 64; i++) {
      float x1 = b.x + (float)b.w * i / 63.f, y1 = b.cy() - vis.scope[i] / 127.f * b.h * 0.45f;
      if (i) gfx.line(px0, py0, x1, y1, (float)std::max(2, gfx.px(4)), theme::accent);
      px0 = x1;
      py0 = y1;
    }
    return;
  }
  if (mode == "VU Meter") {
    gfx.fill(b, theme::visPanel);
    for (int ch = 0; ch < 2; ch++) {
      const int lab = gfx.px(64);  // label column: the letter sits clear of the bar
      R m{b.x + lab, b.y + b.h / 4 + ch * b.h / 2 - gfx.px(20), b.w - lab - gfx.px(20), gfx.px(40)};
      gfx.fill(m, theme::meterBg);
      int v = ch ? vis.right : vis.left;
      gfx.fill({m.x, m.y, m.w * v / 255, m.h}, v > 220 ? theme::meterPeak : theme::accent);
      gfx.textCenter(ch ? "R" : "L", b.x + lab / 2, m.cy() - gfx.fontH(Font::Small) / 2, Font::Small, theme::textDim);
    }
    return;
  }
  const int n = mode == "Bars" ? 16 : 32;  // one colour per bar
  const bool pastel = visColor() == "Pastel";
  const bool refl = theme::option("nowplaying", "reflection", "off") == "on";
  const int rh = refl ? b.h * 18 / 100 : 0;  // the bottom part of the box holds the reflection
  const int bh0 = b.h - rh;
  const float bw = (float)b.w / n;
  for (int i = 0; i < n; i++) {
    int v = mode == "Bars" ? (vis.bars[i * 2] + vis.bars[i * 2 + 1]) / 2 : vis.bars[i];
    int bh = std::max(gfx.px(4), (int)((float)bh0 * v / 255.f));
    int gap = std::max(1, (int)(bw * 0.18f));
    R bar{b.x + (int)(i * bw), b.y + bh0 - bh, std::max(2, (int)bw - gap), bh};
    float t = (float)i / (float)(n - 1);
    Col top, bot;
    if (pastel) {  // soft blue -> violet -> pink
      float hue = 205.f + 105.f * t;
      top = hsv(hue, 0.55f, 1.f);
      bot = hsv(hue, 0.78f, 0.95f);
    } else {
      float hue = 300.f * t;  // red -> magenta across the spectrum
      top = hsv(hue, 0.45f, 1.f);
      bot = hsv(hue, 0.9f, 0.85f);
    }
    gfx.vgrad(bar, top, bot);
    if (mode != "Bars")
      for (int y = bar.y + bar.h - gfx.px(30); y > bar.y; y -= gfx.px(30)) gfx.fill({bar.x, y, bar.w, std::max(1, gfx.px(2))}, Col{30, 30, 40, 120});
    if (rh > 0) {  // mirrored copy that fades out
      int mh = std::min(rh, bar.h);
      Col r0 = bot, r1 = bot;
      r0.a = 90;
      r1.a = 0;
      gfx.vgrad({bar.x, b.y + bh0 + std::max(1, gfx.px(2)), bar.w, mh}, r0, r1);
    }
  }
}

// ---------------------------------------------------------------- demo / screenshots

void App::loadDemoData() {
  static const char* names[] = {"Neon Horizons", "Pixel Dreams", "Retro Revival", "8 Bit Galaxy", "Synthwave City", "Electric Dawn",
                                "Lunar Escape", "Digital Sunset", "Future Memories", "Cosmic Outrun", "Arcade Nights", "Victory Lap"};
  static const int secs[] = {217, 252, 231, 260, 228, 255, 236, 243, 239, 267, 222, 250};
  queue.clear();
  for (int i = 0; i < 12; i++) queue.push_back({"/demo/" + std::to_string(i) + ".mp3", names[i], "Pixel Dreams", "Retro Revival", secs[i] * 1000LL});
  queue[0].artist = "Pixel Dreams";
  st = Status();
  st.ok = true;
  st.state = "playing";
  st.pos = 84000;
  st.dur = 217000;
  st.idx = 0;
  st.qlen = 12;
  st.vol = 80;
  st.uri = "/demo/0.mp3";
  lastPollPos_ = st.pos;
  lastPoll_ = nowMs();
  for (int i = 0; i < 32; i++) {
    float v = 0.35f + 0.3f * std::sin(i * 0.5f) + 0.25f * std::sin(i * 1.7f + 1) - (i > 24 ? (i - 24) * 0.04f : 0);
    vis.bars[i] = (uint8_t)(std::max(0.05f, std::min(1.f, v)) * 255);
  }
  for (int i = 0; i < 64; i++) vis.scope[i] = (int8_t)(std::sin(i * 0.4f) * 90 * (0.6f + 0.4f * std::sin(i * 0.11f)));
  vis.left = 180;
  vis.right = 150;
}

bool App::shootAll() {
  mkdirs(shotDir_);
  struct Shot { std::string name; std::function<void()> setup; };
  auto reset = [&] {
    while (stack_.size() > 1) stack_.pop_back();
    loadDemoData();
    settings.set("visualizer_type", "A");
    settings.set("visualizer_label", "Playlist");
  };
  auto eqDemo = [&](int bands) {
    reset();
    st.eq = true;
    st.preset = "Headphones";
    st.bands = bands;
    static const float g5[5] = {5, 0, 2, 1, 3}, g10[10] = {5, 5, 3, 0, 1, 2, 2, 1, 2, 3};
    for (int i = 0; i < 10; i++) st.gains[i] = bands == 10 ? g10[i] : (i < 5 ? g5[i] : 0.f);
    push(makeEqualizer());
  };
  std::vector<Shot> shots = {
      {"now-playing", [&] { reset(); }},
      {"main-menu", [&] { reset(); push(makeMainMenu()); }},
      {"equalizer", [&] { eqDemo(5); }},
      {"equalizer10", [&] { eqDemo(10); }},
      {"eq-save-popup", [&] { eqDemo(5); push(makeSavePresetPopup(*this)); }},
      {"playlist", [&] { reset(); push(makeQueueScreen()); }},
      {"visualizer", [&] { reset(); push(makeVisualizer()); }},
      {"visualizer-plugin", [&] {  // the first visualizer plugin found, full screen and in the Now Playing box
         reset();
         vis.left = 221;
         vis.right = 170;
         if (visModes_.size() > 4) { settings.set("visualization", visModes_[4]); push(makeVisualizer()); }
       }},
      {"visualizer-plugin-paused", [&] {  // LED off
         reset();
         st.state = "paused";
         if (visModes_.size() > 4) { settings.set("visualization", visModes_[4]); push(makeVisualizer()); }
       }},
      {"now-playing-plugin", [&] { reset(); vis.left = 221; vis.right = 170; }},
      {"main-menu-plugin", [&] {  // Writing row under Visualization
         reset();
         if (visModes_.size() > 4) settings.set("visualization", visModes_[4]);
         push(makeMainMenu());
       }},
      {"now-playing-plugin-pastel", [&] {
         reset();
         vis.left = 221; vis.right = 170;
         settings.set("vis_color", "Pastel");
         if (visModes_.size() > 4) settings.set("visualization", visModes_[4]);
       }},
      {"settings", [&] { reset(); push(makeSettings()); }},
      {"sleep-timer", [&] { reset(); push(makeSleepTimer()); }},
      {"volume", [&] { reset(); push(makeVolume()); }},
      {"muted", [&] { reset(); st.mute = true; }},
      {"keyboard", [&] { reset(); push(makeTextInput("Save queue as playlist", "Road Trip", false, nullptr)); }},
      {"folders", [&] { reset(); push(makeFolders("/roms/music")); }},
      {"library", [&] { reset(); push(makeLibraryRoot()); }},
  };
  // one full-screen shot per value of each option of the first plugin (e.g. every cassette type, every font); the others stay at their default
  if (visModes_.size() > 4)
    if (VisPlugin* p = visPlugin(visModes_[4]))
      for (int oi = 0; oi < p->optionCount(); oi++)
        for (const std::string& v : p->option(oi).values) {
          std::string tag = v;
          for (char& c : tag) if (c == ' ') c = '-';
          shots.push_back({"visualizer-plugin-" + p->option(oi).key + "-" + tag, [&, p, oi, v] {
            reset();
            vis.left = 221; vis.right = 170;
            settings.set("visualization", p->name());
            settings.set("visualizer_" + p->option(oi).key, v);
            push(makeVisualizer());
          }});
        }
  std::vector<uint8_t> px((size_t)gfx.W * gfx.H * 4);
  int n = 0;
  for (auto& s : shots) {
    s.setup();
    for (int k = 0; k < 2; k++) {  // second pass: textures/fonts are warm
      drawFrame();
    }
    SDL_RenderReadPixels(ren_, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), gfx.W * 4);
    char name[600];
    snprintf(name, sizeof(name), "%s/%02d-%s-%dx%d.png", shotDir_.c_str(), ++n, s.name.c_str(), gfx.W, gfx.H);
    if (!savePng(name, px.data(), gfx.W, gfx.H)) {
      logf("cannot write %s", name);
      return false;
    }
    logf("wrote %s", name);
  }
  return true;
}

}  // namespace dav
