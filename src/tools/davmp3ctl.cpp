// davmp3ctl: send one command to the engine and print the reply (for testing by hand).
//   davmp3ctl STATUS        davmp3ctl QADD /roms/music/a.mp3 Title Artist Album 215000
#include <cstdio>

#include "common/util.h"

int main(int argc, char** argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: davmp3ctl COMMAND [args...]\n");
    return 2;
  }
  std::string line = argv[1];
  for (int i = 2; i < argc; i++) line += std::string("\t") + argv[i];
  dav::EngineClient c;
  if (!c.connectNow()) {
    fprintf(stderr, "engine not running (socket %s)\n", dav::sockPath().c_str());
    return 1;
  }
  std::vector<std::string> out;
  bool ok = c.cmd(line, &out, 5000);
  for (auto& l : out) puts(l.c_str());
  return ok ? 0 : 1;
}
