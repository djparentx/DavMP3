// davmp3d: the playback engine daemon. Owns audio, queue, EQ, sleep timer and resume.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>
#include <map>

#include "common/util.h"
#include "engine/avrcp.h"
#include "engine/engine.h"

using namespace dav;

static volatile sig_atomic_t g_stop = 0;
static void onSig(int) { g_stop = 1; }

int main() {
  mkdirs(dataDir());
  logOpen(logDir() + "/davmp3d.log");
  {
    Ini s0;  // logging is off unless settings.ini says logging=true
    s0.load(dataDir() + "/settings.ini");
    logEnable(s0.getBool("logging", false));
  }
  logf("davmp3d starting (pid %d)", (int)getpid());

  // Another engine already running? Then leave it alone.
  {
    EngineClient probe;
    if (probe.connectNow()) {
      logf("engine already running; exiting");
      return 0;
    }
  }
  signal(SIGPIPE, SIG_IGN);
  signal(SIGTERM, onSig);
  signal(SIGINT, onSig);

  Ini settings;
  settings.load(dataDir() + "/settings.ini");
  EngineConfig cfg;
  const char* envSink = getenv("DAVMP3_AUDIO");
  cfg.sink = envSink && *envSink ? envSink : "alsa:" + settings.get("audio_device", "auto");
  cfg.dataDir = dataDir();
  cfg.watchJack = !getenv("DAVMP3_NO_JACK");
  cfg.applyRoute = !getenv("DAVMP3_NO_ROUTE");

  Engine engine(cfg);
  if (!engine.start()) return 1;

  AvrcpWatcher avrcp([&engine](const std::string& c) { engine.handle(c); }, dataDir() + "/settings.ini");
  avrcp.start();

  std::string path = sockPath();
  unlink(path.c_str());
  int lfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  strncpy(a.sun_path, path.c_str(), sizeof(a.sun_path) - 1);
  if (bind(lfd, (sockaddr*)&a, sizeof(a)) != 0 || listen(lfd, 8) != 0) {
    logf("cannot listen on %s: %s", path.c_str(), strerror(errno));
    return 1;
  }
  chmod(path.c_str(), 0600);
  logf("listening on %s", path.c_str());

  std::map<int, std::string> clients;  // fd -> partial line buffer
  while (!g_stop && !engine.quitRequested()) {
    std::vector<pollfd> fds{{lfd, POLLIN, 0}};
    for (auto& c : clients) fds.push_back({c.first, POLLIN, 0});
    if (poll(fds.data(), (nfds_t)fds.size(), 200) <= 0) continue;
    if (fds[0].revents & POLLIN) {
      int cfd = accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
      if (cfd >= 0) clients[cfd] = "";
    }
    for (size_t i = 1; i < fds.size(); i++) {
      if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
      int fd = fds[i].fd;
      char tmp[4096];
      ssize_t n = recv(fd, tmp, sizeof(tmp), 0);
      if (n <= 0) {
        close(fd);
        clients.erase(fd);
        continue;
      }
      std::string& buf = clients[fd];
      buf.append(tmp, (size_t)n);
      size_t nl;
      while ((nl = buf.find('\n')) != std::string::npos) {
        std::string line = buf.substr(0, nl);
        buf.erase(0, nl + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::string reply = engine.handle(line);
        send(fd, reply.data(), reply.size(), MSG_NOSIGNAL);
      }
    }
  }
  logf("davmp3d shutting down");
  for (auto& c : clients) close(c.first);
  close(lfd);
  unlink(path.c_str());
  engine.stop();
  return 0;
}
