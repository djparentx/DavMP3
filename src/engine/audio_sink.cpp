#include "engine/audio_sink.h"

#include <alsa/asoundlib.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fcntl.h>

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
      if (drop_) snd_pcm_drop(pcm_);
      else snd_pcm_drain(pcm_);
      snd_pcm_close(pcm_);
    }
  }
  void abandon() override { drop_ = true; }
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
  bool drop_ = false;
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

// ---- AutoSink: follow the system sound path (PulseAudio runs as the user on DavOS) ----
static std::string pulseServer() {
  const char* e = getenv("PULSE_SERVER");
  if (e && *e) return e;
  return "unix:/run/user/" + std::to_string((int)getuid()) + "/pulse/native";
}

static bool probeBluetooth() {  // is PulseAudio's default sink a Bluetooth (BlueZ) one?
  std::string cmd = "timeout 2 pactl --server='" + pulseServer() + "' get-default-sink 2>/dev/null";
  FILE* p = popen(cmd.c_str(), "r");
  if (!p) return false;
  char buf[256] = {0};
  bool bt = fgets(buf, sizeof(buf), p) && strncmp(buf, "bluez", 5) == 0;
  pclose(p);
  return bt;
}

AutoSink::~AutoSink() {
  stop_ = true;
  int c = child_.load();
  if (c > 0) kill(c, SIGTERM);
  if (th_.joinable()) th_.join();
}

void AutoSink::startWatcher() {
  setenv("PULSE_SERVER", pulseServer().c_str(), 0);  // the ALSA "pulse" plug-in reads this
  wantBt_ = probeBluetooth();
  logf("auto output: %s at start", wantBt_ ? "Bluetooth (pulse)" : "system default");
  th_ = std::thread([this] { watchLoop(); });
}

void AutoSink::watchLoop() {
  while (!stop_) {
    int fd[2];
    if (pipe(fd) != 0) return;
    pid_t pid = fork();
    if (pid == 0) {  // pactl subscribe prints one line per change in PulseAudio
      dup2(fd[1], 1);
      close(fd[0]);
      close(fd[1]);
      int nul = open("/dev/null", O_WRONLY);
      if (nul >= 0) dup2(nul, 2);
      execlp("pactl", "pactl", ("--server=" + pulseServer()).c_str(), "subscribe", (char*)nullptr);
      _exit(127);
    }
    close(fd[1]);
    if (pid < 0) { close(fd[0]); return; }
    child_ = pid;
    FILE* f = fdopen(fd[0], "r");
    char line[512];
    while (!stop_ && f && fgets(line, sizeof(line), f)) {
      if (!strstr(line, " on sink ") && !strstr(line, " on server")) continue;
      std::this_thread::sleep_for(std::chrono::milliseconds(300));  // debounce: a connect sends a burst of events
      bool bt = probeBluetooth();
      if (bt != wantBt_) logf("auto output: switching to %s", bt ? "Bluetooth (pulse)" : "system default");
      wantBt_ = bt;
    }
    if (f) fclose(f);
    child_ = 0;
    kill(pid, SIGTERM);
    waitpid(pid, nullptr, 0);
    for (int i = 0; i < 50 && !stop_; i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));  // retry in 5 s
  }
}

bool AutoSink::write(const int16_t* d, int frames) {
  bool want = wantBt_.load();
  if (!in_ || want != curBt_) {
    if (in_) in_->abandon();
    in_.reset();
    in_ = factory_(want ? "pulse" : "default");
    if (!in_ && want) {  // pulse not usable: fall back to the system default
      logf("auto output: 'pulse' could not be opened, using 'default'");
      want = false;
      in_ = factory_("default");
    }
    if (in_ && want != curBt_) logf("auto output: now playing on %s", want ? "Bluetooth (pulse)" : "system default");
    curBt_ = want;
    if (!in_) return false;  // the caller retries; this tries to open again
  }
  return in_->write(d, frames);
}

std::string AutoSink::name() const { return std::string("auto:") + (curBt_ ? "pulse" : "default"); }

std::unique_ptr<AudioSink> openSink(const std::string& spec) {
  if (spec == "null") return std::make_unique<NullSink>();
  if (spec == "auto" || spec == "alsa:auto") {
    auto s = std::make_unique<AutoSink>([](const std::string& dev) -> std::unique_ptr<AudioSink> {
      auto a = std::make_unique<AlsaSink>();
      if (a->open(dev)) return a;
      logf("ALSA device '%s' could not be opened", dev.c_str());
      return nullptr;
    });
    s->startWatcher();
    return s;
  }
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
