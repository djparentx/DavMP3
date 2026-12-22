// Visualizer plugin host: loading, options, drawing, and the sandbox limits. Needs no display (SDL "offscreen" driver).
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "ui/visplugin.h"

using namespace dav;
namespace fs = std::filesystem;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                  \
  do {                                                            \
    g_checks++;                                                   \
    if (!(c)) {                                                   \
      g_fail++;                                                   \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);         \
    }                                                             \
  } while (0)

static std::string mk(const fs::path& root, const std::string& name, const std::string& lua) {
  fs::path d = root / name;
  fs::create_directories(d);
  std::ofstream(d / "plugin.lua") << lua;
  return d.string();
}

int main() {
  setenv("SDL_VIDEODRIVER", "offscreen", 1);
  if (SDL_Init(SDL_INIT_VIDEO) != 0) { printf("SDL: %s\n", SDL_GetError()); return 1; }
  SDL_Window* win = SDL_CreateWindow("t", 0, 0, 640, 480, SDL_WINDOW_HIDDEN);
  SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
  Gfx g;
  CHECK(g.init(ren, 640, 480, std::string(DAVMP3_SRC) + "/assets"));
  const fs::path root = fs::temp_directory_path() / "davmp3-plugin-test";
  fs::remove_all(root);

  const std::string good = R"(
    local P = { name = 'good', options = { { key = "mode", title = "Mode", icon = "list", values = { "A", "B" } }, { key = "solo", title = "Solo", values = { "x" } } },
                buttons = { "prev", "play" }, default_focus = 2 }
    local seen, opened
    function P.on_open(o) opened = o.mode end
    function P.draw(ctx)
      seen = ctx
      dav.fill(ctx.x, ctx.y, ctx.w, ctx.h, 10, 20, 30)
      dav.rrect(1, 1, 20, 20, 4, 255, 0, 0, 128)
      dav.glow(1, 0, 0, 30, 30, 255, 255, 255, 100)
      assert(dav.ini == nil and io == nil)           -- no file access, no ini API
      assert(dav.exists('plugin.lua') and not dav.exists('nope.ttf') and not dav.exists('../x') and not dav.exists('/etc/passwd'))
      assert(opened == 'B')                          -- on_open got the chosen options before the first draw
      assert(dav.image("missing.png") == nil)        -- a missing file is nil, not an error
      assert(dav.image("../escape.png") == nil)      -- no way out of the plugin folder
      assert(ctx.options.mode == "B" and ctx.options.solo == nil)
      assert(ctx.focus == 2 and ctx.artist == "Art" and ctx.title == "Ttl" and ctx.source == "Src")
    end
    function P.draw_bar(ctx) return ctx.left == 7 end
    return P)";
  const std::string loops = "local P = {name='x'} function P.draw() while true do end end return P";
  const std::string topLoop = "while true do end return {name='x'}";
  const std::string bad[] = {
      "local P = {name='x'} function P.draw() io.open('/etc/passwd') end return P",             // no io
      "local P = {name='x'} function P.draw() os.execute('true') end return P",                // no os
      "local P = {name='x'} function P.draw() load('return 1')() end return P",                // no load
      "local P = {name='x'} function P.draw() dofile('x') end return P",                       // no dofile
      "local P = {name='x'} function P.draw() require('os') end return P",                     // no require
      "local P = {name='x'} function P.draw() debug.getinfo(1) end return P",                  // no debug
      "local P = {name='x'} function P.draw() local s = string.rep('x', 1e9) end return P",    // memory limit
      "local P = {name='x'} function P.draw() error('boom') end return P",                     // script error
      "local P = {name='x'} function P.draw() dav.fill('a') end return P",                     // bad argument
      loops,                                                                           // instruction limit
  };

  VisPlugin p;
  CHECK(p.open(mk(root, "good", good)));
  CHECK(p.ok() && p.name() == "good");
  CHECK(p.optionCount() == 1);  // an option with one value is no choice
  CHECK(p.option(0).key == "mode" && p.option(0).title == "Mode" && p.option(0).icon == "list" && p.option(0).values.size() == 2);
  CHECK(p.buttonCount() == 2 && p.action(1) == "play" && p.defaultFocus() == 1);
  CHECK(p.seek().stepMs == 1000 && p.seek().rampMs == 1500 && p.seek().maxMs == 60000 && p.seek().delayMs == 380 && p.seek().rateMs == 80);  // defaults
  {  // seek_* keys are read, and clamped
    VisPlugin sk, wild;
    CHECK(sk.open(mk(root, "seek", "return {name='s', draw=function() end, seek_step_ms=2500, seek_ramp_ms=700, seek_max_ms=9000, seek_delay_ms=200, seek_rate_ms=50}")));
    CHECK(sk.seek().stepMs == 2500 && sk.seek().rampMs == 700 && sk.seek().maxMs == 9000 && sk.seek().delayMs == 200 && sk.seek().rateMs == 50);
    CHECK(wild.open(mk(root, "seekwild", "return {name='w', draw=function() end, seek_step_ms=1, seek_ramp_ms=-5, seek_max_ms=3, seek_delay_ms=99999, seek_rate_ms=0}")));
    CHECK(wild.seek().stepMs == 100 && wild.seek().rampMs == 0 && wild.seek().maxMs == 100 && wild.seek().delayMs == 5000 && wild.seek().rateMs == 20);
  }
  p.setOption("mode", "B");
  p.opened();
  CHECK(p.ok());
  p.draw(g, {0, 0, 640, 480}, {"Art", "Ttl", "Src"}, 1.f, true, 10, 20, 1, 1000);
  CHECK(p.ok());
  CHECK(p.drawBar(g, {0, 0, 100, 20}, 7, 0, 1000));
  CHECK(!p.drawBar(g, {0, 0, 100, 20}, 6, 0, 1000));
  // an unknown option value falls back to the first one
  p.setOption("mode", "nope");

  int i = 0;
  for (const auto& code : bad) {
    VisPlugin b;
    const bool opened = b.open(mk(root, "bad" + std::to_string(i++), code));
    if (opened) b.draw(g, {0, 0, 640, 480}, {"a", "b", "c"}, 1.f, true, 0, 0, -1, 1);
    CHECK(!b.ok());  // switched off, and the player keeps running
    if (!b.ok() && opened) b.draw(g, {0, 0, 640, 480}, {"a", "b", "c"}, 1.f, true, 0, 0, -1, 2);  // a dead plugin ignores draws
  }
  {
    VisPlugin b;
    CHECK(!b.open(mk(root, "toploop", topLoop)));
    VisPlugin c;
    CHECK(!c.open(mk(root, "syntax", "this is not lua")));
    VisPlugin d;
    CHECK(!d.open(mk(root, "nodraw", "return {name='x'}")));
    VisPlugin n;
    CHECK(!n.open(mk(root, "noname", "return {draw=function() end}")));
    VisPlugin e;
    CHECK(!e.open((root / "nothing").string()));
  }
  CHECK(findVisPlugins({root.string()}).size() >= 5);
  fs::remove_all(root);
  SDL_DestroyRenderer(ren);
  SDL_DestroyWindow(win);
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
