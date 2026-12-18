// System audio helpers: mixer volume (read only), Playback Path routing, jack detection.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace dav {

// The system volume as 0..100, or -1 if unavailable. Which control it is depends on where the sound goes:
//  - speaker / headphones: the hardware card's 'Playback' control (hw:0), the one ogage and ES change
//  - Bluetooth (PulseAudio): the pulse mixer's 'Master' control, i.e. the default sink's volume
// The ALSA 'default' device is never used here: with PulseAudio installed it is the pulse mixer, which made the
// slider move a control that does not set the loudness of the speaker.
class VolumeReader {
 public:
  ~VolumeReader();
  int percent();
  bool set(int pct);  // 0-100, same control that percent() reads
  void setPulse(bool pulse);  // sound goes out through PulseAudio (Bluetooth): control the pulse sink instead
  std::string source() const { return src_; }  // e.g. "hw:0/Playback", "pulse/Master", "none"

 private:
  bool open();
  void* mixer_ = nullptr;  // snd_mixer_t*
  void* elem_ = nullptr;   // snd_mixer_elem_t*
  bool tried_ = false, pulse_ = false;
  long lastTry_ = 0;
  std::string src_ = "none";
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
