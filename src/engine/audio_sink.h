// Output back-ends. Spec string: "alsa[:device]" (default), "null" (real-time, silent),
// "raw:/path/out.wav" (writes a WAV as fast as possible, for tests).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace dav {

class AudioSink {
 public:
  virtual ~AudioSink() = default;
  virtual bool write(const int16_t* interleaved, int frames) = 0;  // blocks until accepted
  virtual std::string name() const = 0;
  virtual void abandon() {}  // about to be thrown away: drop queued audio instead of playing it out
};

// "auto": follows the system sound path. Plays through the ALSA "pulse" device while PulseAudio's default sink is a
// Bluetooth one, and through "default" (speaker / headphone jack) otherwise. The output is swapped between two blocks.
class AutoSink : public AudioSink {
 public:
  using Factory = std::function<std::unique_ptr<AudioSink>(const std::string& alsaDevice)>;
  explicit AutoSink(Factory f) : factory_(std::move(f)) {}
  ~AutoSink() override;
  void setBluetooth(bool bt) { wantBt_ = bt; }  // thread-safe; takes effect before the next block
  void startWatcher();                           // asks PulseAudio now, then follows `pactl subscribe`
  bool write(const int16_t* interleaved, int frames) override;
  std::string name() const override;

 private:
  void watchLoop();
  Factory factory_;
  std::unique_ptr<AudioSink> in_;
  std::atomic<bool> wantBt_{false};
  bool curBt_ = false;
  std::thread th_;
  std::atomic<bool> stop_{false};
  std::atomic<int> child_{0};
};

std::unique_ptr<AudioSink> openSink(const std::string& spec);

}  // namespace dav
