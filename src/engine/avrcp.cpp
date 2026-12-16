#include "engine/avrcp.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <vector>
#include <map>

#include "common/util.h"

namespace dav {

AvrcpWatcher::AvrcpWatcher(Run run, std::string settingsPath, std::string inputDir)
    : run_(std::move(run)), settings_(std::move(settingsPath)), dir_(std::move(inputDir)) {}

void AvrcpWatcher::start() {
  if (th_.joinable()) return;
  stop_ = false;
  th_ = std::thread([this] { loop(); });
}

void AvrcpWatcher::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
}

std::string AvrcpWatcher::commandForKey(int code) {
  switch (code) {
    case KEY_PLAYPAUSE: return "TOGGLE";
    case KEY_PLAYCD: return "PLAY";
    case KEY_PAUSECD: return "PAUSE";
    case KEY_NEXTSONG: return "NEXT";
    case KEY_PREVIOUSSONG: return "PREV";
    case KEY_STOPCD: return "STOP";
    case KEY_FASTFORWARD: return "SEEKREL\t10000";
    case KEY_REWIND: return "SEEKREL\t-10000";
    default: return "";
  }
}

void AvrcpWatcher::onKey(int code, int value, int64_t nowMs) {
  if (value != 1) return;  // presses only; ignore release and auto-repeat
  std::string cmd = commandForKey(code);
  if (cmd.empty()) return;
  if (code == lastCode_ && nowMs - lastAt_ < 150) return;  // some headsets send a key twice
  lastCode_ = code;
  lastAt_ = nowMs;
  logf("avrcp: key %d -> %s", code, cmd.c_str());
  run_(cmd);
}

static bool isAvrcpName(const std::string& n) { return n.find("AVRCP") != std::string::npos; }

void AvrcpWatcher::loop() {
  std::map<std::string, int> open_;  // path -> fd
  auto nextScan = std::chrono::steady_clock::now();
  bool enabled = true;
  while (!stop_) {
    auto now = std::chrono::steady_clock::now();
    if (now >= nextScan) {
      nextScan = now + std::chrono::seconds(2);
      Ini s;
      s.load(settings_);
      enabled = s.getBool("avrcp", true);
      if (!enabled) {
        for (auto& kv : open_) close(kv.second);
        open_.clear();
      } else if (DIR* d = opendir(dir_.c_str())) {
        while (dirent* e = readdir(d)) {
          if (strncmp(e->d_name, "event", 5) != 0) continue;
          std::string p = dir_ + "/" + e->d_name;
          if (open_.count(p)) continue;
          int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
          if (fd < 0) continue;  // not readable (other device): leave it alone
          char name[256] = {0};
          if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0 || !isAvrcpName(name)) { close(fd); continue; }
          logf("avrcp: headset buttons on %s (%s)", p.c_str(), name);
          open_[p] = fd;
        }
        closedir(d);
      }
    }
    if (open_.empty()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      continue;
    }
    std::vector<pollfd> pf;
    std::vector<std::string> paths;
    for (auto& kv : open_) { pf.push_back({kv.second, POLLIN, 0}); paths.push_back(kv.first); }
    if (poll(pf.data(), (nfds_t)pf.size(), 500) <= 0) continue;
    for (size_t i = 0; i < pf.size(); i++) {
      if (pf[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {  // headset disconnected
        logf("avrcp: %s gone", paths[i].c_str());
        close(pf[i].fd);
        open_.erase(paths[i]);
        continue;
      }
      if (!(pf[i].revents & POLLIN)) continue;
      input_event ev;
      ssize_t n;
      while ((n = read(pf[i].fd, &ev, sizeof ev)) == (ssize_t)sizeof ev)
        if (ev.type == EV_KEY) onKey(ev.code, ev.value, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
      if (n < 0 && errno != EAGAIN && errno != EINTR) {
        logf("avrcp: %s read failed, closing", paths[i].c_str());
        close(pf[i].fd);
        open_.erase(paths[i]);
      }
    }
  }
  for (auto& kv : open_) close(kv.second);
}

}  // namespace dav
