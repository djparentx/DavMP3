#include "ui/power.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstring>
#include <string>

#include "common/util.h"

namespace dav {

static bool bit(const unsigned long* b, int n) { return b[n / (8 * sizeof(long))] & (1UL << (n % (8 * sizeof(long)))); }

bool PowerWatcher::start() {
  DIR* d = opendir("/dev/input");
  if (!d) return false;
  while (dirent* e = readdir(d)) {
    if (strncmp(e->d_name, "event", 5) != 0) continue;
    std::string p = std::string("/dev/input/") + e->d_name;
    int fd = open(p.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    unsigned long keys[(KEY_MAX + 8 * sizeof(long)) / (8 * sizeof(long)) + 1] = {0};
    bool isPower = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 && bit(keys, KEY_POWER) && !bit(keys, BTN_SOUTH);
    if (isPower && ioctl(fd, EVIOCGRAB, 1) == 0) {
      char name[128] = "";
      ioctl(fd, EVIOCGNAME(sizeof(name)), name);
      logf("power button grabbed: %s (%s)", p.c_str(), name);
      fd_ = fd;
      break;
    }
    close(fd);
  }
  closedir(d);
  if (fd_ < 0) {
    logf("no power-button device could be grabbed; Power stays with ogage");
    return false;
  }
  quit_ = false;
  th_ = std::thread([this] { run(); });
  return true;
}

void PowerWatcher::run() {
  while (!quit_) {
    pollfd p{fd_, POLLIN, 0};
    if (poll(&p, 1, 200) <= 0) continue;
    input_event ev;
    while (read(fd_, &ev, sizeof(ev)) == (ssize_t)sizeof(ev))
      if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 1) presses_++;
  }
}

void PowerWatcher::stop() {
  quit_ = true;
  if (th_.joinable()) th_.join();
  if (fd_ >= 0) {
    ioctl(fd_, EVIOCGRAB, 0);
    close(fd_);
  }
  fd_ = -1;
}

}  // namespace dav
