#include "engine/audio_sink.h"

#include <alsa/asoundlib.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#include "common/util.h"

namespace dav {

namespace {

class AlsaSink : public AudioSink {
 public:
  ~AlsaSink() override {
    if (pcm_) {
      snd_pcm_drain(pcm_);
      snd_pcm_close(pcm_);
    }
  }
  bool open(const std::string& dev) {
    dev_ = dev;
    if (snd_pcm_open(&pcm_, dev.c_str(), SND_PCM_STREAM_PLAYBACK, 0) < 0) return false;
    snd_pcm_hw_params_t* hw;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_hw_params_any(pcm_, hw);
    snd_pcm_hw_params_set_access(pcm_, hw, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(pcm_, hw, SND_PCM_FORMAT_S16_LE);
    snd_pcm_hw_params_set_channels(pcm_, hw, 2);
    unsigned rate = kRate;
    snd_pcm_hw_params_set_rate_near(pcm_, hw, &rate, nullptr);
    snd_pcm_uframes_t period = 1024, buffer = 4096;  // as measured on the device
    snd_pcm_hw_params_set_period_size_near(pcm_, hw, &period, nullptr);
    snd_pcm_hw_params_set_buffer_size_near(pcm_, hw, &buffer);
    if (snd_pcm_hw_params(pcm_, hw) < 0) {
      snd_pcm_close(pcm_);
      pcm_ = nullptr;
      return false;
    }
    logf("alsa '%s': rate=%u period=%lu buffer=%lu", dev.c_str(), rate, (unsigned long)period,
         (unsigned long)buffer);
    return true;
  }
  bool write(const int16_t* d, int frames) override {
    while (frames > 0) {
      snd_pcm_sframes_t n = snd_pcm_writei(pcm_, d, (snd_pcm_uframes_t)frames);
      if (n == -EPIPE || n == -ESTRPIPE) {
        if (n == -ESTRPIPE) {
          while (snd_pcm_resume(pcm_) == -EAGAIN) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        snd_pcm_prepare(pcm_);
        continue;
      }
      if (n == -EAGAIN) continue;
      if (n < 0) {
        if (snd_pcm_recover(pcm_, (int)n, 1) < 0) return false;
        continue;
      }
      d += n * 2;
      frames -= (int)n;
    }
    return true;
  }
  std::string name() const override { return "alsa:" + dev_; }

 private:
  snd_pcm_t* pcm_ = nullptr;
  std::string dev_;
};

class NullSink : public AudioSink {
 public:
  bool write(const int16_t*, int frames) override {
    auto now = std::chrono::steady_clock::now();
    if (next_ < now) next_ = now;
    next_ += std::chrono::microseconds((int64_t)frames * 1000000 / kRate);
    std::this_thread::sleep_until(next_);
    return true;
  }
  std::string name() const override { return "null"; }

 private:
  std::chrono::steady_clock::time_point next_ = std::chrono::steady_clock::now();
};

class RawSink : public AudioSink {
 public:
  ~RawSink() override {
    if (f_) {
      header(dataBytes_);
      fclose(f_);
    }
  }
  bool open(const std::string& path) {
    f_ = fopen(path.c_str(), "wb");
    if (!f_) return false;
    header(0);
    return true;
  }
  bool write(const int16_t* d, int frames) override {
    fwrite(d, 4, (size_t)frames, f_);
    dataBytes_ += (uint32_t)frames * 4;
    // test sink: runs DAVMP3_RAW_SPEED times faster than real time (default 10)
    static const int speed = [] { const char* e = getenv("DAVMP3_RAW_SPEED"); return e && atoi(e) > 0 ? atoi(e) : 10; }();
    std::this_thread::sleep_for(std::chrono::microseconds((int64_t)frames * 1000000 / kRate / speed));
    return true;
  }
  std::string name() const override { return "raw"; }

 private:
  void header(uint32_t data) {
    fseek(f_, 0, SEEK_SET);
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f_); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f_); };
    fwrite("RIFF", 1, 4, f_);
    u32(36 + data);
    fwrite("WAVEfmt ", 1, 8, f_);
    u32(16);
    u16(1);
    u16(2);
    u32(kRate);
    u32(kRate * 4);
    u16(4);
    u16(16);
    fwrite("data", 1, 4, f_);
    u32(data);
    fseek(f_, 0, SEEK_END);
  }
  FILE* f_ = nullptr;
  uint32_t dataBytes_ = 0;
};

}  // namespace

std::unique_ptr<AudioSink> openSink(const std::string& spec) {
  if (spec == "null") return std::make_unique<NullSink>();
  if (spec.compare(0, 4, "raw:") == 0) {
    auto s = std::make_unique<RawSink>();
    if (s->open(spec.substr(4))) return s;
    return nullptr;
  }
  std::string dev = "default";
  if (spec.compare(0, 5, "alsa:") == 0) dev = spec.substr(5);
  auto s = std::make_unique<AlsaSink>();
  if (s->open(dev)) return s;
  logf("ALSA device '%s' could not be opened", dev.c_str());
  return nullptr;
}

}  // namespace dav
