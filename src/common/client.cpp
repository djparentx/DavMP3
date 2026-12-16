#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstring>

#include "common/util.h"

namespace dav {

EngineClient::~EngineClient() { close(); }

void EngineClient::close() {
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
  buf_.clear();
}

bool EngineClient::connectNow() {
  close();
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0) return false;
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::string p = sockPath();
  if (p.size() >= sizeof(a.sun_path)) {
    ::close(fd);
    return false;
  }
  strcpy(a.sun_path, p.c_str());
  if (connect(fd, (sockaddr*)&a, sizeof(a)) != 0) {
    ::close(fd);
    return false;
  }
  signal(SIGPIPE, SIG_IGN);
  fd_ = fd;
  return true;
}

bool EngineClient::cmd(const std::string& line, std::vector<std::string>* lines, int timeoutMs) {
  if (fd_ < 0) return false;
  std::string out = line + "\n";
  size_t off = 0;
  while (off < out.size()) {
    ssize_t n = send(fd_, out.data() + off, out.size() - off, MSG_NOSIGNAL);
    if (n <= 0) {
      close();
      return false;
    }
    off += (size_t)n;
  }
  if (lines) lines->clear();
  for (;;) {
    size_t nl;
    while ((nl = buf_.find('\n')) != std::string::npos) {
      std::string l = buf_.substr(0, nl);
      buf_.erase(0, nl + 1);
      if (lines) lines->push_back(l);
      if (l.compare(0, 2, "OK") == 0 || l.compare(0, 3, "ERR") == 0) return l[0] == 'O';
    }
    pollfd p{fd_, POLLIN, 0};
    int r = poll(&p, 1, timeoutMs);
    if (r <= 0) {
      close();
      return false;
    }
    char tmp[4096];
    ssize_t n = recv(fd_, tmp, sizeof(tmp), 0);
    if (n <= 0) {
      close();
      return false;
    }
    buf_.append(tmp, (size_t)n);
  }
}

std::map<std::string, std::string> EngineClient::fields(const std::string& okLine) {
  std::map<std::string, std::string> m;
  auto parts = split(okLine, '\t');
  for (size_t i = 1; i < parts.size(); i++) {
    size_t eq = parts[i].find('=');
    if (eq != std::string::npos) m[parts[i].substr(0, eq)] = parts[i].substr(eq + 1);
  }
  return m;
}

bool ensureEngine(EngineClient& c) {
  if (c.connectNow()) return true;
  std::string exe = exeDir() + "/davmp3d";
  pid_t pid = fork();
  if (pid == 0) {
    setsid();
    // detach from the UI's terminal so the engine survives the UI closing
    int nul = open("/dev/null", O_RDWR);
    if (nul >= 0) {
      dup2(nul, 0);
      dup2(nul, 1);
      dup2(nul, 2);
    }
    execl(exe.c_str(), "davmp3d", (char*)nullptr);
    _exit(127);
  }
  if (pid < 0) return false;
  for (int i = 0; i < 50; i++) {  // up to ~5 s
    usleep(100000);
    if (c.connectNow()) return true;
  }
  return false;
}

}  // namespace dav
