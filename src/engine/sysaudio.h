// System audio helpers: mixer volume (read only), Playback Path routing, jack detection.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace dav {

// Reads the 'Playback' simple mixer level as 0..100, or -1 if unavailable.
// Volume keys stay with ogage; DavMP3 only displays the level.
class VolumeReader {
 public:
  ~VolumeReader();
  int percent();
  bool set(int pct);  // 0-100, same control that percent() reads

 private:
  bool open();
  void* mixer_ = nullptr;  // snd_mixer_t*
  void* elem_ = nullptr;   // snd_mixer_elem_t*
  bool tried_ = false;
  long lastTry_ = 0;
};

// Sets the enumerated control 'Playback Path' (OFF/SPK/HP/SPK_HP on the R36) by item name.
bool setPlaybackPath(const std::string& item);

// Watches the input device that reports SW_HEADPHONE_INSERT and calls back on every change.
class JackWatcher {
 public:
  ~JackWatcher() { stop(); }
  bool start(std::function<void(bool inserted)> cb, bool* initialInserted);
  void stop();

 private:
  void run();
  int fd_ = -1;
  std::atomic<bool> quit_{false};
  std::thread th_;
  std::function<void(bool)> cb_;
};

}  // namespace dav
