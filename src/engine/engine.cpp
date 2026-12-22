#include "engine/engine.h"

#include <chrono>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#include "common/util.h"

namespace dav {

namespace {
const int kBlock = 1024;  // frames per write == ALSA period
const int kRampFrames = 1300;      // ~30 ms pause/resume ramp
const int kSleepFadeSec = 5;

std::string ok(const std::string& rest = "") { return rest.empty() ? "OK\n" : "OK\t" + rest + "\n"; }
std::string err(const std::string& why) { return "ERR\t" + why + "\n"; }

const char* repeatName(Repeat r) { return r == Repeat::Off ? "off" : r == Repeat::All ? "all" : "one"; }

bool parseOnOff(const std::string& s) {
  std::string l = lower(s);
  return l == "1" || l == "on" || l == "true";
}
}  // namespace

Engine::Engine(const EngineConfig& cfg) : cfg_(cfg) {
  for (auto& m : custom_) for (auto& s : m) s.fill(0);
}

Engine::~Engine() { stop(); }

// ---------------------------------------------------------------- lifecycle

bool Engine::start() {
  mkdirs(cfg_.dataDir);
  sink_ = openSink(cfg_.sink);
  if (!sink_) {
    logf("falling back to the silent 'null' sink so the engine stays controllable");
    sink_ = openSink("null");
  }
  logf("audio sink: %s", sink_->name().c_str());

  {
    Ini settings;  // optional overrides for other hardware
    settings.load(cfg_.dataDir + "/settings.ini");
    routeSpk_ = settings.get("route_speaker", "SPK_HP");
    routeHp_ = settings.get("route_headphones", "HP");
    std::lock_guard<std::mutex> l(mu_);
    loadState();
  }

  bool hp = false;
  if (cfg_.watchJack) {
    bool initial = false;
    bool found = jack_.start(
        [this](bool inserted) {
          std::lock_guard<std::mutex> l(mu_);
          applyRouteLocked(inserted, true);
        },
        &initial);
    if (found) hp = initial;
    else logf("no headphone switch found; route stays speaker");
  }
  {
    std::lock_guard<std::mutex> l(mu_);
    applyRouteLocked(hp, false);
  }

  running_ = true;
  audioTh_ = std::thread([this] { audioLoop(); });
  tickTh_ = std::thread([this] { tickLoop(); });
  return true;
}

void Engine::stop() {
  if (!running_.exchange(false)) return;
  tickCv_.notify_all();
  if (tickTh_.joinable()) tickTh_.join();
  if (audioTh_.joinable()) audioTh_.join();
  jack_.stop();
  saveState();
}

// ---------------------------------------------------------------- audio thread

void Engine::audioLoop() {
  std::vector<int16_t> out((size_t)kBlock * 2);
  while (running_) {
    render(out.data(), kBlock);
    if (!sink_->write(out.data(), kBlock)) {
      logf("audio write failed; retrying in 200 ms");
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
  }
}

static float clampf(float v) { return v > 1.f ? 1.f : (v < -1.f ? -1.f : v); }

void Engine::render(int16_t* out, int frames) {
  static thread_local std::vector<float> buf, xb;
  buf.assign((size_t)frames * 2, 0.f);
  float* b = buf.data();

  std::lock_guard<std::mutex> lk(mu_);
  const bool producing = cur_ && (state_ == PlayState::Playing || pauseGain_ > 0.0001f);
  int produced = 0;
  int guard = 0;
  while (producing && cur_ && produced < frames && guard++ < 16) {
    if (gapLeft_ > 0) {  // gapless off: short silence between tracks
      int n = std::min(gapLeft_, frames - produced);
      gapLeft_ -= n;
      produced += n;
      continue;
    }
    const int want = frames - produced;

    // crossfade trigger: only on a natural end, never with Repeat One
    if (!xfActive_ && crossfadeSec_ > 0 && repeat_ != Repeat::One && next_ && curDurMs_ > 0 &&
        !(sleepActive_ && sleepEndOfTrack_)) {
      int64_t rem = (curDurMs_ - cur_->posMs()) * kRate / 1000;
      if (rem > 0 && rem <= (int64_t)crossfadeSec_ * kRate) {
        xfActive_ = true;
        xfTotal_ = rem;
        xfDone_ = 0;
      }
    }

    if (xfActive_ && next_) {
      xb.assign((size_t)want * 2, 0.f);
      int na = cur_->read(b + (size_t)produced * 2, want);
      int nb = next_->read(xb.data(), want);
      for (int i = 0; i < na; i++) {  // equal-power, mixed before the EQ
        float t = std::min(1.f, (float)(xfDone_ + i) / (float)std::max<int64_t>(1, xfTotal_));
        float ga = std::cos(t * (float)M_PI * 0.5f), gb = std::sin(t * (float)M_PI * 0.5f);
        float* o = b + (size_t)(produced + i) * 2;
        float bl = i < nb ? xb[(size_t)i * 2] : 0.f, br = i < nb ? xb[(size_t)i * 2 + 1] : 0.f;
        o[0] = o[0] * ga + bl * gb;
        o[1] = o[1] * ga + br * gb;
      }
      xfDone_ += na;
      int tail = 0;
      if (na < want || xfDone_ >= xfTotal_) {
        if (na < want && nb > na) {
          memcpy(b + (size_t)(produced + na) * 2, xb.data() + (size_t)na * 2, (size_t)(nb - na) * 2 * sizeof(float));
          tail = nb - na;
        }
        // promote the prefetched decoder
        cur_ = std::move(next_);
        idx_ = nextIdx_;
        curDurMs_ = cur_->durationMs() > 0 ? cur_->durationMs() : queue_[(size_t)idx_].durMs;
        xfActive_ = false;
        markDirtyLocked();
      }
      produced += na + tail;
      if (na == 0 && tail == 0 && !cur_) break;
      continue;
    }

    int n = cur_->read(b + (size_t)produced * 2, want);
    produced += n;
    if (n < want) {
      finishTrackLocked();
      if (state_ != PlayState::Playing) break;
    }
  }

  // pause / resume ramp and sleep fade
  const float rampStep = 1.f / (float)kRampFrames;
  const float fadeStep = 1.f / (float)(kSleepFadeSec * kRate);
  const float target = state_ == PlayState::Playing ? 1.f : 0.f;
  for (int i = 0; i < frames; i++) {
    if (pauseGain_ < target) pauseGain_ = std::min(target, pauseGain_ + rampStep);
    else if (pauseGain_ > target) pauseGain_ = std::max(target, pauseGain_ - rampStep);
    if (sleepFading_) {
      fadeGain_ -= fadeStep;
      if (fadeGain_ <= 0.f) {
        fadeGain_ = 1.f;
        sleepFading_ = false;
        sleepActive_ = false;
        state_ = PlayState::Paused;  // keeps position for resume
        sleepDone_ = true;
        markDirtyLocked();
      }
    }
    float g = pauseGain_ * (sleepFading_ ? fadeGain_ : 1.f);
    b[i * 2] *= g;
    b[i * 2 + 1] *= g;
  }

  eq_.process(b, frames);
  vis_.push(b, frames);
  {  // music level and mute: DavMP3's own gain, smoothed over ~50 ms so it never clicks
    const float tgt = mute_ ? 0.f : (float)level_ / 100.f, step = 1.f / (0.05f * (float)kRate);
    for (int i = 0; i < frames; i++) {
      if (userGain_ < tgt) userGain_ = std::min(tgt, userGain_ + step);
      else if (userGain_ > tgt) userGain_ = std::max(tgt, userGain_ - step);
      b[i * 2] *= userGain_;
      b[i * 2 + 1] *= userGain_;
    }
  }
  for (int i = 0; i < frames * 2; i++) out[i] = (int16_t)(clampf(b[i]) * 32767.f);
}

// Current decoder ran dry during a normal (non-crossfade) read.
void Engine::finishTrackLocked() {
  const bool stopAfter = sleepActive_ && sleepEndOfTrack_;
  int nx = -1;
  for (int attempt = 0; attempt < 8; attempt++) {
    if (!pickNextLocked(true, &nx)) {
      // end of queue
      cur_.reset();
      next_.reset();
      state_ = PlayState::Stopped;
      curDurMs_ = 0;
      xfActive_ = false;
      if (stopAfter) {
        sleepActive_ = false;
        sleepDone_ = true;
      }
      markDirtyLocked();
      return;
    }
    std::unique_ptr<Decoder> d;
    if (next_ && nextIdx_ == nx && nextQver_ == qver_) {
      d = std::move(next_);
    } else {  // not prefetched in time: open here (rare)
      d = std::make_unique<Decoder>();
      if (!d->open(queue_[(size_t)nx].path)) {
        lastError_ = "cannot open " + queue_[(size_t)nx].path;
        logf("%s; skipping", lastError_.c_str());
        idx_ = nx;  // so pickNext moves on from here
        continue;
      }
    }
    cur_ = std::move(d);
    next_.reset();
    idx_ = nx;
    curDurMs_ = cur_->durationMs() > 0 ? cur_->durationMs() : queue_[(size_t)idx_].durMs;
    xfActive_ = false;
    if (!gapless_) gapLeft_ = kRate / 4;
    if (stopAfter) {
      sleepActive_ = false;
      sleepDone_ = true;
      state_ = PlayState::Paused;  // next track is loaded, waiting at its start
    }
    markDirtyLocked();
    return;
  }
  cur_.reset();
  state_ = PlayState::Stopped;
}

// ---------------------------------------------------------------- tick thread

void Engine::tickLoop() {
  std::unique_lock<std::mutex> lk(mu_, std::defer_lock);
  while (running_) {
    {
      std::unique_lock<std::mutex> wl(tickMu_);
      tickCv_.wait_for(wl, std::chrono::milliseconds(100));
    }
    if (!running_) break;
    prefetch();

    lk.lock();
    if (sleepActive_ && !sleepEndOfTrack_ && !sleepFading_ && std::chrono::steady_clock::now() >= sleepDeadline_) {
      if (state_ == PlayState::Playing) sleepFading_ = true;
      else {
        sleepActive_ = false;
        sleepDone_ = true;
      }
    }
    bool doDisplay = false;
    if (sleepDone_) {
      sleepDone_ = false;
      doDisplay = sleepDisplayOff_;
      sleepActive_ = false;
    }
    int64_t now = nowMs();
    bool save = (dirty_ && now - lastSave_ > 500) || (state_ == PlayState::Playing && now - lastSave_ > 10000);
    lk.unlock();
    if (doDisplay) {
      logf("sleep timer finished: display off");
      screenOff();
    }
    if (save) saveState();
    if (now - lastRss_ > 300000) {  // memory budget check: engine target < 25 MB
      lastRss_ = now;
      std::string st;
      if (readFile("/proc/self/status", st)) {
        size_t k = st.find("VmRSS:");
        if (k != std::string::npos) logf("memory: %s", trim(st.substr(k, st.find('\n', k) - k)).c_str());
      }
    }
  }
}

void Engine::prefetch() {
  std::string path;
  int nx = -1;
  uint32_t qv = 0;
  {
    std::lock_guard<std::mutex> l(mu_);
    if (state_ != PlayState::Playing || !cur_ || next_ || sleepFading_) return;
    if (curDurMs_ <= 0) return;
    int64_t remMs = curDurMs_ - cur_->posMs();
    if (remMs > 10000 + (int64_t)crossfadeSec_ * 1000) return;
    if (!pickNextLocked(true, &nx)) return;
    path = queue_[(size_t)nx].path;
    qv = qver_;
  }
  auto d = std::make_unique<Decoder>();
  bool good = d->open(path);
  std::lock_guard<std::mutex> l(mu_);
  if (!good) {
    lastError_ = "cannot open " + path;
    return;
  }
  if (qver_ != qv || next_ || !cur_) return;
  next_ = std::move(d);
  nextIdx_ = nx;
  nextQver_ = qv;
}

// ---------------------------------------------------------------- queue helpers (mu_ held)

void Engine::rebuildShuffleLocked() {
  shufOrder_.resize(queue_.size());
  for (size_t i = 0; i < queue_.size(); i++) shufOrder_[i] = (int)i;
  std::shuffle(shufOrder_.begin(), shufOrder_.end(), rng_);
  if (idx_ >= 0 && idx_ < (int)queue_.size()) {
    auto it = std::find(shufOrder_.begin(), shufOrder_.end(), idx_);
    std::iter_swap(shufOrder_.begin(), it);
  }
}

bool Engine::pickNextLocked(bool natural, int* out) {
  const int n = (int)queue_.size();
  if (n == 0) return false;
  if (idx_ < 0 || idx_ >= n) {
    *out = 0;
    return true;
  }
  if (natural && repeat_ == Repeat::One) {
    *out = idx_;
    return true;
  }
  if (shuffle_) {
    if ((int)shufOrder_.size() != n) rebuildShuffleLocked();
    auto it = std::find(shufOrder_.begin(), shufOrder_.end(), idx_);
    int p = it == shufOrder_.end() ? -1 : (int)(it - shufOrder_.begin());
    if (p + 1 < n) {
      *out = shufOrder_[(size_t)p + 1];
      return true;
    }
    if (repeat_ == Repeat::All) {
      rebuildShuffleLocked();
      *out = n > 1 ? shufOrder_[1] : shufOrder_[0];
      return true;
    }
    return false;
  }
  if (idx_ + 1 < n) {
    *out = idx_ + 1;
    return true;
  }
  if (repeat_ == Repeat::All) {
    *out = 0;
    return true;
  }
  return false;
}

int Engine::pickPrevLocked() {
  const int n = (int)queue_.size();
  if (n == 0) return -1;
  if (shuffle_) {
    if ((int)shufOrder_.size() != n) rebuildShuffleLocked();
    auto it = std::find(shufOrder_.begin(), shufOrder_.end(), idx_);
    int p = it == shufOrder_.end() ? 0 : (int)(it - shufOrder_.begin());
    if (p > 0) return shufOrder_[(size_t)p - 1];
    return repeat_ == Repeat::All ? shufOrder_[(size_t)n - 1] : shufOrder_[0];
  }
  if (idx_ > 0) return idx_ - 1;
  return repeat_ == Repeat::All ? n - 1 : 0;
}

// ---------------------------------------------------------------- presets / eq / route

Preset Engine::presetLocked(const std::string& name) const {
  const int m = eq_.bands() == 10 ? 1 : 0;
  const auto& all = builtinPresets(eq_.bands());
  for (size_t i = 0; i < all.size(); i++) {
    if (all[i].name == name) {
      if (name == "Custom 1") return {name, custom_[m][0]};
      if (name == "Custom 2") return {name, custom_[m][1]};
      return all[i];
    }
  }
  return all[0];
}

void Engine::applyEqLocked() { eq_.setGains(presetLocked(eqPreset_).gains); }

void Engine::applyRouteLocked(bool hp, bool fromJack) {
  route_ = hp ? "hp" : "spk";
  if (cfg_.applyRoute) {
    // On the R36 'SPK' alone is silent; 'SPK_HP' drives the speaker (measured on the device).
    const std::string& item = hp ? routeHp_ : routeSpk_;
    bool done = setPlaybackPath(item);
    logf("route -> %s: Playback Path '%s' %s", hp ? "headphones" : "speaker", item.c_str(),
         done ? "set" : "NOT changed (control or item missing?)");
  }
  eqPreset_ = hp ? hpPreset_ : spkPreset_;
  applyEqLocked();
  (void)fromJack;
}

// ---------------------------------------------------------------- persistence

void Engine::saveState() {
  Ini ini;
  std::string q;
  {
    std::lock_guard<std::mutex> l(mu_);
    dirty_ = false;
    lastSave_ = nowMs();
    ini.setInt("idx", idx_);
    ini.set("pos_ms", std::to_string(cur_ ? cur_->posMs() : savedPos_));
    ini.setBool("shuffle", shuffle_);
    ini.set("repeat", repeatName(repeat_));
    ini.setBool("gapless", gapless_);
    ini.setInt("crossfade", crossfadeSec_);
    ini.setInt("level", level_);
    ini.setBool("eq_on", eq_.enabled());
    ini.set("spk_preset", spkPreset_);
    ini.set("hp_preset", hpPreset_);
    ini.setBool("sleep_display_off", sleepDisplayOff_);
    ini.setInt("eq_bands", eq_.bands());
    for (int m = 0; m < 2; m++)
      for (int s = 0; s < 2; s++) {
        std::string v;
        const int n = m ? 10 : 5;
        for (int i = 0; i < n; i++) v += (i ? "," : "") + std::to_string(custom_[m][s][(size_t)i]);
        ini.set((m ? "custom10_" : "custom") + std::to_string(s + 1), v);  // "custom1/2" = 5-band slots
      }
    for (auto& it : queue_)
      q += sanitize(it.path) + "\t" + sanitize(it.title) + "\t" + sanitize(it.artist) + "\t" + sanitize(it.album) +
           "\t" + std::to_string(it.durMs) + "\n";
  }
  writeFileAtomic(cfg_.dataDir + "/queue.tsv", q);
  ini.save(cfg_.dataDir + "/state.ini");
}

void Engine::loadState() {
  Ini ini;
  ini.load(cfg_.dataDir + "/state.ini");
  std::string q;
  readFile(cfg_.dataDir + "/queue.tsv", q);
  for (auto& line : split(q, '\n')) {
    if (line.empty()) continue;
    auto f = split(line, '\t');
    QItem it;
    it.path = f[0];
    if (f.size() > 1) it.title = f[1];
    if (f.size() > 2) it.artist = f[2];
    if (f.size() > 3) it.album = f[3];
    if (f.size() > 4) it.durMs = atoll(f[4].c_str());
    queue_.push_back(it);
  }
  shuffle_ = ini.getBool("shuffle", false);
  std::string r = ini.get("repeat", "off");
  repeat_ = r == "all" ? Repeat::All : r == "one" ? Repeat::One : Repeat::Off;
  gapless_ = ini.getBool("gapless", true);
  crossfadeSec_ = std::max(0, std::min(12, ini.getInt("crossfade", 0)));  // default Off
  level_ = std::max(5, std::min(100, ini.getInt("level", 100)));
  userGain_ = (float)level_ / 100.f;  // no fade-in from silence at start
  eq_.setEnabled(ini.getBool("eq_on", false));
  eq_.setMode(ini.getInt("eq_bands", 5) == 10 ? 10 : 5);
  spkPreset_ = ini.get("spk_preset", "Flat");
  hpPreset_ = ini.get("hp_preset", "Flat");
  sleepDisplayOff_ = ini.getBool("sleep_display_off", false);
  for (int m = 0; m < 2; m++)
    for (int s = 0; s < 2; s++) {
      auto parts = split(ini.get((m ? "custom10_" : "custom") + std::to_string(s + 1), "0"), ',');
      for (int i = 0; i < kBands && i < (int)parts.size(); i++) custom_[m][s][(size_t)i] = (float)atof(parts[(size_t)i].c_str());
    }
  int idx = ini.getInt("idx", -1);
  int64_t pos = atoll(ini.get("pos_ms", "0").c_str());
  savedPos_ = pos;
  if (idx >= 0 && idx < (int)queue_.size()) {
    idx_ = idx;
    auto d = std::make_unique<Decoder>();
    if (d->open(queue_[(size_t)idx].path)) {
      if (pos > 0) d->seek(pos);
      curDurMs_ = d->durationMs() > 0 ? d->durationMs() : queue_[(size_t)idx].durMs;
      cur_ = std::move(d);
      state_ = PlayState::Paused;  // resume paused at the saved position
      logf("resume: track %d at %lld ms (paused)", idx, (long long)pos);
    } else {
      logf("resume: cannot open %s", queue_[(size_t)idx].path.c_str());
    }
  }
  if (shuffle_) rebuildShuffleLocked();
}

// ---------------------------------------------------------------- commands

// The volume control follows the output: PulseAudio (Bluetooth) or the sound card.
void Engine::syncVolumeTarget() {
  const std::string n = sink_ ? sink_->name() : std::string();
  vol_.setPulse(n == "auto:pulse" || n == "alsa:pulse");
}

std::string Engine::statusLocked() {
  const char* st = state_ == PlayState::Playing ? "playing" : state_ == PlayState::Paused ? "paused" : "stopped";
  int64_t pos = cur_ ? cur_->posMs() : 0;
  std::ostringstream o;
  o << "state=" << st << "\tpos=" << pos << "\tdur=" << curDurMs_ << "\tidx=" << idx_ << "\tqlen=" << queue_.size()
    << "\tqver=" << qver_ << "\tshuffle=" << (shuffle_ ? 1 : 0) << "\trepeat=" << repeatName(repeat_)
    << "\tgapless=" << (gapless_ ? 1 : 0) << "\txf=" << crossfadeSec_ << "\teq=" << (eq_.enabled() ? 1 : 0)
    << "\tpreset=" << eqPreset_ << "\tspk=" << spkPreset_ << "\thp=" << hpPreset_ << "\troute=" << route_
    << "\tvol=" << (syncVolumeTarget(), vol_.percent()) << "\tvolsrc=" << vol_.source() << "\tlvl=" << level_ << "\tmute=" << (mute_ ? 1 : 0);
  o << "\tgains=";
  for (int i = 0; i < eq_.bands(); i++) o << (i ? "," : "") << eq_.gains()[(size_t)i];
  o << "\tbands=" << eq_.bands();
  o << "\tsleep=";
  if (!sleepActive_) o << "off";
  else if (sleepEndOfTrack_) o << "track";
  else {
    auto left = std::chrono::duration_cast<std::chrono::seconds>(sleepDeadline_ - std::chrono::steady_clock::now()).count();
    o << std::max<long>(0, (long)left);
  }
  o << "\tsleepdisp=" << (sleepDisplayOff_ ? 1 : 0);
  if (idx_ >= 0 && idx_ < (int)queue_.size()) {
    const QItem& q = queue_[(size_t)idx_];
    o << "\turi=" << sanitize(q.path);
  }
  if (!lastError_.empty()) o << "\terr=" << sanitize(lastError_);
  return o.str();
}

std::string Engine::cmdPlay(int idx) {
  std::string path;
  uint32_t qv;
  {
    std::lock_guard<std::mutex> l(mu_);
    if (queue_.empty()) return err("queue empty");
    if (idx < 0) {
      // plain PLAY: resume if we have a loaded track
      if (cur_ && state_ == PlayState::Paused) {
        state_ = PlayState::Playing;
        markDirtyLocked();
        return ok();
      }
      if (state_ == PlayState::Playing) return ok();
      idx = idx_ >= 0 ? idx_ : 0;
    }
    if (idx >= (int)queue_.size()) return err("bad index");
    path = queue_[(size_t)idx].path;
    qv = qver_;
  }
  auto d = std::make_unique<Decoder>();
  if (!d->open(path)) {  // opened outside the lock: the audio thread never waits on disk
    std::lock_guard<std::mutex> l(mu_);
    lastError_ = "cannot open " + path;
    return err("cannot open file");
  }
  std::lock_guard<std::mutex> l(mu_);
  if (qver_ != qv && (idx >= (int)queue_.size() || queue_[(size_t)idx].path != path)) return err("queue changed");
  cur_ = std::move(d);
  next_.reset();
  idx_ = idx;
  curDurMs_ = cur_->durationMs() > 0 ? cur_->durationMs() : queue_[(size_t)idx].durMs;
  xfActive_ = false;
  gapLeft_ = 0;
  sleepFading_ = false;
  fadeGain_ = 1.f;
  state_ = PlayState::Playing;
  lastError_.clear();
  markDirtyLocked();
  return ok();
}

std::string Engine::cmdMove(int, bool next) {
  int target;
  {
    std::lock_guard<std::mutex> l(mu_);
    if (queue_.empty()) return err("queue empty");
    if (next) {
      if (!pickNextLocked(false, &target)) return err("end of queue");
    } else {
      if (cur_ && cur_->posMs() > 3000) {
        cur_->seek(0);
        xfActive_ = false;
        next_.reset();
        if (state_ != PlayState::Playing) state_ = PlayState::Playing;
        return ok();
      }
      target = pickPrevLocked();
    }
  }
  return cmdPlay(target);
}

std::string Engine::cmdSeek(int64_t ms, bool relative) {
  std::lock_guard<std::mutex> l(mu_);
  if (!cur_) return err("nothing loaded");
  int64_t t = relative ? cur_->posMs() + ms : ms;
  if (t < 0) t = 0;
  if (curDurMs_ > 0 && t > curDurMs_ - 500) t = std::max<int64_t>(0, curDurMs_ - 500);
  cur_->seek(t);
  xfActive_ = false;  // a seek cancels a running crossfade
  next_.reset();
  markDirtyLocked();
  return ok();
}

std::string Engine::handle(const std::string& line) {
  auto a = split(line, '\t');
  if (a.empty() || a[0].empty()) return err("empty");
  const std::string cmd = [&] {
    std::string c = a[0];
    for (auto& ch : c) ch = (char)toupper((unsigned char)ch);
    return c;
  }();
  auto arg = [&](size_t i) { return i < a.size() ? a[i] : std::string(); };

  if (cmd == "PING") return ok("pong");
  if (cmd == "STATUS") {
    std::lock_guard<std::mutex> l(mu_);
    return ok(statusLocked());
  }
  if (cmd == "VOL") {
    std::lock_guard<std::mutex> l(mu_);
    syncVolumeTarget();
    return vol_.set(atoi(arg(1).c_str())) ? ok() : err("no mixer");
  }
  if (cmd == "LEVEL") {  // LEVEL 5..100: DavMP3's own output level
    int v = atoi(arg(1).c_str());
    if (v < 5 || v > 100) return err("level 5..100");
    std::lock_guard<std::mutex> l(mu_);
    level_ = v;
    markDirtyLocked();
    return ok();
  }
  if (cmd == "MUTE") {  // MUTE on|off|toggle
    const std::string m = arg(1);
    mute_ = m == "toggle" ? !mute_ : parseOnOff(m);
    return ok();
  }
  if (cmd == "PLAY") return cmdPlay(a.size() > 1 ? atoi(a[1].c_str()) : -1);
  if (cmd == "PAUSE") {
    std::lock_guard<std::mutex> l(mu_);
    if (state_ == PlayState::Playing) state_ = PlayState::Paused;
    markDirtyLocked();
    return ok();
  }
  if (cmd == "TOGGLE") {
    bool playing;
    {
      std::lock_guard<std::mutex> l(mu_);
      playing = state_ == PlayState::Playing;
      if (playing) {
        state_ = PlayState::Paused;
        markDirtyLocked();
      }
    }
    return playing ? ok() : cmdPlay(-1);
  }
  if (cmd == "STOP") {
    std::lock_guard<std::mutex> l(mu_);
    state_ = PlayState::Stopped;
    cur_.reset();
    next_.reset();
    xfActive_ = false;
    pauseGain_ = 0;
    savedPos_ = 0;
    markDirtyLocked();
    return ok();
  }
  if (cmd == "NEXT") return cmdMove(0, true);
  if (cmd == "PREV") return cmdMove(0, false);
  if (cmd == "SEEK") return cmdSeek(atoll(arg(1).c_str()), false);
  if (cmd == "SEEKREL") return cmdSeek(atoll(arg(1).c_str()), true);
  if (cmd == "RANDOM") {
    int pick;
    {
      std::lock_guard<std::mutex> l(mu_);
      if (queue_.empty()) return err("queue empty");
      int n = (int)queue_.size();
      pick = (int)(rng_() % (unsigned)n);
      if (n > 1 && pick == idx_) pick = (pick + 1 + (int)(rng_() % (unsigned)(n - 1))) % n;
    }
    return cmdPlay(pick);
  }

  // ---- queue ----
  if (cmd == "QCLEAR") {
    std::lock_guard<std::mutex> l(mu_);
    queue_.clear();
    shufOrder_.clear();
    cur_.reset();
    next_.reset();
    idx_ = -1;
    state_ = PlayState::Stopped;
    curDurMs_ = 0;
    xfActive_ = false;
    qver_++;
    markDirtyLocked();
    return ok();
  }
  if (cmd == "QADD") {
    if (arg(1).empty()) return err("path");
    std::lock_guard<std::mutex> l(mu_);
    QItem it;
    it.path = a[1];
    it.title = arg(2);
    it.artist = arg(3);
    it.album = arg(4);
    it.durMs = atoll(arg(5).c_str());
    queue_.push_back(it);
    shufOrder_.clear();
    next_.reset();
    qver_++;
    markDirtyLocked();
    return ok("n=" + std::to_string(queue_.size()));
  }
  if (cmd == "QREMOVE") {
    int i = atoi(arg(1).c_str());
    std::lock_guard<std::mutex> l(mu_);
    if (i < 0 || i >= (int)queue_.size()) return err("bad index");
    queue_.erase(queue_.begin() + i);
    shufOrder_.clear();
    next_.reset();
    qver_++;
    markDirtyLocked();
    if (i < idx_) {
      idx_--;
    } else if (i == idx_) {  // removed the playing track: move on to the one that took its place
      bool wasPlaying = state_ == PlayState::Playing;
      cur_.reset();
      xfActive_ = false;
      if (idx_ >= (int)queue_.size()) idx_ = (int)queue_.size() - 1;
      if (idx_ >= 0 && wasPlaying) {
        auto d = std::make_unique<Decoder>();
        if (d->open(queue_[(size_t)idx_].path)) {
          cur_ = std::move(d);
          curDurMs_ = cur_->durationMs() > 0 ? cur_->durationMs() : queue_[(size_t)idx_].durMs;
        } else {
          state_ = PlayState::Stopped;
        }
      } else {
        state_ = PlayState::Stopped;
      }
    }
    return ok("n=" + std::to_string(queue_.size()));
  }
  if (cmd == "QMOVE") {
    int from = atoi(arg(1).c_str()), to = atoi(arg(2).c_str());
    std::lock_guard<std::mutex> l(mu_);
    int n = (int)queue_.size();
    if (from < 0 || from >= n || to < 0 || to >= n) return err("bad index");
    QItem it = queue_[(size_t)from];
    queue_.erase(queue_.begin() + from);
    queue_.insert(queue_.begin() + to, it);
    if (idx_ == from) idx_ = to;
    else if (from < idx_ && to >= idx_) idx_--;
    else if (from > idx_ && to <= idx_) idx_++;
    shufOrder_.clear();
    next_.reset();
    qver_++;
    markDirtyLocked();
    return ok();
  }
  if (cmd == "QLIST") {
    std::lock_guard<std::mutex> l(mu_);
    std::string r;
    for (size_t i = 0; i < queue_.size(); i++) {
      const QItem& q = queue_[i];
      r += "Q\t" + std::to_string(i) + "\t" + sanitize(q.path) + "\t" + sanitize(q.title) + "\t" + sanitize(q.artist) +
           "\t" + sanitize(q.album) + "\t" + std::to_string(q.durMs) + "\n";
    }
    return r + ok("n=" + std::to_string(queue_.size()));
  }

  // ---- modes ----
  if (cmd == "SHUFFLE") {
    std::lock_guard<std::mutex> l(mu_);
    shuffle_ = parseOnOff(arg(1));
    if (shuffle_) rebuildShuffleLocked();
    next_.reset();
    markDirtyLocked();
    return ok();
  }
  if (cmd == "REPEAT") {
    std::string v = lower(arg(1));
    std::lock_guard<std::mutex> l(mu_);
    repeat_ = v == "all" ? Repeat::All : v == "one" ? Repeat::One : Repeat::Off;
    next_.reset();
    markDirtyLocked();
    return ok();
  }
  if (cmd == "GAPLESS") {
    std::lock_guard<std::mutex> l(mu_);
    gapless_ = parseOnOff(arg(1));
    markDirtyLocked();
    return ok();
  }
  if (cmd == "CROSSFADE") {
    int s = atoi(arg(1).c_str());
    if (s < 0 || s > 12) return err("0..12");
    std::lock_guard<std::mutex> l(mu_);
    crossfadeSec_ = s;
    markDirtyLocked();
    return ok();
  }

  // ---- EQ ----
  if (cmd == "EQ") {
    std::lock_guard<std::mutex> l(mu_);
    eq_.setEnabled(parseOnOff(arg(1)));
    markDirtyLocked();
    return ok();
  }
  if (cmd == "EQMODE") {  // EQMODE 5|10: switch between the 5- and 10-band equalizer
    int n = atoi(arg(1).c_str());
    if (n != 5 && n != 10) return err("5 or 10");
    std::lock_guard<std::mutex> l(mu_);
    if (eq_.bands() != n) {
      eq_.setMode(n);
      applyEqLocked();  // keeps the current preset name; custom slots are per mode
      markDirtyLocked();
    }
    return ok();
  }
  if (cmd == "EQBAND") {
    int i = atoi(arg(1).c_str());
    std::lock_guard<std::mutex> l(mu_);
    if (i < 0 || i >= eq_.bands()) return err("band out of range");
    auto g = eq_.gains();
    g[(size_t)i] = (float)atof(arg(2).c_str());
    eq_.setGains(g);
    eqPreset_ = "Manual";
    return ok();
  }
  if (cmd == "EQPRESET") {
    std::lock_guard<std::mutex> l(mu_);
    bool known = false;
    for (auto& p : builtinPresets(eq_.bands())) known |= p.name == arg(1);
    if (!known) return err("unknown preset");
    eqPreset_ = arg(1);
    applyEqLocked();
    return ok();
  }
  if (cmd == "EQRESET") {
    std::lock_guard<std::mutex> l(mu_);
    eq_.setGains(Gains{});
    eqPreset_ = "Flat";
    return ok();
  }
  if (cmd == "EQSAVE") {  // store the current sliders into Custom 1 or Custom 2
    int n = atoi(arg(1).c_str());
    if (n < 1 || n > 2) return err("slot 1..2");
    std::lock_guard<std::mutex> l(mu_);
    custom_[eq_.bands() == 10 ? 1 : 0][n - 1] = eq_.gains();
    eqPreset_ = "Custom " + std::to_string(n);
    markDirtyLocked();
    return ok();
  }
  if (cmd == "SPKPRESET" || cmd == "HPPRESET") {
    std::lock_guard<std::mutex> l(mu_);
    bool known = false;
    for (auto& p : builtinPresets(eq_.bands())) known |= p.name == arg(1);
    if (!known) return err("unknown preset");
    (cmd == "SPKPRESET" ? spkPreset_ : hpPreset_) = arg(1);
    if ((cmd == "SPKPRESET") == (route_ == "spk")) {  // active route: apply now
      eqPreset_ = arg(1);
      applyEqLocked();
    }
    markDirtyLocked();
    return ok();
  }
  if (cmd == "ROUTE") {  // manual override / testing: ROUTE hp|spk
    std::lock_guard<std::mutex> l(mu_);
    applyRouteLocked(lower(arg(1)) == "hp", false);
    return ok();
  }

  // ---- sleep timer (lives in the engine, so it survives the UI closing) ----
  if (cmd == "SLEEP") {
    std::string v = lower(arg(1));
    std::lock_guard<std::mutex> l(mu_);
    sleepFading_ = false;
    fadeGain_ = 1.f;
    if (v == "off" || v.empty()) {
      sleepActive_ = false;
    } else if (v == "track") {
      sleepActive_ = true;
      sleepEndOfTrack_ = true;
    } else {
      int mins = atoi(v.c_str());
      if (mins <= 0 || mins > 24 * 60) return err("minutes");
      sleepActive_ = true;
      sleepEndOfTrack_ = false;
      sleepDeadline_ = std::chrono::steady_clock::now() + std::chrono::minutes(mins);
    }
    return ok();
  }
  if (cmd == "LOGGING") {  // LOGGING on|off: switch the log files on or off at runtime
    logEnable(parseOnOff(arg(1)));
    return ok();
  }
  if (cmd == "SLEEPDISPLAY") {
    std::lock_guard<std::mutex> l(mu_);
    sleepDisplayOff_ = parseOnOff(arg(1));
    markDirtyLocked();
    return ok();
  }

  if (cmd == "VIS") {
    auto t0 = std::chrono::steady_clock::now();
    auto f = vis_.snapshot();
    {  // diagnostics, logged every 300 calls: snapshot time (4096-point FFT) and the gap between polls from the UI
      static int n = 0; static int64_t sum = 0, worst = 0, gapSum = 0, gapWorst = 0;
      static std::chrono::steady_clock::time_point lastPoll{};
      int64_t dt = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
      sum += dt; worst = std::max(worst, dt);
      if (lastPoll.time_since_epoch().count()) {
        int64_t gap = std::chrono::duration_cast<std::chrono::microseconds>(t0 - lastPoll).count();
        gapSum += gap; gapWorst = std::max(gapWorst, gap);
      }
      lastPoll = t0;
      if (++n == 300) {
        logf("vis snapshot: avg %.0f us, worst %lld us over 300 calls; poll gap avg %.1f ms, worst %.1f ms", (double)sum / n, (long long)worst,
             (double)gapSum / (n - 1) / 1000.0, (double)gapWorst / 1000.0);
        n = 0; sum = 0; worst = 0; gapSum = 0; gapWorst = 0;
      }
    }
    static const char* hex = "0123456789abcdef";
    std::string bars, scope;
    for (auto v : f.bars) {
      bars += hex[v >> 4];
      bars += hex[v & 15];
    }
    for (auto v : f.scope) {
      uint8_t u = (uint8_t)v;
      scope += hex[u >> 4];
      scope += hex[u & 15];
    }
    return ok("l=" + std::to_string(f.left) + "\tr=" + std::to_string(f.right) + "\tbars=" + bars + "\tscope=" + scope);
  }
  if (cmd == "QUIT") {
    quit_ = true;
    return ok();
  }
  return err("unknown command");
}

}  // namespace dav
