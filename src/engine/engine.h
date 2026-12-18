// Playback engine: queue, gapless/crossfade, EQ, sleep timer, resume, headphone route.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "engine/audio_sink.h"
#include "engine/decoder.h"
#include "engine/eq.h"
#include "engine/sysaudio.h"
#include "engine/vis.h"

namespace dav {

struct QItem {
  std::string path, title, artist, album;
  int64_t durMs = 0;
};

enum class PlayState { Stopped, Playing, Paused };
enum class Repeat { Off, All, One };

struct EngineConfig {
  std::string sink = "alsa";   // see audio_sink.h
  std::string dataDir;         // state.ini / queue.tsv
  bool watchJack = true;
  bool applyRoute = true;      // actually write 'Playback Path'
};

class Engine {
 public:
  explicit Engine(const EngineConfig& cfg);
  ~Engine();
  bool start();
  void stop();
  // One protocol line (tab separated). Returns reply lines, each ending in '\n'.
  // The final line starts with OK or ERR.
  std::string handle(const std::string& line);
  bool quitRequested() const { return quit_; }

  // direct access for tests
  void renderForTest(int16_t* out, int frames) { render(out, frames); }
  void prefetchForTest() { prefetch(); }

 private:
  // --- audio thread ---
  void audioLoop();
  void render(int16_t* out, int frames);
  void finishTrackLocked();           // current decoder hit EOF during render
  // --- tick thread: prefetch, sleep timer, autosave ---
  void tickLoop();
  void prefetch();
  // --- helpers (mu_ held) ---
  bool pickNextLocked(bool natural, int* out);
  int pickPrevLocked();
  void rebuildShuffleLocked();
  bool openCurrentLocked(int idx, int64_t startMs, bool play);
  void markDirtyLocked() { dirty_ = true; }
  std::string statusLocked();
  void applyEqLocked();
  void applyRouteLocked(bool hp, bool fromJack);
  Preset presetLocked(const std::string& name) const;

  // persistence
  void saveState();
  void loadState();

  // commands
  std::string cmdPlay(int idx);
  std::string cmdMove(int idx, bool next);
  std::string cmdSeek(int64_t ms, bool relative);

  EngineConfig cfg_;
  std::mutex mu_;
  std::unique_ptr<AudioSink> sink_;
  std::thread audioTh_, tickTh_;
  std::atomic<bool> running_{false}, quit_{false};

  // queue / playback (mu_)
  std::vector<QItem> queue_;
  std::vector<int> shufOrder_;
  int idx_ = -1;
  uint32_t qver_ = 0;
  PlayState state_ = PlayState::Stopped;
  bool shuffle_ = false, gapless_ = true;
  Repeat repeat_ = Repeat::Off;
  int crossfadeSec_ = 0;
  std::unique_ptr<Decoder> cur_, next_;
  int nextIdx_ = -1;
  uint32_t nextQver_ = 0;
  bool prefetching_ = false;
  int64_t curDurMs_ = 0;
  std::string lastError_;

  // crossfade state (audio thread under mu_)
  bool xfActive_ = false;
  int64_t xfTotal_ = 0, xfDone_ = 0;
  int gapLeft_ = 0;  // silence frames when gapless is off

  // gain ramps
  float pauseGain_ = 0.f;    // 0..1
  std::atomic<int> level_{100};  // "music level" 5..100 %, software gain after the EQ
  std::atomic<bool> mute_{false};  // not saved: always starts unmuted
  float userGain_ = 1.f;     // smoothed gain actually applied (audio thread)
  float fadeGain_ = 1.f;     // sleep fade
  bool sleepFading_ = false;

  // sleep timer
  bool sleepActive_ = false, sleepEndOfTrack_ = false, sleepDisplayOff_ = false;
  std::chrono::steady_clock::time_point sleepDeadline_;

  // EQ
  Equalizer eq_;
  std::string eqPreset_ = "Flat";
  std::string spkPreset_ = "Flat", hpPreset_ = "Flat";
  Gains custom_[2][2]{};  // [mode 5/10][slot 1/2]
  std::string route_ = "spk";  // "spk" or "hp"
  std::string routeSpk_ = "SPK_HP", routeHp_ = "HP";  // Playback Path items

  VisTap vis_;
  VolumeReader vol_;
  void syncVolumeTarget();
  JackWatcher jack_;
  std::mt19937 rng_{std::random_device{}()};
  bool dirty_ = false;
  int64_t lastSave_ = 0;
  std::condition_variable tickCv_;
  std::mutex tickMu_;
  bool sleepDone_ = false;
  int64_t savedPos_ = 0;
  int64_t lastRss_ = -300000;
};

}  // namespace dav
