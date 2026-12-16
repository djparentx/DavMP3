// davmp3: SDL2 user interface. The music keeps playing in davmp3d when this closes.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ui/app.h"

int main(int argc, char** argv) {
  dav::Options o;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--demo") o.demo = true;
    else if (a == "--screenshots" && i + 1 < argc) o.shotDir = argv[++i];
    else if (a == "--size" && i + 1 < argc) sscanf(argv[++i], "%dx%d", &o.w, &o.h);
    else if (a == "--help") {
      printf("davmp3 [--size WxH] [--demo] [--screenshots DIR]\n");
      return 0;
    }
  }
  dav::App app;
  if (!app.init(o)) return 1;
  return app.run();
}
