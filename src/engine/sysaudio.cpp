#include "engine/sysaudio.h"

#include <alsa/asoundlib.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>

#include "common/util.h"

namespace dav {

// ---- volume ----
VolumeReader::~VolumeReader() {
  if (mixer_) snd_mixer_close((snd_mixer_t*)mixer_);
}

void VolumeReader::setPulse(bool pulse) {
  if (pulse == pulse_) return;
  pulse_ = pulse;
  if (mixer_) snd_mixer_close((snd_mixer_t*)mixer_);
  mixer_ = elem_ = nullptr;
  tried_ = false;
  src_ = "none";
}

bool VolumeReader::open() {
  snd_mixer_t* m = nullptr;
  if (snd_mixer_open(&m, 0) < 0) return false;
  const char* card = pulse_ ? "pulse" : "hw:0";
  if (snd_mixer_attach(m, card) < 0 || snd_mixer_selem_register(m, nullptr, nullptr) < 0 || snd_mixer_load(m) < 0) {
    logf("volume: cannot open mixer '%s'", card);
    snd_mixer_close(m);
    return false;
  }
  snd_mixer_selem_id_t* id;
  snd_mixer_selem_id_alloca(&id);
  snd_mixer_selem_id_set_index(id, 0);
  snd_mixer_elem_t* e = nullptr;
  const char* name = nullptr;
  static const char* const kNames[] = {"Playback", "Master"};
  for (int i = pulse_ ? 1 : 0; i < 2; i++) {
    const char* n = kNames[i];
    snd_mixer_selem_id_set_name(id, n);
    e = snd_mixer_find_selem(m, id);
    if (e) { name = n; break; }
  }
  if (!e) {
    logf("volume: mixer '%s' has no usable playback control", card);
    snd_mixer_close(m);
    return false;
  }
  mixer_ = m;
  elem_ = e;
  src_ = std::string(card) + "/" + name;
  logf("volume: controlling %s", src_.c_str());
  return true;
}

int VolumeReader::percent() {
  if (!mixer_) {
    long now = (long)nowMs();
    if (tried_ && now - lastTry_ < 10000) return -1;  // do not hammer ALSA when there is no mixer
    tried_ = true;
    lastTry_ = now;
    if (!open()) return -1;
  }
  snd_mixer_t* m = (snd_mixer_t*)mixer_;
  snd_mixer_handle_events(m);
  snd_mixer_elem_t* e = (snd_mixer_elem_t*)elem_;
  long lo, hi, v;
  if (snd_mixer_selem_get_playback_volume_range(e, &lo, &hi) < 0 || hi <= lo) return -1;
  if (snd_mixer_selem_get_playback_volume(e, SND_MIXER_SCHN_FRONT_LEFT, &v) < 0) return -1;
  return (int)((v - lo) * 100 / (hi - lo));
}

bool VolumeReader::set(int pct) {
  if (!mixer_ && !open()) return false;
  snd_mixer_elem_t* e = (snd_mixer_elem_t*)elem_;
  long lo, hi;
  if (snd_mixer_selem_get_playback_volume_range(e, &lo, &hi) < 0 || hi <= lo) return false;
  pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
  return snd_mixer_selem_set_playback_volume_all(e, lo + ((hi - lo) * pct + 50) / 100) >= 0;  // nearest step
}

// ---- Playback Path ----
bool setPlaybackPath(const std::string& item) {
  const char* cards[] = {"default", "hw:0"};
  for (const char* card : cards) {
    snd_ctl_t* ctl = nullptr;
    if (snd_ctl_open(&ctl, card, 0) < 0) continue;
    snd_ctl_elem_id_t* id;
    snd_ctl_elem_info_t* info;
    snd_ctl_elem_value_t* val;
    snd_ctl_elem_id_alloca(&id);
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&val);
    snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_id_set_name(id, "Playback Path");
    snd_ctl_elem_info_set_id(info, id);
    bool done = false;
    if (snd_ctl_elem_info(ctl, info) == 0 && snd_ctl_elem_info_get_type(info) == SND_CTL_ELEM_TYPE_ENUMERATED) {
      unsigned n = snd_ctl_elem_info_get_items(info);
      for (unsigned i = 0; i < n && !done; i++) {
        snd_ctl_elem_info_set_item(info, i);
        if (snd_ctl_elem_info(ctl, info) < 0) break;
        if (item == snd_ctl_elem_info_get_item_name(info)) {
          snd_ctl_elem_value_set_id(val, id);
          snd_ctl_elem_value_set_enumerated(val, 0, i);
          done = snd_ctl_elem_write(ctl, val) >= 0;
        }
      }
    }
    snd_ctl_close(ctl);
    if (done) return true;
  }
  return false;
}

// ---- jack ----
static bool hasBit(const unsigned long* bits, int b) { return bits[b / (8 * sizeof(long))] & (1UL << (b % (8 * sizeof(long)))); }

bool JackWatcher::start(std::function<void(bool)> cb, bool* initial) {
  cb_ = std::move(cb);
  DIR* d = opendir("/dev/input");
  if (!d) return false;
  while (dirent* e = readdir(d)) {
    if (strncmp(e->d_name, "event", 5) != 0) continue;
    std::string p = std::string("/dev/input/") + e->d_name;
    int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long)) + 1] = {0};
    if (ioctl(fd, EVIOCGBIT(EV_SW, sizeof(sw)), sw) >= 0 && hasBit(sw, SW_HEADPHONE_INSERT)) {
      unsigned long state[sizeof(sw) / sizeof(long)] = {0};
      if (ioctl(fd, EVIOCGSW(sizeof(state)), state) >= 0 && initial) *initial = hasBit(state, SW_HEADPHONE_INSERT);
      fd_ = fd;
      logf("jack switch on %s", p.c_str());
      break;
    }
    close(fd);
  }
  closedir(d);
  if (fd_ < 0) return false;
  quit_ = false;
  th_ = std::thread([this] { run(); });
  return true;
}

void JackWatcher::run() {
  while (!quit_) {
    pollfd p{fd_, POLLIN, 0};
    if (poll(&p, 1, 300) <= 0) continue;
    input_event ev;
    while (read(fd_, &ev, sizeof(ev)) == (ssize_t)sizeof(ev)) {
      if (ev.type == EV_SW && ev.code == SW_HEADPHONE_INSERT) cb_(ev.value != 0);
    }
  }
}

void JackWatcher::stop() {
  quit_ = true;
  if (th_.joinable()) th_.join();
  if (fd_ >= 0) close(fd_);
  fd_ = -1;
}

}  // namespace dav
