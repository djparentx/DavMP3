// All screens: Now Playing, Main Menu, Equalizer, Playlist (queue), Visualizer, library browsing.
#include <algorithm>
#include <cmath>

#include "ui/app.h"

namespace dav {

namespace {


std::vector<Hint> stdHints(App& a, const char* confirm, bool fav = true) {
  std::vector<Hint> h = {{a.controls.label(Act::Confirm), confirm}, {a.controls.label(Act::Back), "Back"}};
  if (fav) h.push_back({a.controls.label(Act::Fav), "Favorite"});
  h.push_back({a.controls.label(Act::Random), "Random"});
  h.push_back({"MENU", "Menu"});
  return h;
}

// Pick the neighbour in a direction by geometry (centre distance, off-axis penalised).
int navigate(const std::vector<R>& rs, int cur, Act d) {
  int best = -1;
  double bs = 1e18;
  const R c = rs[(size_t)cur];
  for (int i = 0; i < (int)rs.size(); i++) {
    if (i == cur || rs[(size_t)i].w <= 0) continue;
    double dx = rs[(size_t)i].cx() - c.cx(), dy = rs[(size_t)i].cy() - c.cy(), prim, sec;
    switch (d) {
      case Act::Up: prim = -dy; sec = std::fabs(dx); break;
      case Act::Down: prim = dy; sec = std::fabs(dx); break;
      case Act::Left: prim = -dx; sec = std::fabs(dy); break;
      default: prim = dx; sec = std::fabs(dy); break;
    }
    if (prim < 4) continue;
    double sc = prim + 2.0 * sec;
    if (sc < bs) {
      bs = sc;
      best = i;
    }
  }
  return best < 0 ? cur : best;
}

// Squeezes/centres the 1448-wide mockup layout onto other aspect ratios.
struct Fx {
  float k, ox;
  explicit Fx(const Gfx& g) {
    if (g.dw >= 1448) { k = 1.f; ox = (g.dw - 1448) / 2.f; }
    else { k = g.dw / 1448.f; ox = 0; }
  }
  float x(float v) const { return ox + v * k; }
  float w(float v) const { return v * k; }
};

std::string rowTime(int64_t ms) { return fmtTime(ms); }

// =============================================================== Now Playing
struct NPL {
  R art, line, bar, tL, tR, spec, queue, btn[5];
  int infoX, infoR, titleY, artistY, albumY;
  bool square;
};

NPL npLayout(Gfx& g) {
  NPL l;
  const float dw = (float)g.dw;
  l.square = dw < 1200;
  const bool wide = dw > 1700;
  const float A = l.square ? 380 : wide ? 470 : 440, m = l.square ? 40 : 38;
  l.art = g.rect(m, 124, A, A);
  float iX = m + A + (l.square ? 34 : 47), iR = dw - (l.square ? 40 : 28);
  l.infoX = g.px(iX);
  l.infoR = g.px(iR);
  l.titleY = g.px(l.square ? 140 : 165);
  l.artistY = l.titleY + g.px(100);
  l.albumY = l.artistY + g.px(74);
  l.line = g.rect(iX, 468, iR - iX, 4);
  float qw = l.square ? 406 : wide ? 470 : 375;
  float qx = dw - (l.square ? 40 : 28) - qw;
  l.queue = g.rect(qx, 582, qw, 248);
  if (l.square) {
    l.tL = g.rect(m, 520, 150, 56);
    l.tR = g.rect(dw - m - 150, 520, 150, 56);
    l.bar = g.rect(m + 170, 534, dw - 2 * m - 340, 30);
  } else {
    l.tL = g.rect(iX, 494, 180, 56);
    l.tR = g.rect(iR - 180, 494, 180, 56);
    l.bar = g.rect(iX + 195, 510, iR - iX - 390, 30);
  }
  l.spec = g.rect(m, 590, qx - 35 - m, 165);
  float gap = 14, bw = (dw - 48 - 4 * gap) / 5;
  for (int i = 0; i < 5; i++) l.btn[i] = g.rect(24 + i * (bw + gap), 845, bw, 115);
  return l;
}

class NowPlaying : public Screen {
 public:
  enum { F_PROG = 0, F_QUEUE = 1, F_BTN = 2 };
  int focus = F_BTN + 1, qcur = 0;

  bool wantsVis() const override { return true; }

  std::vector<R> rects(const NPL& l) {
    std::vector<R> r = {{l.bar.x, l.bar.y - 12, l.bar.w, l.bar.h + 24}, l.queue};
    for (auto& b : l.btn) r.push_back(b);
    return r;
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    NPL l = npLayout(g);
    a.drawChrome(stdHints(a, "Select"));
    if (focus != F_QUEUE) qcur = std::max(0, a.st.idx);
    qcur = std::min(qcur, std::max(0, (int)a.queue.size() - 1));

    a.drawArt(l.art, a.st.uri, a.trackAlbum());
    int tw = l.infoR - l.infoX;
    g.text(g.fit(a.trackTitle(), Font::Title, tw), l.infoX, l.titleY, Font::Title, theme::text);
    g.text(g.fit(a.trackArtist(), Font::Pixel, tw), l.infoX, l.artistY, Font::Pixel, theme::artist);
    int aw = g.text(g.fit(a.trackAlbum(), Font::PixelSmall, tw - g.px(70)), l.infoX, l.albumY, Font::PixelSmall, theme::text);
    if (a.currentIsFavorite()) drawIcon(g, Icon::Heart, {l.infoX + aw + g.px(18), l.albumY + g.px(6), g.px(46), g.px(46)}, Col{240, 90, 140});
    if (!l.square) g.fill(l.line, theme::line);

    g.text(fmtTime(a.livePos()), l.tL.x, l.tL.y, Font::Time, theme::text);
    g.textRight(fmtTime(a.st.dur), l.tR.x + l.tR.w, l.tR.y, Font::Time, theme::text);
    a.drawProgress(l.bar, focus == F_PROG);
    a.drawVis(l.spec, a.visMode());

    // queue peek: current track on top, as in the mockup
    g.fill(l.queue, theme::bgPanel);
    g.fill({l.queue.x - g.px(4), l.queue.y - g.px(4), g.px(4), l.queue.h + g.px(8)}, theme::line);
    int pitch = g.px(50), rows = std::max(1, l.queue.h / pitch);
    int first = focus == F_QUEUE ? std::max(0, std::min(qcur - rows / 2, (int)a.queue.size() - rows)) : std::max(0, a.st.idx);
    if (a.queue.size() <= (size_t)rows) first = 0;
    g.clip(l.queue);
    for (int i = 0; i < rows && first + i < (int)a.queue.size(); i++) {
      int qi = first + i;
      R row{l.queue.x, l.queue.y + i * pitch, l.queue.w, pitch};
      bool cur = qi == a.st.idx, cursor = focus == F_QUEUE && qi == qcur;
      if (cur) g.fill(row.inset(g.px(2)), theme::sel);
      if (cursor) g.rrectBorder(row.inset(g.px(2)), g.px(4), g.px(4), Col{230, 240, 255}, cur ? theme::sel : Col{60, 90, 140});
      if (cur) g.poly({{(float)row.x + g.px(16), (float)row.cy() - g.px(11)}, {(float)row.x + g.px(16), (float)row.cy() + g.px(11)}, {(float)row.x + g.px(38), (float)row.cy()}}, theme::selText);
      std::string t = a.queue[(size_t)qi].title.empty() ? a.queue[(size_t)qi].path : a.queue[(size_t)qi].title;
      g.text(g.fit(t, Font::List, row.w - g.px(100)), row.x + g.px(68), row.cy() - g.fontH(Font::List) / 2, Font::List, theme::text);
    }
    g.unclip();

    static const Icon ics[5] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::Folder, Icon::List};
    static const char* lbl[5] = {"Previous", "Play / Pause", "Next", "Folders", "Playlist"};
    for (int i = 0; i < 5; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      a.drawTransportButton(l.btn[i], ic, lbl[i], focus == F_BTN + i);
    }
  }

  void input(App& a, const InputEvent& e) override {
    NPL l = npLayout(a.gfx);
    auto rs = rects(l);
    switch (e.a) {
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Vis: a.push(makeVisualizer()); return;
      case Act::Random: a.cmd("RANDOM"); a.poll_now(); return;
      case Act::L1:
        if (a.controls.l1r1Tracks) { a.cmd("PREV"); a.poll_now(); }
        return;
      case Act::R1:
        if (a.controls.l1r1Tracks) { a.cmd("NEXT"); a.poll_now(); }
        return;
      case Act::Fav:
        if (focus == F_QUEUE && qcur < (int)a.queue.size()) {
          auto& q = a.queue[(size_t)qcur];
          a.toggleFavoriteFor(q.path, q.title, q.artist, q.dur);
        } else if (a.st.idx >= 0 && a.st.idx < (int)a.queue.size()) {
          auto& q = a.queue[(size_t)a.st.idx];
          a.toggleFavoriteFor(q.path, q.title, q.artist, q.dur);
        }
        return;
      case Act::Confirm: confirm(a); return;
      case Act::Up: case Act::Down: case Act::Left: case Act::Right: break;
      default: return;
    }
    if (focus == F_PROG && (e.a == Act::Left || e.a == Act::Right)) {
      // D-pad seeks only while the progress bar is highlighted; holding speeds it up
      int64_t step = e.repeats == 0 ? 5000 : std::min<int64_t>(60000, 3000 + (int64_t)e.repeats * 1500);
      a.cmd("SEEKREL\t" + std::to_string(e.a == Act::Left ? -step : step));
      a.poll_now();
      return;
    }
    if (focus == F_QUEUE && (e.a == Act::Up || e.a == Act::Down)) {
      int n = (int)a.queue.size();
      if (e.a == Act::Down && qcur + 1 < n) { qcur++; return; }
      if (e.a == Act::Up && qcur > 0) { qcur--; return; }
    }
    if (e.repeats > 0 && (focus >= F_BTN)) return;  // holding does not run across the button row
    focus = navigate(rs, focus, e.a);
  }

  void confirm(App& a) {
    if (focus == F_QUEUE) {
      if (qcur < (int)a.queue.size()) { a.cmd("PLAY\t" + std::to_string(qcur)); a.poll_now(); }
      return;
    }
    switch (focus - F_BTN) {
      case 0: a.cmd("PREV"); break;
      case 1: a.cmd("TOGGLE"); break;
      case 2: a.cmd("NEXT"); break;
      case 3: a.push(makeFolders(a.settings.get("music_dir", "/roms/music"))); return;
      case 4: a.push(makeQueueScreen()); return;
      default: return;
    }
    a.poll_now();
  }
};

// =============================================================== Main Menu
const char* kSleepLabels[] = {"Off", "15 min", "30 min", "45 min", "60 min", "90 min", "120 min", "End of track"};
const char* kSleepCmd[] = {"off", "15", "30", "45", "60", "90", "120", "track"};
const char* kVisModes[] = {"Spectrum", "Bars", "Oscilloscope", "VU Meter"};

class MainMenu : public Screen {
 public:
  enum K { EQ, SHUF, REP, SLEEP, GAP, XF, VIS, VOL, OUT, LIB, SET, MIN, EXIT };
  int sel = 0;
  bool overlay() const override { return true; }

  struct Row { K k; Icon ic; const char* label; };
  static const std::vector<Row>& rows() {
    static const std::vector<Row> r = {
        {EQ, Icon::Eq, "Equalizer"}, {SHUF, Icon::Shuffle, "Shuffle"}, {REP, Icon::Repeat, "Repeat Mode"},
        {SLEEP, Icon::Clock, "Sleep Timer"}, {GAP, Icon::Gapless, "Gapless Playback"}, {XF, Icon::Crossfade, "Crossfade"},
        {VIS, Icon::Bars, "Visualization"}, {VOL, Icon::Speaker, "Volume"}, {OUT, Icon::Headphones, "Audio Output"},
        {LIB, Icon::Library, "Library"}, {SET, Icon::Gear, "Settings"}, {MIN, Icon::Minimize, "Minimize"}, {EXIT, Icon::Exit, "Exit"}};
    return r;
  }

  static std::string value(App& a, K k) {
    switch (k) {
      case EQ: return a.st.eq ? "On" : "Off";
      case SHUF: return a.st.shuffle ? "On" : "Off";
      case REP: return a.st.repeat == "all" ? "All" : a.st.repeat == "one" ? "One" : "Off";
      case SLEEP: {
        if (a.st.sleep == "off") return "Off";
        if (a.st.sleep == "track") return "End of track";
        return std::to_string((atoi(a.st.sleep.c_str()) + 59) / 60) + " min";
      }
      case GAP: return a.st.gapless ? "On" : "Off";
      case XF: return a.st.xf ? std::to_string(a.st.xf) + " s" : "Off";
      case VIS: return a.visMode();
      case VOL: return a.st.vol >= 0 ? std::to_string(a.st.vol) + "%" : "";
      case OUT: return a.st.route == "hp" ? "Headphones" : "Speakers";
      default: return "";
    }
  }

  void change(App& a, K k, int dir) {
    switch (k) {
      case EQ: a.cmd(std::string("EQ\t") + (a.st.eq ? "off" : "on")); break;
      case SHUF: a.cmd(std::string("SHUFFLE\t") + (a.st.shuffle ? "off" : "on")); break;
      case REP: {
        int cur = a.st.repeat == "all" ? 1 : a.st.repeat == "one" ? 2 : 0;
        static const char* n[] = {"off", "all", "one"};
        a.cmd(std::string("REPEAT\t") + n[(cur + dir + 3) % 3]);
        break;
      }
      case SLEEP: {
        int cur = 0;
        if (a.st.sleep == "track") cur = 7;
        else if (a.st.sleep != "off") {
          int mins = (atoi(a.st.sleep.c_str()) + 59) / 60;
          for (int i = 1; i < 7; i++) if (atoi(kSleepCmd[i]) >= mins) { cur = i; break; }
          if (!cur) cur = 6;
        }
        int nx = (cur + dir + 8) % 8;
        a.cmd(std::string("SLEEP\t") + kSleepCmd[nx]);
        a.toast(std::string("Sleep timer: ") + kSleepLabels[nx]);
        break;
      }
      case GAP: a.cmd(std::string("GAPLESS\t") + (a.st.gapless ? "off" : "on")); break;
      case XF: a.cmd("CROSSFADE\t" + std::to_string((a.st.xf + dir + 13) % 13)); break;
      case VIS: {
        int cur = 0;
        for (int i = 0; i < 4; i++) if (a.visMode() == kVisModes[i]) cur = i;
        a.settings.set("visualization", kVisModes[(cur + dir + 4) % 4]);
        a.saveSettings();
        break;
      }
      default: break;
    }
    a.poll_now();
  }

  void activate(App& a, K k) {
    switch (k) {
      case EQ: a.pop(); a.push(makeEqualizer()); return;
      case LIB: a.pop(); a.push(makeLibraryRoot()); return;
      case SET: a.toast("Settings screen arrives in milestone 5"); return;
      case VOL: a.toast("Volume: use the hardware volume keys"); return;
      case OUT: a.toast(a.st.route == "hp" ? "Headphones detected" : "Playing on the speakers"); return;
      case MIN: a.quit(); return;  // UI closes, davmp3d keeps playing
      case EXIT: a.cmd("STOP"); a.cmd("QUIT"); a.quit(); return;
      default: change(a, k, 1);
    }
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    g.fill({0, 0, g.W, g.H}, Col{0, 0, 0, 70});
    const auto& rs = rows();
    const float pw = 750, rowH = 46, top = 250;
    Fx f(g);
    float px = g.dw >= 1448 ? (g.dw - pw) / 2 : (g.dw - pw * std::min(1.f, g.dw / 900.f)) / 2;
    float ph = 24 + 66 + (float)rs.size() * rowH + 2 * 18 + 22;
    R pop = g.rect(px, top, pw, ph);
    (void)f;
    g.rrectBorder(pop, g.px(14), std::max(2, g.px(4)), Col{205, 208, 218}, theme::bgDeep);
    g.textCenter("Main Menu", pop.cx(), pop.y + g.px(18), Font::BodyBold, theme::text);
    g.fill({pop.x + g.px(16), pop.y + g.px(70), pop.w - g.px(32), std::max(2, g.px(3))}, Col{70, 130, 220});
    float y = (float)pop.y + g.px(80);
    for (size_t i = 0; i < rs.size(); i++) {
      if (rs[i].k == LIB || rs[i].k == MIN) {
        g.fill({pop.x + g.px(20), (int)y + g.px(2), pop.w - g.px(40), std::max(2, g.px(3))}, Col{150, 154, 166});
        y += g.px(18);
      }
      R row{pop.x + g.px(16), (int)y, pop.w - g.px(32), g.px(rowH)};
      bool s = (int)i == sel;
      if (s) g.fill(row, theme::sel);
      drawIcon(g, rs[i].ic, {row.x + g.px(20), row.y + g.px(5), g.px(36), g.px(36)}, theme::text);
      g.text(rs[i].label, row.x + g.px(88), row.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
      std::string v = value(a, rs[i].k);
      int cx = row.x + row.w - g.px(56);
      if (!v.empty()) g.textRight(v, cx - g.px(26), row.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
      g.line((float)cx, (float)row.cy() - g.px(10), (float)cx + g.px(10), (float)row.cy(), (float)std::max(2, g.px(4)), theme::text);
      g.line((float)cx + g.px(10), (float)row.cy(), (float)cx, (float)row.cy() + g.px(10), (float)std::max(2, g.px(4)), theme::text);
      y += g.px(rowH);
    }
  }

  void input(App& a, const InputEvent& e) override {
    int n = (int)rows().size();
    switch (e.a) {
      case Act::Up: sel = (sel + n - 1) % n; break;
      case Act::Down: sel = (sel + 1) % n; break;
      case Act::Left: change(a, rows()[(size_t)sel].k, -1); break;
      case Act::Right: change(a, rows()[(size_t)sel].k, 1); break;
      case Act::Confirm: activate(a, rows()[(size_t)sel].k); break;
      case Act::Back: case Act::Menu: a.pop(); break;
      default: break;
    }
  }
};

// =============================================================== Equalizer
const char* kPresetNames[] = {"Flat", "Speaker", "Headphones", "Rock", "Pop", "Classical", "Jazz", "Custom 1", "Custom 2"};

class Equalizer : public Screen {
 public:
  enum { S0 = 0, PSEL = 5, PLIST = 6, SAVE = 7, RESET = 8, B0 = 9 };
  int focus = S0;

  int presetIndex(App& a) {
    for (int i = 0; i < 9; i++) if (a.st.preset == kPresetNames[i]) return i;
    return -1;
  }
  void setPreset(App& a, int i) {
    i = (i + 9) % 9;
    a.cmd(std::string("EQPRESET\t") + kPresetNames[i]);
    a.poll_now();
  }

  struct L { R sl[5], psel, plist, save, reset, btn[4], panel; Fx f; float ydB(float db) const { return 247 + (12 - db) / 24.f * 435; } };
  L layout(Gfx& g) {
    L l{{}, {}, {}, {}, {}, {}, {}, Fx(g)};
    static const float cxs[5] = {287, 471, 653, 836, 1019};
    for (int i = 0; i < 5; i++) l.sl[i] = g.rect(l.f.x(cxs[i] - 70), 215, l.f.w(140), 490);
    l.psel = g.rect(l.f.x(1085), 112, l.f.w(340), 70);
    l.plist = g.rect(l.f.x(1122), 198, l.f.w(300), 494);
    l.save = g.rect(l.f.x(1127), 705, l.f.w(295), 50);
    l.reset = g.rect(l.f.x(1127), 762, l.f.w(295), 50);
    static const float bx[4] = {24, 370, 742, 1100}, bw[4] = {322, 348, 328, 322};
    for (int i = 0; i < 4; i++) l.btn[i] = g.rect(l.f.x(bx[i]), 835, l.f.w(bw[i]), 115);
    return l;
  }
  std::vector<R> rects(const L& l) {
    std::vector<R> r;
    for (auto& s : l.sl) r.push_back(s);
    r.push_back(l.psel); r.push_back(l.plist); r.push_back(l.save); r.push_back(l.reset);
    for (auto& b : l.btn) r.push_back(b);
    return r;
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    L l = layout(g);
    std::vector<Hint> hints = {{a.controls.label(Act::Confirm), "Select"}, {a.controls.label(Act::Back), "Back"},
                               {a.controls.label(Act::Fav), "Reset"}, {a.controls.label(Act::Random), "Change Preset"}, {"MENU", "Menu"}};
    a.drawChrome(hints);
    drawIcon(g, Icon::Eq, g.rect(l.f.x(52), 112, l.f.w(66), 66), theme::accent);
    g.text("Equalizer", g.px(l.f.x(158)), g.px(104), Font::Time, theme::text);
    if (!a.st.eq) g.text("EQ is off. Turn it on in Menu > Equalizer", g.px(l.f.x(160)), g.px(168), Font::Small, Col{240, 190, 90});
    g.fill(g.rect(l.f.x(42), 196, l.f.w(1035), 4), theme::line);

    // preset selector: < Headphones >
    if (l.f.k > 0.9f) g.text("Preset:", l.psel.x - g.textW("Preset:", Font::Time) - g.px(14), l.psel.y + g.px(2), Font::Time, theme::text);
    {
      bool fo = focus == PSEL;
      R b{l.psel.x + g.px(40), l.psel.y + g.px(6), l.psel.w - g.px(80), l.psel.h - g.px(12)};
      g.rrectBorder(b, g.px(6), fo ? g.px(5) : 0, Col{235, 242, 255}, theme::sel);
      std::string nm = a.st.preset == "Manual" ? "Custom" : a.st.preset;
      Font pf = l.f.k > 0.9f ? Font::BodyBold : Font::Small;
      g.textCenter(nm, b.cx(), b.cy() - g.fontH(pf) / 2, pf, theme::selText);
      g.poly({{(float)l.psel.x + g.px(34), (float)b.y}, {(float)l.psel.x + g.px(34), (float)b.y + b.h}, {(float)l.psel.x + g.px(4), (float)b.cy()}}, theme::accent);
      g.poly({{(float)l.psel.x + l.psel.w - g.px(34), (float)b.y}, {(float)l.psel.x + l.psel.w - g.px(34), (float)b.y + b.h}, {(float)l.psel.x + l.psel.w - g.px(4), (float)b.cy()}}, theme::accent);
    }

    // dB scale
    static const int dbs[5] = {12, 6, 0, -6, -12};
    for (int d : dbs) {
      std::string t = (d > 0 ? "+" : d < 0 ? "-" : "") + std::to_string(std::abs(d)) + " dB";
      g.textRight(t, g.px(l.f.x(165)), g.px(l.ydB((float)d)) - g.fontH(Font::Small) / 2, Font::Small, theme::text);
    }
    for (int i = 0; i < 5; i++) {
      float cx = l.sl[i].cx();
      for (int d = -12; d <= 12; d += 3) {  // tick marks
        int ty = g.px(l.ydB((float)d));
        g.fill({(int)cx - g.px(112 * l.f.k), ty - 1, g.px(22 * l.f.k), std::max(2, g.px(4))}, Col{40, 41, 44});
      }
      bool fo = focus == S0 + i;
      int tw = g.px(32);
      R tr{(int)cx - tw / 2, g.px(230), tw, g.px(455)};
      g.rrect(tr, g.px(10), theme::sliderTrack);
      int ky = g.px(l.ydB(a.st.gains[i]));
      Col fillTop = a.st.eq ? Col{50, 130, 245} : Col{85, 95, 115};
      g.rrect({tr.x, ky, tw, tr.y + tr.h - ky}, g.px(10), fillTop);
      R kn{(int)cx - g.px(38), ky - g.px(25), g.px(76), g.px(50)};
      g.rrectBorder(kn, g.px(8), fo ? g.px(6) : g.px(3), fo ? Col{255, 255, 255} : Col{215, 220, 232}, Col{228, 232, 242});
      g.rrect({kn.x + g.px(10), kn.cy() - g.px(6), kn.w - g.px(20), g.px(12)}, g.px(4), a.st.eq ? theme::sel : Col{110, 120, 140});
      static const char* hz[5] = {"60 Hz", "250 Hz", "1 kHz", "4 kHz", "12 kHz"};
      static const char* nm[5] = {"Bass", "Low Mid", "Mid", "High Mid", "Treble"};
      Font lf = l.f.k > 0.9f ? Font::Body : Font::Small;
      g.textCenter(hz[i], (int)cx, g.px(706), lf, theme::text);
      g.textCenter(nm[i], (int)cx, g.px(752), lf, theme::text);
      char gv[16];
      snprintf(gv, sizeof(gv), "%+.0f", a.st.gains[i]);
      if (fo) g.textCenter(std::string(gv) + " dB", (int)cx, g.px(198), Font::Small, Col{255, 255, 255});
    }

    // preset list
    g.rrectBorder(l.plist, g.px(4), g.px(focus == PLIST ? 5 : 3), focus == PLIST ? Col{235, 242, 255} : theme::line, theme::bgPanel);
    int cur = presetIndex(a), pitch = l.plist.h / 9;
    for (int i = 0; i < 9; i++) {
      R row{l.plist.x + g.px(8), l.plist.y + g.px(6) + i * ((l.plist.h - g.px(12)) / 9), l.plist.w - g.px(16), (l.plist.h - g.px(12)) / 9};
      (void)pitch;
      if (i == cur) {
        g.fill(row, theme::sel);
        g.poly({{(float)row.x + g.px(14), (float)row.cy() - g.px(10)}, {(float)row.x + g.px(14), (float)row.cy() + g.px(10)}, {(float)row.x + g.px(34), (float)row.cy()}}, theme::selText);
      }
      g.text(kPresetNames[i], row.x + g.px(l.f.k > 0.9f ? 62 : 46), row.cy() - g.fontH(Font::List) / 2, Font::List, theme::text);
    }
    auto small = [&](R b, const char* t, bool fo) {
      g.rrectBorder(b, g.px(6), fo ? g.px(5) : g.px(3), fo ? Col{235, 242, 255} : theme::btnBorder, fo ? Col{58, 74, 104} : theme::btnFill);
      g.textCenter(t, b.cx(), b.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
    };
    small(l.save, "Save Preset", focus == SAVE);
    small(l.reset, "Reset", focus == RESET);
    static const Icon ics[4] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::List};
    static const char* lb[4] = {"Previous", "Play / Pause", "Next", "Playlist"};
    for (int i = 0; i < 4; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      a.drawTransportButton(l.btn[i], ic, lb[i], focus == B0 + i);
    }
  }

  void input(App& a, const InputEvent& e) override {
    L l = layout(a.gfx);
    switch (e.a) {
      case Act::Back: a.pop(); return;
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Fav: a.cmd("EQRESET"); a.poll_now(); a.toast("EQ reset to Flat"); return;
      case Act::Random: setPreset(a, presetIndex(a) + 1); return;
      case Act::L1: setPreset(a, presetIndex(a) - 1); return;
      case Act::R1: setPreset(a, presetIndex(a) + 1); return;
      case Act::Confirm:
        if (focus == SAVE) {
          int slot = a.st.preset == "Custom 2" ? 2 : 1;
          a.cmd("EQSAVE\t" + std::to_string(slot));
          a.poll_now();
          a.toast("Saved to Custom " + std::to_string(slot));
        } else if (focus == RESET) {
          a.cmd("EQRESET");
          a.poll_now();
        } else if (focus >= B0) {
          static const char* c[4] = {"PREV", "TOGGLE", "NEXT", ""};
          if (focus - B0 == 3) a.push(makeQueueScreen());
          else { a.cmd(c[focus - B0]); a.poll_now(); }
        }
        return;
      case Act::Up: case Act::Down: case Act::Left: case Act::Right: break;
      default: return;
    }
    if (focus < 5 && (e.a == Act::Up || e.a == Act::Down)) {  // slider: +-1 dB
      int i = focus;
      float g = std::max(-12.f, std::min(12.f, a.st.gains[i] + (e.a == Act::Up ? 1.f : -1.f)));
      a.st.gains[i] = g;
      a.cmd("EQBAND\t" + std::to_string(i) + "\t" + std::to_string(g));
      a.st.preset = "Manual";
      return;
    }
    if (focus == PSEL && (e.a == Act::Left || e.a == Act::Right)) {
      setPreset(a, presetIndex(a) + (e.a == Act::Left ? -1 : 1));
      return;
    }
    if (focus == PLIST && (e.a == Act::Up || e.a == Act::Down)) {
      int i = presetIndex(a);
      if (e.a == Act::Up && i > 0) { setPreset(a, i - 1); return; }
      if (e.a == Act::Down && i < 8) { setPreset(a, i + 1); return; }
    }
    if (e.repeats > 0 && focus >= B0) return;
    focus = navigate(rects(l), focus, e.a);
  }
};

// =============================================================== Playlist (queue)
class QueueScreen : public Screen {
 public:
  int focus = 0;  // 0 = list, 1..4 = buttons
  int cur = 0, first = 0;
  bool picking = false;
  bool wantsVis() const override { return true; }

  struct L { R art, list, bar, spec, scroll, btn[4]; Fx f; };
  L layout(Gfx& g) {
    L l{{}, {}, {}, {}, {}, {}, Fx(g)};
    l.art = g.rect(l.f.x(52), 120, l.f.w(397), 385);
    if (g.dw < 1200) l.art = g.rect(l.f.x(52), 120, l.f.w(300), 300);
    l.list = g.rect(l.f.x(530), 185, l.f.w(850), 630);
    l.scroll = g.rect(l.f.x(1398), 187, l.f.w(18), 622);
    l.bar = g.rect(l.f.x(42), 690, l.f.w(430), 16);
    l.spec = g.rect(l.f.x(42), 760, l.f.w(430), 62);
    static const float bx[4] = {24, 370, 742, 1100}, bw[4] = {322, 348, 328, 322};
    for (int i = 0; i < 4; i++) l.btn[i] = g.rect(l.f.x(bx[i]), 845, l.f.w(bw[i]), 115);
    return l;
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    L l = layout(g);
    a.drawChrome(stdHints(a, "Play"));
    const int total = (int)a.queue.size();
    cur = std::max(0, std::min(cur, std::max(0, total - 1)));
    a.drawArt(l.art, a.st.uri, a.trackAlbum());
    int cx = l.art.cx(), ty = l.art.y + l.art.h + g.px(18);
    int w = std::min(l.art.w + g.px(30), g.px(l.f.w(440)));
    g.textCenter(g.fit(a.trackTitle(), Font::Pixel, w), cx, ty, Font::Pixel, theme::text);
    g.textCenter(g.fit(a.trackArtist(), Font::PixelSmall, w), cx, ty + g.px(62), Font::PixelSmall, theme::artist);
    g.textCenter(g.fit(a.trackAlbum(), Font::Body, w), cx, ty + g.px(116), Font::Body, theme::text);
    a.drawProgress(l.bar, false);
    g.text(fmtTime(a.livePos()), l.bar.x, l.bar.y + g.px(22), Font::Body, theme::text);
    g.textRight(fmtTime(a.st.dur), l.bar.x + l.bar.w, l.bar.y + g.px(22), Font::Body, theme::text);
    if (g.dw >= 1200) a.drawVis(l.spec, a.visMode());
    g.fill({g.px(l.f.x(505)), g.px(115), std::max(2, g.px(3)), g.px(700)}, theme::line);

    drawIcon(g, Icon::List, g.rect(l.f.x(548), 108, l.f.w(52), 52), theme::accent);
    {  // Pixelify draws "(" like "{", so the brackets are drawn as arcs
      int x = g.px(l.f.x(614)), y = g.px(96);
      x += g.text("Playlist ", x, y, Font::Time, theme::text);
      float ph = (float)g.fontH(Font::Time) * 0.62f, th = std::max(2.f, (float)g.px(6));
      g.arc((float)x + ph * 0.55f, (float)y + g.fontH(Font::Time) * 0.55f, ph * 0.55f, 2.2f, 4.08f, th, theme::text);
      x += (int)(ph * 0.45f);
      x += g.text(std::to_string(total) + " Tracks", x, y, Font::Time, theme::text);
      g.arc((float)x - ph * 0.1f, (float)y + g.fontH(Font::Time) * 0.55f, ph * 0.55f, -0.94f, 0.94f, th, theme::text);
    }
    g.fill(g.rect(l.f.x(530), 165, l.f.w(850), 5), theme::accent);

    int pitch = g.px(51.5f), rows = std::max(1, l.list.h / pitch);
    if (cur < first) first = cur;
    if (cur >= first + rows) first = cur - rows + 1;
    first = std::max(0, std::min(first, std::max(0, total - rows)));
    for (int i = 0; i < rows && first + i < total; i++) {
      int qi = first + i;
      R row{l.list.x, l.list.y + i * pitch, l.list.w, pitch};
      bool isCur = focus == 0 && qi == cur, playing = qi == a.st.idx;
      if (isCur) g.rrectBorder(row, g.px(5), picking ? g.px(5) : 0, Col{255, 190, 80}, theme::sel);
      else if (playing) g.fill(row, Col{58, 78, 118});
      char num[16];
      snprintf(num, sizeof(num), "%02d", qi + 1);
      int ry = row.cy() - g.fontH(Font::Body) / 2;
      g.text(num, row.x + g.px(18), ry, Font::Body, theme::text);
      const QRow& q = a.queue[(size_t)qi];
      std::string t = q.title.empty() ? q.path : q.title;
      int dx = row.x + row.w - g.px(30);
      if (a.playlists->isFavorite(q.path)) drawIcon(g, Icon::Heart, {dx - g.px(250), row.cy() - g.px(15), g.px(30), g.px(30)}, Col{240, 90, 140});
      g.text(g.fit(t, Font::Body, row.w - g.px(330)), row.x + g.px(94), ry, Font::Body, theme::text);
      g.textRight(q.dur ? rowTime(q.dur) : "", dx - g.px(10), ry, Font::Body, theme::text);
    }
    a.drawScrollbar(l.scroll, first, rows, total);
    if (picking) g.textCenter("Moving: Up/Down, A to drop", l.list.cx(), l.list.y + l.list.h + g.px(4), Font::Small, Col{255, 190, 80});

    static const Icon ics[4] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::List};
    static const char* lb[4] = {"Previous", "Play / Pause", "Next", "Close Playlist"};
    for (int i = 0; i < 4; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      a.drawTransportButton(l.btn[i], ic, lb[i], focus == 1 + i);
    }
  }

  void input(App& a, const InputEvent& e) override {
    const int total = (int)a.queue.size();
    switch (e.a) {
      case Act::Back:
        if (picking) picking = false;
        else a.pop();
        return;
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Random: a.cmd("RANDOM"); a.poll_now(); return;
      case Act::Fav:
        if (focus == 0 && cur < total) {
          auto& q = a.queue[(size_t)cur];
          a.toggleFavoriteFor(q.path, q.title, q.artist, q.dur);
        }
        return;
      case Act::L1:  // pick up / drop the highlighted track
        if (focus == 0 && total > 1) picking = !picking;
        return;
      case Act::Confirm:
        if (focus == 0) {
          if (picking) picking = false;
          else if (cur < total) { a.cmd("PLAY\t" + std::to_string(cur)); a.poll_now(); }
        } else if (focus == 4) a.pop();
        else {
          static const char* c[3] = {"PREV", "TOGGLE", "NEXT"};
          a.cmd(c[focus - 1]);
          a.poll_now();
        }
        return;
      case Act::Up: case Act::Down:
        if (focus == 0) {
          int d = e.a == Act::Up ? -1 : 1, n = cur + d;
          if (n >= 0 && n < total) {
            if (picking) { a.cmd("QMOVE\t" + std::to_string(cur) + "\t" + std::to_string(n)); a.refreshQueue(); a.poll_now(); }
            cur = n;
          }
          if (e.a == Act::Up || n >= total) return;
        }
        if (focus == 0 && e.a == Act::Down && cur + 1 >= total) focus = 1 + 1;
        else if (focus > 0 && e.a == Act::Up) focus = 0;
        return;
      case Act::Left:
        if (focus > 1) focus--;
        return;
      case Act::Right:
        if (focus >= 1 && focus < 4) focus++;
        return;
      default: return;
    }
  }
};

// =============================================================== Visualizer
class Visualizer : public Screen {
 public:
  bool wantsVis() const override { return true; }
  void draw(App& a) override {
    Gfx& g = a.gfx;
    g.fill({0, 0, g.W, g.H}, Col{18, 19, 24});
    a.drawVis({g.px(40), g.px(130), g.W - g.px(80), g.H - g.px(300)}, a.visMode());
    g.text(g.fit(a.trackTitle(), Font::Pixel, g.W - g.px(80)), g.px(40), g.px(28), Font::Pixel, theme::text);
    g.text(g.fit(a.trackArtist(), Font::Body, g.W - g.px(80)), g.px(40), g.px(100) - g.fontH(Font::Body) / 2, Font::Body, theme::artist);
    g.textRight(a.visMode(), g.W - g.px(40), g.H - g.px(150), Font::Small, theme::textDim);
    g.textCenter("Left/Right: style    Select or B: back", g.W / 2, g.H - g.px(110), Font::Small, theme::textDim);
  }
  void input(App& a, const InputEvent& e) override {
    if (e.a == Act::Back || e.a == Act::Vis || e.a == Act::Confirm) { a.pop(); return; }
    if (e.a == Act::Left || e.a == Act::Right) {
      int cur = 0;
      for (int i = 0; i < 4; i++) if (a.visMode() == kVisModes[i]) cur = i;
      a.settings.set("visualization", kVisModes[(cur + (e.a == Act::Left ? 3 : 1)) % 4]);
      a.saveSettings();
    }
    if (e.a == Act::Menu) a.push(makeMainMenu());
  }
};

// =============================================================== Generic list (library browsing)
struct ListRow {
  std::string label, sub;
  Icon icon = Icon::Disc;
  bool isTrack = false;
  PlaylistEntry entry;
  std::function<void(App&)> onConfirm;
};

class ListScreen : public Screen {
 public:
  ListScreen(std::string title, Icon icon, std::vector<ListRow> rows, std::string emptyMsg = "Nothing here yet")
      : title_(std::move(title)), icon_(icon), rows_(std::move(rows)), empty_(std::move(emptyMsg)) {}

  void draw(App& a) override {
    Gfx& g = a.gfx;
    std::vector<Hint> h = stdHints(a, "Select", sel_ < (int)rows_.size() && rows_.size() && rows_[(size_t)sel_].isTrack);
    a.drawChrome(h);
    Fx f(g);
    drawIcon(g, icon_, g.rect(f.x(52), 108, f.w(56), 56), theme::accent);
    g.text(g.fit(title_, Font::Time, g.W - g.px(300)), g.px(f.x(124)), g.px(98), Font::Time, theme::text);
    g.fill(g.rect(40, 165, g.dw - 80, 5), theme::accent);
    R panel = g.rect(40, 185, g.dw - 80 - 30, 785);
    g.fill(panel, theme::bgPanel);
    int pitch = g.px(56);
    rowsVis_ = std::max(1, panel.h / pitch);
    if (rows_.empty()) {
      g.textCenter(empty_, panel.cx(), panel.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::textDim);
      return;
    }
    if (sel_ < first_) first_ = sel_;
    if (sel_ >= first_ + rowsVis_) first_ = sel_ - rowsVis_ + 1;
    for (int i = 0; i < rowsVis_ && first_ + i < (int)rows_.size(); i++) {
      const ListRow& r = rows_[(size_t)(first_ + i)];
      R row{panel.x, panel.y + i * pitch, panel.w, pitch};
      if (first_ + i == sel_) g.fill(row, theme::sel);
      drawIcon(g, r.icon, {row.x + g.px(24), row.cy() - g.px(18), g.px(36), g.px(36)}, theme::text);
      int ry = row.cy() - g.fontH(Font::Body) / 2;
      int subW = r.sub.empty() ? 0 : g.textW(r.sub, Font::Small) + g.px(30);
      if (r.isTrack && a.playlists->isFavorite(r.entry.path))
        drawIcon(g, Icon::Heart, {row.x + row.w - subW - g.px(70), row.cy() - g.px(14), g.px(28), g.px(28)}, Col{240, 90, 140});
      g.text(g.fit(r.label, Font::Body, row.w - subW - g.px(190)), row.x + g.px(88), ry, Font::Body, theme::text);
      if (!r.sub.empty()) g.textRight(r.sub, row.x + row.w - g.px(22), row.cy() - g.fontH(Font::Small) / 2, Font::Small, first_ + i == sel_ ? theme::selText : theme::textDim);
    }
    a.drawScrollbar({panel.x + panel.w + g.px(8), panel.y, g.px(20), panel.h}, first_, rowsVis_, (int)rows_.size());
  }

  void input(App& a, const InputEvent& e) override {
    int n = (int)rows_.size();
    switch (e.a) {
      case Act::Back: a.pop(); return;
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Random: a.cmd("RANDOM"); a.poll_now(); return;
      case Act::Up: if (n) sel_ = e.repeats || sel_ > 0 ? std::max(0, sel_ - 1) : n - 1; return;
      case Act::Down: if (n) sel_ = e.repeats || sel_ < n - 1 ? std::min(n - 1, sel_ + 1) : 0; return;
      case Act::Left: sel_ = std::max(0, sel_ - rowsVis_); return;
      case Act::Right: sel_ = std::min(std::max(0, n - 1), sel_ + rowsVis_); return;
      case Act::Fav:
        if (n && rows_[(size_t)sel_].isTrack) {
          auto& t = rows_[(size_t)sel_].entry;
          a.toggleFavoriteFor(t.path, t.title, t.artist, t.durSec * 1000);
        }
        return;
      case Act::Confirm:
        if (n && rows_[(size_t)sel_].onConfirm) rows_[(size_t)sel_].onConfirm(a);
        return;
      default: return;
    }
  }

 private:
  std::string title_;
  Icon icon_;
  std::vector<ListRow> rows_;
  std::string empty_;
  int sel_ = 0, first_ = 0, rowsVis_ = 10;
};

// A list of tracks: A plays the whole list starting at the chosen row.
std::unique_ptr<Screen> trackList(const std::string& title, Icon icon, const std::vector<Track>& tracks) {
  auto shared = std::make_shared<std::vector<Track>>(tracks);
  std::vector<ListRow> rows;
  for (size_t i = 0; i < tracks.size(); i++) {
    const Track& t = tracks[i];
    ListRow r;
    r.label = t.title;
    r.sub = t.artist + "   " + fmtTime(t.durMs);
    r.icon = Icon::Note;
    r.isTrack = true;
    r.entry = {t.path, t.title, t.artist, t.durMs / 1000};
    r.onConfirm = [shared, i](App& a) {
      a.playTracks(*shared, (int)i);
      while (a.top() && a.top() != nullptr && false) {}
      a.pop();  // back to Now Playing
    };
    rows.push_back(r);
  }
  return std::make_unique<ListScreen>(title, icon, rows, "No tracks. Menu > Library > Rescan Library");
}

std::unique_ptr<Screen> albumList(App& a, const std::string& artist) {
  std::vector<ListRow> rows;
  for (auto& al : a.lib.albums(artist)) {
    ListRow r;
    r.label = al.album;
    r.sub = al.artist + "   " + std::to_string(al.tracks) + " tracks";
    r.icon = Icon::Disc;
    std::string album = al.album, aa = al.artist;
    r.onConfirm = [album, aa](App& ap) { ap.push(trackList(album, Icon::Disc, ap.lib.tracksByAlbum(album, aa))); };
    rows.push_back(r);
  }
  return std::make_unique<ListScreen>(artist.empty() ? "Albums" : artist, Icon::Disc, rows, "No albums yet");
}

std::unique_ptr<Screen> playlistEntries(App& a, const std::string& name) {
  std::vector<PlaylistEntry> items;
  a.playlists->load(name, items);
  auto shared = std::make_shared<std::vector<PlaylistEntry>>(items);
  std::vector<ListRow> rows;
  for (size_t i = 0; i < items.size(); i++) {
    ListRow r;
    r.label = items[i].title.empty() ? items[i].path : items[i].title;
    r.sub = items[i].artist + (items[i].durSec > 0 ? "   " + fmtTime(items[i].durSec * 1000) : "");
    r.icon = Icon::Note;
    r.isTrack = true;
    r.entry = items[i];
    r.onConfirm = [shared, i](App& ap) { ap.playRows(*shared, (int)i); ap.pop(); };
    rows.push_back(r);
  }
  return std::make_unique<ListScreen>(name, name == "Favorites" ? Icon::Heart : Icon::List, rows,
                                      name == "Favorites" ? "No favorites yet. Press Y on a track." : "Empty playlist");
}

}  // namespace

std::unique_ptr<Screen> makeNowPlaying() { return std::make_unique<NowPlaying>(); }
std::unique_ptr<Screen> makeMainMenu() { return std::make_unique<MainMenu>(); }
std::unique_ptr<Screen> makeEqualizer() { return std::make_unique<Equalizer>(); }
std::unique_ptr<Screen> makeQueueScreen() { return std::make_unique<QueueScreen>(); }
std::unique_ptr<Screen> makeVisualizer() { return std::make_unique<Visualizer>(); }

std::unique_ptr<Screen> makeLibraryRoot() {
  std::vector<ListRow> rows;
  auto add = [&](const char* label, Icon ic, std::function<void(App&)> f) {
    ListRow r;
    r.label = label;
    r.icon = ic;
    r.onConfirm = f;
    rows.push_back(r);
  };
  add("All Tracks", Icon::Note, [](App& a) { a.push(trackList("All Tracks", Icon::Note, a.lib.tracks(SortBy::Title))); });
  add("Artists", Icon::Disc, [](App& a) {
    std::vector<ListRow> rs;
    for (auto& ar : a.lib.artists()) {
      ListRow r;
      r.label = ar.artist;
      r.sub = std::to_string(ar.albums) + " albums, " + std::to_string(ar.tracks) + " tracks";
      r.icon = Icon::Disc;
      std::string nm = ar.artist;
      r.onConfirm = [nm](App& ap) { ap.push(albumList(ap, nm)); };
      rs.push_back(r);
    }
    a.push(std::make_unique<ListScreen>("Artists", Icon::Disc, rs, "No artists yet. Menu > Library > Rescan Library"));
  });
  add("Albums", Icon::Disc, [](App& a) { a.push(albumList(a, "")); });
  add("Folders", Icon::Folder, [](App& a) { a.push(makeFolders(a.settings.get("music_dir", "/roms/music"))); });
  add("Favorites", Icon::Heart, [](App& a) { a.push(playlistEntries(a, "Favorites")); });
  add("Playlists", Icon::List, [](App& a) {
    std::vector<ListRow> rs;
    for (auto& n : a.playlists->list()) {
      ListRow r;
      r.label = n;
      r.icon = n == "Favorites" ? Icon::Heart : Icon::List;
      r.onConfirm = [n](App& ap) { ap.push(playlistEntries(ap, n)); };
      rs.push_back(r);
    }
    a.push(std::make_unique<ListScreen>("Playlists", Icon::List, rs));
  });
  add("Rescan Library", Icon::Library, [](App& a) { a.startScan(false); a.toast("Scanning for new and changed files"); });
  add("Full Rescan", Icon::Library, [](App& a) { a.startScan(true); a.toast("Re-reading every file"); });
  return std::make_unique<ListScreen>("Library", Icon::Library, rows);
}

std::unique_ptr<Screen> makeFolders(const std::string& dir) {
  // Built lazily so the listing reflects the library at the moment the screen opens.
  struct Lazy : Screen {
    std::string dir;
    std::unique_ptr<Screen> inner;
    void build(App& a) {
      auto entries = a.lib.listDir(dir);
      std::vector<Track> tracks;
      for (auto& e : entries) if (!e.isDir) tracks.push_back(e.track);
      auto shared = std::make_shared<std::vector<Track>>(tracks);
      std::vector<ListRow> rows;
      size_t ti = 0;
      for (auto& e : entries) {
        ListRow r;
        r.label = e.name;
        if (e.isDir) {
          r.icon = Icon::Folder;
          std::string sub = dir + "/" + e.name;
          r.onConfirm = [sub](App& ap) { ap.push(makeFolders(sub)); };
        } else {
          r.icon = Icon::Note;
          r.label = e.track.title.empty() ? e.name : e.track.title;
          r.sub = e.track.artist + "   " + fmtTime(e.track.durMs);
          r.isTrack = true;
          r.entry = {e.track.path, e.track.title, e.track.artist, e.track.durMs / 1000};
          size_t idx = ti++;
          r.onConfirm = [shared, idx](App& ap) { ap.playTracks(*shared, (int)idx); ap.pop(); };
        }
        rows.push_back(r);
      }
      std::string name = dir.substr(dir.rfind('/') == std::string::npos ? 0 : dir.rfind('/') + 1);
      inner = std::make_unique<ListScreen>(name.empty() ? "Folders" : name, Icon::Folder, rows,
                                           "No music found here. Check the music folder, then Menu > Library > Rescan");
    }
    void draw(App& a) override { if (!inner) build(a); inner->draw(a); }
    void input(App& a, const InputEvent& e) override { if (!inner) build(a); inner->input(a, e); }
  };
  auto l = std::make_unique<Lazy>();
  l->dir = dir;
  return l;
}

}  // namespace dav
