// All screens: Now Playing, Main Menu, Equalizer, Playlist (queue), Visualizer, library browsing.
#include <algorithm>
#include "common/i18n.h"
#include <cmath>
#include <filesystem>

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
  float k, ox, dg;
  explicit Fx(const Gfx& g) {
    dg = (float)g.dw;
    if (g.dw >= 1448) { k = 1.f; ox = (g.dw - 1448) / 2.f; }
    else { k = g.dw / 1448.f; ox = 0; }
  }
  float x(float v) const { return ox + v * k; }
  // wide screens: L() sticks to the left edge, R() to the right edge (narrow screens: same as x())
  float L(float v) const { return dg >= 1448 ? v : x(v); }
  float R(float v) const { return dg >= 1448 ? dg - 1448 + v : x(v); }
  float w(float v) const { return v * k; }
};

std::string rowTime(int64_t ms) { return fmtTime(ms); }

void saveQueueAs(App& a);  // defined below with the playlist helpers

// A theme may move the whole button row ("buttons" = x,y,w,h, split evenly) and/or single buttons ("button1".."buttonN").
void themeButtons(Gfx& g, const char* view, R* btn, int n) {
  R row = g.lay(view, "buttons", R{-1, -1, -1, -1});
  if (row.w != -1) {
    int gap = g.px(theme::optionNum("buttons", "gap", 14));
    int bw = row.w > 0 ? std::max(1, (row.w - gap * (n - 1)) / n) : 0;
    for (int i = 0; i < n; i++) btn[i] = row.w > 0 ? R{row.x + i * (bw + gap), row.y, bw, row.h} : R{0, 0, 0, 0};
  }
  for (int i = 0; i < n; i++) btn[i] = g.lay(view, "button" + std::to_string(i + 1), btn[i]);
}

// Selected-row highlight shared by every list. A theme can round it with [nowplaying] sel_radius.
void fillSel(Gfx& g, R r, Col c) {
  const int rad = g.px(theme::optionNum("nowplaying", "sel_radius", 0));
  if (rad) g.rrect(r, std::min(rad, std::min(r.w, r.h) / 2), c);
  else g.fill(r, c);
}

// =============================================================== Now Playing
struct NPL {
  R art, line, bar, tL, tR, spec, queue, btn[5], title, artist, album;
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
  float qw = l.square ? 406 : wide ? 470 : 375;
  float qx = dw - (l.square ? 40 : 28) - qw;
  float iX = m + A + (l.square ? 34 : 47), iR = wide ? qx - 35 : dw - (l.square ? 40 : 28);  // wide: info stops before the playlist
  l.infoX = g.px(iX);
  l.infoR = g.px(iR);
  l.titleY = g.px(l.square ? 140 : 165);
  l.artistY = l.titleY + g.px(100);
  l.albumY = l.artistY + g.px(74);
  l.line = g.rect(iX, 468, iR - iX, 4);
  l.queue = wide ? g.rect(qx, 124, qw, 701 + g.xtra)  // wide: the playlist runs the full height of the right side
                 : g.rect(qx, 582, qw, 248 + g.xtra);
  if (wide) {  // progress bar under the art and info, above the visualizer
    l.tL = g.rect(m, 620, 180, 56);
    l.tR = g.rect(iR - 180, 620, 180, 56);
    l.bar = g.rect(m + 195, 633, iR - m - 390, 30);
  } else if (l.square) {
    l.tL = g.rect(m, 520, 150, 56);
    l.tR = g.rect(dw - m - 150, 520, 150, 56);
    l.bar = g.rect(m + 170, 534, dw - 2 * m - 340, 30);
  } else {
    l.tL = g.rect(iX, 494, 180, 56);
    l.tR = g.rect(iR - 180, 494, 180, 56);
    l.bar = g.rect(iX + 195, 510, iR - iX - 390, 30);
  }
  l.spec = wide ? g.rect(m, 715, qx - 35 - m, 110 + g.xtra)
                : g.rect(m, (124 + A + 845 + g.xtra) / 2 - 82.5f, qx - 35 - m, 165);  // centred between art and buttons
  float gap = 14, bw = (dw - 48 - 4 * gap) / 5;
  for (int i = 0; i < 5; i++) l.btn[i] = g.rect(24 + i * (bw + gap), 845 + g.xtra, bw, 115);
  l.title = {l.infoX, l.titleY, l.infoR - l.infoX, g.px(90)};
  l.artist = {l.infoX, l.artistY, l.infoR - l.infoX, g.px(70)};
  l.album = {l.infoX, l.albumY, l.infoR - l.infoX, g.px(60)};
  const char* v = "nowplaying";
  l.art = g.lay(v, "art", l.art);       l.title = g.lay(v, "title", l.title);   l.artist = g.lay(v, "artist", l.artist);
  l.album = g.lay(v, "album", l.album); l.line = g.lay(v, "line", l.line);      l.bar = g.lay(v, "progress", l.bar);
  l.tL = g.lay(v, "time_left", l.tL);   l.tR = g.lay(v, "time_right", l.tR);    l.spec = g.lay(v, "spectrum", l.spec);
  l.queue = g.lay(v, "queue", l.queue);
  themeButtons(g, v, l.btn, 5);
  return l;
}

class NowPlaying : public Screen {
 public:
  const char* themeKey() const override { return "nowplaying"; }
  enum { F_PROG = 0, F_QUEUE = 1, F_BTN = 2 };
  int focus = F_BTN + 1, qcur = 0;
  int64_t mqT0 = 0;
  std::string mqUri;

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

    if (l.art.w > 0) a.drawArt(l.art, a.st.uri, a.trackAlbum());
    if (a.st.uri != mqUri) { mqUri = a.st.uri; mqT0 = nowMs(); }
    const bool scroll = a.settings.getBool("scroll_titles", true);
    auto line = [&](const std::string& s, R r, Font f, Col c, int w) {
      if (r.w <= 0) return 0;
      return scroll ? g.textMarquee(s, r.x, r.y, f, c, w, mqT0) : g.text(g.fit(s, f, w), r.x, r.y, f, c);
    };
    line(a.trackTitle(), l.title, Font::Title, theme::titleText, l.title.w);
    line(a.trackArtist(), l.artist, Font::Pixel, theme::artist, l.artist.w);
    int aw = line(a.trackAlbum(), l.album, Font::PixelSmall, theme::albumText, l.album.w - g.px(70));
    if (l.album.w > 0 && a.currentIsFavorite()) drawIcon(g, Icon::Heart, {l.album.x + aw + g.px(18), l.album.y + g.px(6), g.px(46), g.px(46)}, theme::heart);
    if (!l.square && l.line.w > 0) g.fill(l.line, theme::line);

    if (l.tL.w > 0) g.text(fmtTime(a.livePos()), l.tL.x, l.tL.y, Font::Clock, theme::timeText);
    if (l.tR.w > 0) g.textRight(fmtTime(a.st.dur), l.tR.x + l.tR.w, l.tR.y, Font::Clock, theme::timeText);
    if (l.bar.w > 0) a.drawProgress(l.bar, focus == F_PROG);
    if (l.spec.w > 0) a.drawVis(l.spec, a.visMode());

    // queue peek: current track on top, as in the mockup
    if (l.queue.w > 0) {
    if (!g.drawNine("panel", l.queue)) g.fill(l.queue, theme::bgPanel);
    const bool numbered = theme::option("nowplaying", "queue_style") == "numbered";
    if (!numbered) g.fill({l.queue.x - g.px(4), l.queue.y - g.px(4), g.px(4), l.queue.h + g.px(8)}, theme::line);
    // optional heading row inside the panel: "Playlist (12 Tracks)"
    const bool head = theme::option("nowplaying", "queue_header", "hide") == "show";
    const int hh = head ? g.px(theme::optionNum("nowplaying", "queue_header_height", 66)) : 0;
    if (head) {
      drawIcon(g, Icon::List, {l.queue.x + g.px(24), l.queue.y + hh / 2 - g.px(18), g.px(36), g.px(36)}, theme::text);
      g.text(g.fit(i18n::f("Playlist ({1} Tracks)", {std::to_string(a.queue.size())}), Font::List, l.queue.w - g.px(110)),
             l.queue.x + g.px(90), l.queue.y + hh / 2 - g.fontH(Font::List) / 2, Font::List, theme::text);
    }
    int pitch = g.px(theme::optionNum("nowplaying", "queue_row", 50)), rows = std::max(1, (l.queue.h - hh) / pitch);
    int first = focus == F_QUEUE ? std::max(0, std::min(qcur - rows / 2, (int)a.queue.size() - rows)) : std::max(0, a.st.idx);
    if (a.queue.size() <= (size_t)rows) first = 0;
    const bool scrollable = (int)a.queue.size() > rows;
    const int barW = scrollable ? g.px(24) : 0;  // room for the scrollbar at the panel's right edge
    g.clip(l.queue);
    for (int i = 0; i < rows && first + i < (int)a.queue.size(); i++) {
      int qi = first + i;
      R row{l.queue.x, l.queue.y + hh + i * pitch, l.queue.w - barW, pitch};
      bool cur = qi == a.st.idx, cursor = focus == F_QUEUE && qi == qcur;
      if (cur) fillSel(g, row.inset(g.px(2)), theme::sel);
      if (cursor) g.rrectBorder(row.inset(g.px(2)), g.px(4), g.px(4), theme::cursorBorder, cur ? theme::sel : theme::btnFocus);
      std::string t = a.queue[(size_t)qi].title.empty() ? a.queue[(size_t)qi].path : a.queue[(size_t)qi].title;
      if (numbered) {  // "01  Title            03:37", like the Playlist screen
        const int ry = row.cy() - g.fontH(Font::List) / 2;
        const Col tc = cur ? theme::selText : theme::text;
        char num[16];
        snprintf(num, sizeof(num), "%02d", qi + 1);
        g.text(num, row.x + g.px(16), ry, Font::List, tc);
        const int d = a.queue[(size_t)qi].dur;
        int dw = d ? g.textRight(rowTime(d), row.x + row.w - g.px(18), ry, Font::List, tc), g.textW(rowTime(d), Font::List) : 0;
        g.text(g.fit(t, Font::List, row.w - g.px(110) - dw), row.x + g.px(76), ry, Font::List, tc);
        continue;
      }
      if (cur) g.poly({{(float)row.x + g.px(16), (float)row.cy() - g.px(11)}, {(float)row.x + g.px(16), (float)row.cy() + g.px(11)}, {(float)row.x + g.px(38), (float)row.cy()}}, theme::selText);
      g.text(g.fit(t, Font::List, row.w - g.px(100)), row.x + g.px(68), row.cy() - g.fontH(Font::List) / 2, Font::List, theme::text);
    }
    g.unclip();
    if (scrollable)
      a.drawScrollbar({l.queue.x + l.queue.w - g.px(20), l.queue.y + hh + g.px(4), g.px(12), rows * pitch - g.px(8)},
                      focus == F_QUEUE ? qcur : std::max(0, a.st.idx), rows, (int)a.queue.size());
    }

    static const Icon ics[5] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::Folder, Icon::List};
    static const char* lbl[5] = {"Previous", "Play / Pause", "Next", "Folders", "Playlist"};
    for (int i = 0; i < 5; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      if (l.btn[i].w > 0) a.drawTransportButton(l.btn[i], ic, lbl[i], focus == F_BTN + i);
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

// Select the previous / next visualizer: the built-in modes first, then the plugins.
void stepVisMode(App& a, int dir) {
  const auto& m = a.visModes();
  int cur = 0;
  for (size_t i = 0; i < m.size(); i++) if (a.visMode() == m[i]) cur = (int)i;
  const int n = (int)m.size();
  a.settings.set("visualization", m[(size_t)((cur + dir + n) % n)]);
  a.saveSettings();
}

// =============================================================== Main Menu
const char* kSleepLabels[] = {"Off", "15 min", "30 min", "45 min", "60 min", "90 min", "120 min", "End of track"};
const char* kSleepCmd[] = {"off", "15", "30", "45", "60", "90", "120", "track"};

class MainMenu : public Screen {
 public:
  enum K { EQ, SHUF, REP, SLEEP, GAP, XF, VIS, TYPE, LABEL, WRITE, VISC, VOL, DIM, LVL, LIB, SET, MIN, EXIT };
  int sel = 0;
  bool overlay() const override { return true; }

  struct Row { K k; Icon ic; const char* label; };
  // "Writing" (label font) appears under Visualization while the chosen visualizer offers a choice of writing.
  static std::vector<Row> rows(App& a) {
    std::vector<Row> r = {
        {EQ, Icon::Eq, "Equalizer"}, {SHUF, Icon::Shuffle, "Shuffle"}, {REP, Icon::Repeat, "Repeat Mode"},
        {SLEEP, Icon::Clock, "Sleep Timer"}, {GAP, Icon::Gapless, "Gapless Playback"}, {XF, Icon::Crossfade, "Crossfade"},
        {VIS, Icon::Bars, "Visualization"}, {VISC, Icon::Bars, "Visualizer Colour"}, {VOL, Icon::Speaker, "Volume"},
        {DIM, Icon::Disc, "Dim"}, {LVL, Icon::Speaker, "Music level"},
        {LIB, Icon::Library, "Library"}, {SET, Icon::Gear, "Settings"}, {MIN, Icon::Minimize, "Minimize"}, {EXIT, Icon::Exit, "Exit"}};
    VisPlugin* p = a.visPlugin(a.visMode());
    std::vector<Row> extra;  // choices offered by the chosen visualizer plugin, under Visualization
    if (p && p->typeCount() > 1) extra.push_back({TYPE, Icon::Disc, "Cassette Type"});
    if (p && p->labelModeCount() > 1) extra.push_back({LABEL, Icon::List, "Label"});
    if (p && p->writingCount() > 1) extra.push_back({WRITE, Icon::Note, "Writing"});
    for (size_t i = 0; i < r.size() && !extra.empty(); i++)
      if (r[i].k == VIS) { r.insert(r.begin() + (long)i + 1, extra.begin(), extra.end()); break; }
    return r;
  }

  static std::string writingNow(App& a, VisPlugin* p) {
    const std::string cur = a.settings.get("visualizer_writing", "");
    for (int i = 0; i < p->writingCount(); i++) if (p->writingName(i) == cur) return cur;
    return p->writingName(0);  // default: the first choice (cursive)
  }

  static std::string value(App& a, K k) {
    switch (k) {
      case EQ: return a.st.eq ? "On" : "Off";
      case SHUF: return a.st.shuffle ? "On" : "Off";
      case REP: return a.st.repeat == "all" ? "All" : a.st.repeat == "one" ? "One" : "Off";
      case SLEEP: {
        if (a.st.sleep == "off") return "Off";
        if (a.st.sleep == "track") return "End of track";
        return i18n::f("{1} min", {std::to_string((atoi(a.st.sleep.c_str()) + 59) / 60)});
      }
      case GAP: return a.st.gapless ? "On" : "Off";
      case XF: return a.st.xf ? i18n::f("{1} s", {std::to_string(a.st.xf)}) : "Off";
      case VIS: return a.visMode();
      case VISC: return a.visColor();
      case TYPE: {
        VisPlugin* p = a.visPlugin(a.visMode());
        return p ? a.visChoice("visualizer_type", p->typeCount(), [p](int i) { return p->typeName(i); }) : "";
      }
      case LABEL: {
        VisPlugin* p = a.visPlugin(a.visMode());
        return p ? a.visChoice("visualizer_label", p->labelModeCount(), [p](int i) { return p->labelModeName(i); }) : "";
      }
      case WRITE: {
        VisPlugin* p = a.visPlugin(a.visMode());
        std::string w = p ? writingNow(a, p) : "";
        if (!w.empty()) w[0] = (char)toupper((unsigned char)w[0]);
        return w;
      }
      case VOL: return a.st.vol >= 0 ? std::to_string(a.st.vol) + "%" : "";
      case LVL: return std::to_string(a.st.level) + "%";
      case DIM: {
        int s = a.dimSecs;
        if (s <= 0) return "Off";
        std::string r = s >= 60 ? i18n::f("{1} min", {std::to_string(s / 60)}) : "";
        if (s % 60) r += (r.empty() ? "" : " ") + i18n::f("{1} s", {std::to_string(s % 60)});
        return r;
      }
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
        a.toast(i18n::f("Sleep timer: {1}", {i18n::tr(kSleepLabels[nx])}));
        break;
      }
      case LVL: {  // 5% steps from 100 down to 5, wrapping
        int steps = (a.st.level + 2) / 5;  // 1..20
        steps = (steps - 1 + dir + 20) % 20 + 1;
        a.st.level = steps * 5;
        a.cmd("LEVEL\t" + std::to_string(a.st.level));
        break;
      }
      case DIM: {  // Off, then 30 s steps up to 5 min; the screen dims to 50% brightness
        int idx = std::max(0, std::min(10, a.dimSecs / 30));
        a.dimSecs = ((idx + dir + 11) % 11) * 30;
        a.settings.set("dim_seconds", std::to_string(a.dimSecs));
        a.saveSettings();
        break;
      }
      case GAP: a.cmd(std::string("GAPLESS\t") + (a.st.gapless ? "off" : "on")); break;
      case XF: a.cmd("CROSSFADE\t" + std::to_string((a.st.xf + dir + 13) % 13)); break;
      case VIS: {
        stepVisMode(a, dir);
        break;
      }
      case TYPE: {
        VisPlugin* p = a.visPlugin(a.visMode());
        if (p) a.stepVisChoice("visualizer_type", p->typeCount(), [p](int i) { return p->typeName(i); }, dir);
        break;
      }
      case LABEL: {
        VisPlugin* p = a.visPlugin(a.visMode());
        if (p) a.stepVisChoice("visualizer_label", p->labelModeCount(), [p](int i) { return p->labelModeName(i); }, dir);
        break;
      }
      case WRITE: {
        VisPlugin* p = a.visPlugin(a.visMode());
        if (!p || p->writingCount() < 2) break;
        int cur = 0;
        for (int i = 0; i < p->writingCount(); i++) if (p->writingName(i) == writingNow(a, p)) cur = i;
        a.settings.set("visualizer_writing", p->writingName((cur + dir + p->writingCount()) % p->writingCount()));
        a.saveSettings();
        break;
      }
      case VISC:
        a.settings.set("vis_color", a.visColor() == "Pastel" ? "Default" : "Pastel");
        a.saveSettings();
        break;
      default: break;
    }
    a.poll_now();
  }

  void activate(App& a, K k) {
    switch (k) {
      case EQ: a.pop(); a.push(makeEqualizer()); return;
      case LIB: a.pop(); a.push(makeLibraryRoot()); return;
      case SET: a.pop(); a.push(makeSettings()); return;
      case SLEEP: a.pop(); a.push(makeSleepTimer()); return;
      case VOL: a.push(makeVolume()); return;
      case DIM: change(a, k, 1); return;
      case MIN: a.quit(); return;  // UI closes, davmp3d keeps playing
      case EXIT: a.exitAndStop(); return;
      default: change(a, k, 1);
    }
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    g.fill({0, 0, g.W, g.H}, Col{0, 0, 0, 70});
    const auto rs = rows(a);
    const float pw = 750, rowH = 46;
    const float top = 250 - std::max(0, (int)rs.size() - 15) * rowH;  // the menu grows upwards: its bottom edge stays put
    Fx f(g);
    float px = g.dw >= 1448 ? (g.dw - pw) / 2 : (g.dw - pw * std::min(1.f, g.dw / 900.f)) / 2;
    float ph = 24 + 66 + (float)rs.size() * rowH + 2 * 18 + 22;
    R pop = g.rect(px, top, pw, ph);
    (void)f;
    g.rrectBorder(pop, g.px(14), std::max(2, g.px(4)), theme::popupBorder, theme::bgDeep);
    g.textCenter("Main Menu", pop.cx(), pop.y + g.px(18), Font::BodyBold, theme::text);
    g.fill({pop.x + g.px(16), pop.y + g.px(70), pop.w - g.px(32), std::max(2, g.px(3))}, theme::rule);
    float y = (float)pop.y + g.px(80);
    for (size_t i = 0; i < rs.size(); i++) {
      if (rs[i].k == LIB || rs[i].k == MIN) {
        g.fill({pop.x + g.px(20), (int)y + g.px(2), pop.w - g.px(40), std::max(2, g.px(3))}, theme::menuSep);
        y += g.px(18);
      }
      R row{pop.x + g.px(16), (int)y, pop.w - g.px(32), g.px(rowH)};
      bool s = (int)i == sel;
      if (s) fillSel(g, row, theme::sel);
      drawIcon(g, rs[i].ic, {row.x + g.px(20), row.y + g.px(5), g.px(36), g.px(36)}, theme::text);
      std::string v = value(a, rs[i].k);
      int cx = row.x + row.w - g.px(56);
      const int lx = row.x + g.px(88), room = cx - g.px(26) - (v.empty() ? 0 : g.textW(v, Font::Body) + g.px(16)) - lx;
      g.text(g.fit(rs[i].label, Font::Body, room), lx, row.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
      if (!v.empty()) g.textRight(v, cx - g.px(26), row.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
      g.line((float)cx, (float)row.cy() - g.px(10), (float)cx + g.px(10), (float)row.cy(), (float)std::max(2, g.px(4)), theme::text);
      g.line((float)cx + g.px(10), (float)row.cy(), (float)cx, (float)row.cy() + g.px(10), (float)std::max(2, g.px(4)), theme::text);
      y += g.px(rowH);
    }
  }

  void input(App& a, const InputEvent& e) override {
    const auto rs = rows(a);
    const int n = (int)rs.size();
    sel = std::min(sel, n - 1);
    switch (e.a) {
      case Act::Up: sel = (sel + n - 1) % n; break;
      case Act::Down: sel = (sel + 1) % n; break;
      case Act::Left: change(a, rs[(size_t)sel].k, -1); break;
      case Act::Right: change(a, rs[(size_t)sel].k, 1); break;
      case Act::Confirm: activate(a, rs[(size_t)sel].k); break;
      case Act::Back: case Act::Menu: a.pop(); break;
      default: break;
    }
  }
};

// =============================================================== Equalizer
const char* kPresetNames[] = {"Flat", "Speaker", "Headphones", "Rock", "Pop", "Classical", "Jazz", "Custom 1", "Custom 2"};

class Equalizer : public Screen {
 public:
  const char* themeKey() const override { return "eq"; }
  enum { S0 = 0, PSEL = 10, PLIST = 11, SAVE = 12, RESET = 13, B0 = 14 };  // slots S0..S0+9 are the sliders
  int focus = S0;
  int pcur = 0;  // cursor in the preset list; only A applies it

  int presetIndex(App& a) {
    for (int i = 0; i < 9; i++) if (a.st.preset == kPresetNames[i]) return i;
    return -1;
  }
  void savePreset(App& a);  // defined after ListScreen
  void setPreset(App& a, int i) {
    i = (i + 9) % 9;
    a.cmd(std::string("EQPRESET\t") + kPresetNames[i]);
    a.poll_now();
  }

  struct L { R sl[10], psel, plist, save, reset, btn[4], panel; Fx f; float xt = 0; float ydB(float db) const { return 247 + (12 - db) / 24.f * (435 + xt); } };
  L layout(Gfx& g, int bands) {
    L l{{}, {}, {}, {}, {}, {}, {}, Fx(g)};
    l.xt = g.xtra;
    // sliders share the space between the dB scale and the preset panel (spreads out on wide screens)
    const float rx0 = l.f.L(bands == 10 ? 207.f : 195.f), rx1 = l.f.R(bands == 10 ? 1107.f : 1110.f);
    const float cw = (rx1 - rx0) / (float)(bands == 10 ? 10 : 5), sw = bands == 10 ? 90.f : 140.f;
    for (int i = 0; i < 10; i++) {
      if (i < bands) l.sl[i] = g.rect(rx0 + (i + 0.5f) * cw - l.f.w(sw) / 2, 215, l.f.w(sw), 490 + l.xt);
      else l.sl[i] = g.rect(0, 0, 0, 0);  // unused slot: skipped by navigation
    }
    l.psel = g.rect(l.f.R(1085), 112, l.f.w(340), 70);
    l.plist = g.rect(l.f.R(1122), 198, l.f.w(300), 494 + l.xt);
    l.save = g.rect(l.f.R(1127), 705 + l.xt, l.f.w(295), 50);
    l.reset = g.rect(l.f.R(1127), 762 + l.xt, l.f.w(295), 50);
    static const float bx[4] = {24, 370, 742, 1100}, bw[4] = {322, 348, 328, 322};
    for (int i = 0; i < 4; i++) l.btn[i] = g.rect(l.f.x(bx[i]), 835 + g.xtra, l.f.w(bw[i]), 115);
    themeButtons(g, "eq", l.btn, 4);  // the EQ view: only its button row can move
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
    const int nb = a.st.bands;
    L l = layout(g, nb);
    std::vector<Hint> hints = {{a.controls.label(Act::Confirm), "Select"}, {a.controls.label(Act::Back), "Back"},
                               {a.controls.label(Act::Fav), "Save Preset"}, {a.controls.label(Act::Random), "Change Preset"}, {"MENU", "Menu"}};
    a.drawChrome(hints);
    drawIcon(g, Icon::Eq, g.rect(l.f.L(52), 112, l.f.w(66), 66), theme::accent);
    g.text("Equalizer", g.px(l.f.L(158)), g.px(104), Font::Time, theme::text);
    if (!a.st.eq) g.text("EQ is off. Turn it on in Menu > Equalizer", g.px(l.f.L(160)), g.px(168), Font::Small, theme::warn);
    g.fill(g.rect(l.f.L(42), 196, l.f.R(1077) - l.f.L(42), 4), theme::line);

    // preset selector: < Headphones >
    if (l.f.k > 0.9f) g.text("Preset:", l.psel.x - g.textW("Preset:", Font::Time) - g.px(14), l.psel.y + g.px(2), Font::Time, theme::text);
    {
      bool fo = focus == PSEL;
      R b{l.psel.x + g.px(40), l.psel.y + g.px(6), l.psel.w - g.px(80), l.psel.h - g.px(12)};
      g.rrectBorder(b, g.px(6), fo ? g.px(5) : 0, theme::focusRing, theme::sel);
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
      g.textRight(t, g.px(l.f.L(165)), g.px(l.ydB((float)d)) - g.fontH(Font::Small) / 2, Font::Small, theme::text);
    }
    for (int i = 0; i < nb; i++) {
      float cx = l.sl[i].cx();
      for (int d = -12; d <= 12; d += 3) {  // tick marks
        int ty = g.px(l.ydB((float)d));
        if (nb == 10) g.fill({(int)cx - g.px(48 * l.f.k), ty - 1, g.px(8 * l.f.k), std::max(2, g.px(4))}, theme::eqTick);
        else g.fill({(int)cx - g.px(112 * l.f.k), ty - 1, g.px(22 * l.f.k), std::max(2, g.px(4))}, theme::eqTick);
      }
      bool fo = focus == S0 + i;
      int tw = g.px(32);
      R tr{(int)cx - tw / 2, g.px(230), tw, g.px(455 + l.xt)};
      g.rrect(tr, g.px(10), theme::sliderTrack);
      int ky = g.px(l.ydB(a.st.gains[i]));
      Col fillTop = a.st.eq ? theme::sliderFill : theme::sliderFillOff;
      g.rrect({tr.x, ky, tw, tr.y + tr.h - ky}, g.px(10), fillTop);
      const int kw = nb == 10 ? 66 : 76;
      R kn{(int)cx - g.px(kw / 2.f), ky - g.px(25), g.px((float)kw), g.px(50)};
      g.rrectBorder(kn, g.px(8), fo ? g.px(6) : g.px(3), fo ? theme::text : theme::knobBorder, theme::knob);
      g.rrect({kn.x + g.px(10), kn.cy() - g.px(6), kn.w - g.px(20), g.px(12)}, g.px(4), a.st.eq ? theme::sel : theme::knobOff);
      static const char* hz[5] = {"60 Hz", "250 Hz", "1 kHz", "4 kHz", "12 kHz"};
      static const char* nm[5] = {"Bass", "Low Mid", "Mid", "High Mid", "Treble"};
      static const char* hz10[10] = {"31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"};
      Font lf = l.f.k > 0.9f ? Font::Body : Font::Small;
      if (nb == 10) {
        g.textCenter(hz10[i], (int)cx, g.px(716 + l.xt), lf, theme::text);
        if (i == 0) g.textCenter("Hz", (int)cx, g.px(762 + l.xt), lf, theme::textDim);
      } else {
        g.textCenter(hz[i], (int)cx, g.px(706 + l.xt), lf, theme::text);
        g.textCenter(nm[i], (int)cx, g.px(752 + l.xt), lf, theme::text);
      }
      char gv[16];
      snprintf(gv, sizeof(gv), "%+.0f", a.st.gains[i]);
      if (fo) g.textCenter(std::string(gv) + " dB", (int)cx, g.px(198), Font::Small, theme::text);
    }

    // preset list
    g.rrectBorder(l.plist, g.px(4), g.px(focus == PLIST ? 5 : 3), focus == PLIST ? theme::focusRing : theme::line, theme::bgPanel);
    int cur = presetIndex(a), pitch = l.plist.h / 9;
    for (int i = 0; i < 9; i++) {
      R row{l.plist.x + g.px(8), l.plist.y + g.px(6) + i * ((l.plist.h - g.px(12)) / 9), l.plist.w - g.px(16), (l.plist.h - g.px(12)) / 9};
      (void)pitch;
      if (i == cur) {  // the preset that is playing now
        fillSel(g, row, theme::sel);
        g.poly({{(float)row.x + g.px(14), (float)row.cy() - g.px(10)}, {(float)row.x + g.px(14), (float)row.cy() + g.px(10)}, {(float)row.x + g.px(34), (float)row.cy()}}, theme::selText);
      }
      if (focus == PLIST && i == pcur) g.rrectBorder(row, g.px(4), g.px(4), theme::pickBorder, i == cur ? theme::sel : theme::bgPanel);  // cursor
      g.text(kPresetNames[i], row.x + g.px(l.f.k > 0.9f ? 62 : 46), row.cy() - g.fontH(Font::List) / 2, Font::List, theme::text);
    }
    auto small = [&](R b, const char* t, bool fo) {
      g.rrectBorder(b, g.px(6), fo ? g.px(5) : g.px(3), fo ? theme::focusRing : theme::btnBorder, fo ? theme::btnFocus : theme::btnFill);
      g.textCenter(t, b.cx(), b.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
    };
    small(l.save, "Save Preset", focus == SAVE);
    small(l.reset, "Reset", focus == RESET);
    static const Icon ics[4] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::List};
    static const char* lb[4] = {"Previous", "Play / Pause", "Next", "Playlist"};
    for (int i = 0; i < 4; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      if (l.btn[i].w > 0) a.drawTransportButton(l.btn[i], ic, lb[i], focus == B0 + i);
    }
  }

  void input(App& a, const InputEvent& e) override {
    L l = layout(a.gfx, a.st.bands);
    switch (e.a) {
      case Act::Back: a.pop(); return;
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Fav: savePreset(a); return;
      case Act::Random: setPreset(a, presetIndex(a) + 1); return;
      case Act::L1: setPreset(a, presetIndex(a) - 1); return;
      case Act::R1: setPreset(a, presetIndex(a) + 1); return;
      case Act::Confirm:
        if (focus == PLIST) {
          setPreset(a, pcur);  // A applies the highlighted preset
        } else if (focus == SAVE) {
          savePreset(a);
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
    if (focus < a.st.bands && (e.a == Act::Up || e.a == Act::Down)) {  // slider: +-1 dB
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
      // browsing only moves the cursor; nothing changes until A is pressed
      if (e.a == Act::Up && pcur > 0) { pcur--; return; }
      if (e.a == Act::Down && pcur < 8) { pcur++; return; }
    }
    if (e.repeats > 0 && focus >= B0) return;
    int was = focus;
    focus = navigate(rects(l), focus, e.a);
    if (focus == PLIST && was != PLIST) pcur = std::max(0, presetIndex(a));  // start at the active preset
  }
};

// =============================================================== Playlist (queue)
class QueueScreen : public Screen {
 public:
  const char* themeKey() const override { return "playlist"; }
  int focus = 0;  // 0 = list, 1..4 = buttons
  int cur = 0, first = 0;
  bool picking = false;
  bool wantsVis() const override { return true; }

  struct L { R art, list, bar, spec, scroll, btn[4]; Fx f; };
  L layout(Gfx& g) {
    L l{{}, {}, {}, {}, {}, {}, Fx(g)};
    l.art = g.rect(l.f.L(52), 120, l.f.w(397), 385);
    if (g.dw < 1200) l.art = g.rect(l.f.L(52), 120, l.f.w(300), 300);
    l.list = g.rect(l.f.L(530), 185, l.f.R(1380) - l.f.L(530), 618 + g.xtra);  // grows to the right edge on wide screens
    l.scroll = g.rect(l.f.R(1398), 187, l.f.w(18), 610 + g.xtra);
    l.bar = g.rect(l.f.L(42), 690 + g.xtra, l.f.w(430), 16);
    l.spec = g.rect(l.f.L(42), 760 + g.xtra, l.f.w(430), 62);
    static const float bx[4] = {24, 370, 742, 1100}, bw[4] = {322, 348, 328, 322};
    for (int i = 0; i < 4; i++) l.btn[i] = g.rect(l.f.x(bx[i]), 845 + g.xtra, l.f.w(bw[i]), 115);
    const char* v = "playlist";
    l.art = g.lay(v, "art", l.art);
    l.list = g.lay(v, "list", l.list);
    l.scroll = g.lay(v, "scroll", l.list.w > 0 ? R{l.list.x + l.list.w + g.px(18), l.list.y + g.px(2), g.px(18), l.list.h - g.px(8)} : R{0, 0, 0, 0});
    l.bar = g.lay(v, "progress", l.bar);
    l.spec = g.lay(v, "spectrum", l.spec);
    themeButtons(g, v, l.btn, 4);
    if (l.list.w > 0 && l.btn[0].w > 0) {  // keep the list and its hint line clear of a button row that a theme moved up
      const int room = l.btn[0].y - g.fontH(Font::Small) - g.px(6) - l.list.y;
      if (room > 0 && room < l.list.h) l.list.h = room;
    }
    return l;
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    L l = layout(g);
    a.drawChrome({{a.controls.label(Act::Confirm), "Play"}, {a.controls.label(Act::Back), "Back"},
                  {a.controls.label(Act::Fav), "Save as playlist"}, {a.controls.label(Act::Random), "Random"}, {"MENU", "Menu"}});
    const int total = (int)a.queue.size();
    cur = std::max(0, std::min(cur, std::max(0, total - 1)));
    if (l.art.w > 0) {
      a.drawArt(l.art, a.st.uri, a.trackAlbum());
      int cx = l.art.cx(), ty = l.art.y + l.art.h + g.px(18);
      int w = std::min(l.art.w + g.px(30), g.px(l.f.w(440)));
      g.textCenter(g.fit(a.trackTitle(), Font::Pixel, w), cx, ty, Font::Pixel, theme::text);
      g.textCenter(g.fit(a.trackArtist(), Font::PixelSmall, w), cx, ty + g.px(62), Font::PixelSmall, theme::artist);
      g.textCenter(g.fit(a.trackAlbum(), Font::Body, w), cx, ty + g.px(116), Font::Body, theme::text);
    }
    if (l.bar.w > 0) {
      a.drawProgress(l.bar, false);
      g.text(fmtTime(a.livePos()), l.bar.x, l.bar.y + g.px(22), Font::Body, theme::text);
      g.textRight(fmtTime(a.st.dur), l.bar.x + l.bar.w, l.bar.y + g.px(22), Font::Body, theme::text);
    }
    if (g.dw >= 1200 && l.spec.w > 0) a.drawVis(l.spec, a.visMode());
    g.fill({g.px(l.f.L(505)), g.px(115), std::max(2, g.px(3)), g.px(700 + g.xtra)}, theme::line);
    if (l.list.w > 0)  // themes with a panel picture get the same dark panel as the main queue
      g.drawNine("panel", {l.list.x - g.px(24), g.px(92), l.list.w + g.px(24) + g.px(30), l.list.y + l.list.h - g.px(92) + g.px(8)});

    drawIcon(g, Icon::List, g.rect(l.f.L(548), 108, l.f.w(52), 52), theme::accent);
    {  // Pixelify draws "(" like "{", so the brackets are drawn as arcs
      int x = g.px(l.f.L(614)), y = g.px(96);
      x += g.text(i18n::tr("Playlist") + " ", x, y, Font::Time, theme::text);
      float ph = (float)g.fontH(Font::Time) * 0.62f, th = std::max(2.f, (float)g.px(6));
      g.arc((float)x + ph * 0.55f, (float)y + g.fontH(Font::Time) * 0.55f, ph * 0.55f, 2.2f, 4.08f, th, theme::text);
      x += (int)(ph * 0.45f);
      x += g.text(i18n::f("{1} Tracks", {std::to_string(total)}), x, y, Font::Time, theme::text);
      g.arc((float)x - ph * 0.1f, (float)y + g.fontH(Font::Time) * 0.55f, ph * 0.55f, -0.94f, 0.94f, th, theme::text);
    }
    g.fill(g.rect(l.f.L(530), 165, l.f.R(1380) - l.f.L(530), 5), theme::accent);

    int pitch = g.px(theme::optionNum("nowplaying", "queue_row", 51.5f)), rows = std::max(1, l.list.h / pitch);
    if (cur < first) first = cur;
    if (cur >= first + rows) first = cur - rows + 1;
    first = std::max(0, std::min(first, std::max(0, total - rows)));
    for (int i = 0; i < rows && first + i < total; i++) {
      int qi = first + i;
      R row{l.list.x, l.list.y + i * pitch, l.list.w, pitch};
      bool isCur = focus == 0 && qi == cur, playing = qi == a.st.idx;
      if (isCur) {
        const int rr = std::max(g.px(5), g.px(theme::optionNum("nowplaying", "sel_radius", 0)));
        g.rrectBorder(row, rr, picking ? g.px(5) : 0, theme::pickBorder, theme::sel);
      }
      else if (playing) g.fill(row, theme::playRow);
      char num[16];
      snprintf(num, sizeof(num), "%02d", qi + 1);
      int ry = row.cy() - g.fontH(Font::Body) / 2;
      g.text(num, row.x + g.px(18), ry, Font::Body, theme::text);
      const QRow& q = a.queue[(size_t)qi];
      std::string t = q.title.empty() ? q.path : q.title;
      int dx = row.x + row.w - g.px(30);
      if (a.playlists->isFavorite(q.path)) drawIcon(g, Icon::Heart, {dx - g.px(250), row.cy() - g.px(15), g.px(30), g.px(30)}, theme::heart);
      g.text(g.fit(t, Font::Body, row.w - g.px(330)), row.x + g.px(94), ry, Font::Body, theme::text);
      g.textRight(q.dur ? rowTime(q.dur) : "", dx - g.px(10), ry, Font::Body, theme::text);
    }
    a.drawScrollbar(l.scroll, cur, rows, total);
    if (picking) g.textCenter("Moving: Up/Down, A to drop", l.list.cx(), l.btn[0].y - g.fontH(Font::Small) - g.px(6), Font::Small, theme::pickBorder);
    else if (total) g.textCenter("L1 move   Select+Y remove   Select+X clear", l.list.cx(), l.btn[0].y - g.fontH(Font::Small) - g.px(6), Font::Small, theme::textDim);

    static const Icon ics[4] = {Icon::Prev, Icon::Pause, Icon::Next, Icon::List};
    static const char* lb[4] = {"Previous", "Play / Pause", "Next", "Close Playlist"};
    for (int i = 0; i < 4; i++) {
      Icon ic = ics[i];
      if (i == 1 && a.st.state != "playing") ic = Icon::Play;
      if (l.btn[i].w > 0) a.drawTransportButton(l.btn[i], ic, lb[i], focus == 1 + i);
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
      case Act::Fav: saveQueueAs(a); return;
      case Act::SelY:  // Select+Y: remove the highlighted track from the queue
        if (focus == 0 && cur < total) { a.cmd("QREMOVE\t" + std::to_string(cur)); a.refreshQueue(); a.poll_now(); }
        return;
      case Act::SelX:  // Select+X: clear the queue (asks first)
        a.push(makeConfirm("Clear the whole queue?", [](App& ap) { ap.cmd("QCLEAR"); ap.refreshQueue(); ap.poll_now(); ap.pop(); }));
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
  const char* themeKey() const override { return "visualizer"; }
  bool wantsVis() const override { return true; }
  int seekStepMs(App& a) const override { return a.visPlugin(a.visMode()) ? 1000 : 5000; }  // finer seek on a plugin's screen
  int focus = -1;  // plugin button with the highlight
  void draw(App& a) override {
    Gfx& g = a.gfx;
    if (VisPlugin* p = a.visPlugin(a.visMode())) {  // plugin: it draws the whole screen
      if (focus < 0 || focus >= p->buttonCount()) focus = p->defaultFocus();
      g.fill({0, 0, g.W, g.H}, Col{0, 0, 0});
      p->setWriting(a.settings.get("visualizer_writing", ""));
      p->setType(a.settings.get("visualizer_type", ""));
      p->setPastel(a.visColor() == "Pastel");
      p->draw(g, {0, 0, g.W, g.H}, a.pluginLabel(), a.spinRate(), a.st.state == "playing", a.vis.left, a.vis.right, focus, nowMs());
      return;
    }
    g.fill({0, 0, g.W, g.H}, theme::visBg);
    a.drawVis({g.px(40), g.px(130), g.W - g.px(80), g.H - g.px(130) - g.px(64)}, a.visMode());
    g.text(g.fit(a.trackTitle(), Font::Pixel, g.W - g.px(80)), g.px(40), g.px(28), Font::Pixel, theme::text);
    g.text(g.fit(a.trackArtist(), Font::Body, g.W - g.px(80)), g.px(40), g.px(34) + g.fontH(Font::Pixel), Font::Body, theme::artist);
    g.text("Left/Right: style    Select or B: back", g.px(40), g.H - g.px(52), Font::Small, theme::textDim);
    g.textRight(a.visMode(), g.W - g.px(40), g.H - g.px(52), Font::Small, theme::textDim);
  }
  void input(App& a, const InputEvent& e) override {
    VisPlugin* p = a.visPlugin(a.visMode());
    if (e.a == Act::Back || e.a == Act::Vis) { a.pop(); return; }
    if (e.a == Act::Confirm && !p) { a.pop(); return; }
    if (p) {
      // Left/Right choose a button, A presses it, Up/Down change the visualizer.
      const int n = p->buttonCount();
      if (focus < 0 || focus >= n) focus = p->defaultFocus();
      if (e.a == Act::Left && n) focus = std::max(0, focus - 1);
      if (e.a == Act::Right && n) focus = std::min(n - 1, focus + 1);
      if (e.a == Act::Up) { stepVisMode(a, -1); focus = -1; }
      if (e.a == Act::Down) { stepVisMode(a, 1); focus = -1; }
      if (e.a == Act::Confirm && n) {
        const std::string& act = p->action(focus);
        if (act == "prev") a.cmd("PREV");
        else if (act == "next") a.cmd("NEXT");
        else if (act == "play") a.cmd("PLAY");
        else if (act == "pause") a.cmd("PAUSE");
        a.poll_now();
      }
    } else if (e.a == Act::Left || e.a == Act::Right || e.a == Act::Up || e.a == Act::Down) {
      stepVisMode(a, e.a == Act::Left || e.a == Act::Up ? -1 : 1);
      focus = -1;
    }
    if (e.a == Act::L1 && a.controls.l1r1Tracks) { a.cmd("PREV"); a.poll_now(); return; }
    if (e.a == Act::R1 && a.controls.l1r1Tracks) { a.cmd("NEXT"); a.poll_now(); return; }
    if (e.a == Act::Menu) a.push(makeMainMenu());
  }
};

// =============================================================== Generic list
struct ListRow {
  std::string label, sub;
  Icon icon = Icon::Disc;
  bool isTrack = false;
  bool header = false;  // group title: drawn as a heading, skipped by the cursor
  PlaylistEntry entry;
  std::function<void(App&)> onConfirm, onY, onSelX, onSelY, onLeft, onRight;
};

struct ListOpts {
  std::string title;
  Icon icon = Icon::List;
  std::string empty = "Nothing here yet";
  std::string note;                       // small text under the title line, right side
  std::string hintX, hintY;               // override the footer labels
  std::function<void(App&)> onX;          // X on the whole screen (default: random track)
  std::function<std::vector<ListRow>(App&)> refresh;  // rebuild rows after a change
  std::function<std::vector<ListRow>(App&, int)> resort;  // rebuild rows for a sort mode
  std::vector<std::string> sortNames;
  bool arrowsChange = false;              // Left/Right call row.onLeft/onRight (settings)
  bool noX = false;                       // X does nothing and is not shown in the footer
  bool noLayout = false;                  // themes may not move the panel (Folders view)
};

class ListScreen : public Screen {
 public:
  const char* themeKey() const override { return "list"; }
  ListScreen(ListOpts o, std::vector<ListRow> rows) : o_(std::move(o)), rows_(std::move(rows)) {}
  void setSort(int s) { sort_ = s; }
  void setSel(int s) { sel_ = std::max(0, s); first_ = 0; }  // draw() scrolls it into view

  void draw(App& a) override {
    Gfx& g = a.gfx;
    if (o_.refresh && seenEpoch_ != a.epoch) {  // came back from a dialog or sub-screen: rows may be stale
      seenEpoch_ = a.epoch;
      rows_ = o_.refresh(a);
    }
    bool trackSel = sel_ < (int)rows_.size() && !rows_.empty() && rows_[(size_t)sel_].isTrack;
    std::vector<Hint> h = {{a.controls.label(Act::Confirm), "Select"}, {a.controls.label(Act::Back), "Back"}};
    if (!o_.hintY.empty() || trackSel) h.push_back({a.controls.label(Act::Fav), o_.hintY.empty() ? "Favorite" : o_.hintY});
    if (!o_.noX) h.push_back({a.controls.label(Act::Random), o_.hintX.empty() ? "Random" : o_.hintX});
    h.push_back({"MENU", "Menu"});
    a.drawChrome(h);
    Fx f(g);
    drawIcon(g, o_.icon, g.rect(f.x(52), 108, f.w(56), 56), theme::accent);
    std::string note = o_.note;
    if (!o_.sortNames.empty()) note = i18n::f("L1/R1 sort: {1}", {i18n::tr(o_.sortNames[(size_t)sort_])});
    int noteW = note.empty() ? 0 : g.textW(note, Font::Small) + g.px(30);
    g.text(g.fit(o_.title, Font::Time, g.W - g.px(260) - noteW), g.px(f.x(124)), g.px(94), Font::Time, theme::text);
    if (!note.empty()) g.textRight(note, g.W - g.px(48), g.px(118), Font::Small, theme::textDim);
    g.fill(g.rect(40, 165, g.dw - 80, 5), theme::accent);
    R panel = g.rect(40, 185, g.dw - 80 - 30, 785 + g.xtra);
    if (!o_.noLayout) panel = g.lay("list", "panel", panel);
    if (!g.drawNine("panel", panel)) g.fill(panel, theme::bgPanel);
    int pitch = g.px(56);
    rowsVis_ = std::max(1, panel.h / pitch);
    if (rows_.empty()) {
      g.textCenter(g.fit(o_.empty, Font::Body, panel.w - g.px(40)), panel.cx(), panel.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::textDim);
      return;
    }
    sel_ = std::max(0, std::min(sel_, (int)rows_.size() - 1));
    while (sel_ + 1 < (int)rows_.size() && rows_[(size_t)sel_].header) sel_++;  // the cursor never rests on a group title
    if (sel_ < first_) first_ = sel_;
    if (sel_ >= first_ + rowsVis_) first_ = sel_ - rowsVis_ + 1;
    for (int i = 0; i < rowsVis_ && first_ + i < (int)rows_.size(); i++) {
      const ListRow& r = rows_[(size_t)(first_ + i)];
      R row{panel.x, panel.y + i * pitch, panel.w, pitch};
      if (r.header) {  // group title
        g.text(r.label, row.x + g.px(24), row.cy() - g.fontH(Font::BodyBold) / 2 + g.px(1), Font::BodyBold, theme::accent);
        g.fill({row.x + g.px(16), row.y + row.h - g.px(5), row.w - g.px(32), std::max(2, g.px(3))}, theme::rule);
        continue;
      }
      bool s = first_ + i == sel_;
      if (s) fillSel(g, row, theme::sel);
      drawIcon(g, r.icon, {row.x + g.px(24), row.cy() - g.px(18), g.px(36), g.px(36)}, theme::text);
      int ry = row.cy() - g.fontH(Font::Body) / 2;
      int subW = r.sub.empty() ? 0 : g.textW(r.sub, Font::Small) + g.px(30);
      if (r.isTrack && a.playlists->isFavorite(r.entry.path))
        drawIcon(g, Icon::Heart, {row.x + row.w - subW - g.px(70), row.cy() - g.px(14), g.px(28), g.px(28)}, theme::heart);
      g.text(g.fit(r.label, Font::Body, row.w - subW - g.px(190)), row.x + g.px(88), ry, Font::Body, theme::text);
      if (!r.sub.empty()) g.textRight(g.fit(r.sub, Font::Small, row.w / 2), row.x + row.w - g.px(22), row.cy() - g.fontH(Font::Small) / 2, Font::Small, s ? theme::selText : theme::textDim);
    }
    a.drawScrollbar({panel.x + panel.w + g.px(8), panel.y, g.px(20), panel.h}, sel_, rowsVis_, (int)rows_.size());
  }

  void input(App& a, const InputEvent& e) override {
    int n = (int)rows_.size();
    ListRow* r = n ? &rows_[(size_t)std::max(0, std::min(sel_, n - 1))] : nullptr;
    auto after = [&] {
      if (o_.refresh) {
        rows_ = o_.refresh(a);
        sel_ = std::min(sel_, std::max(0, (int)rows_.size() - 1));
      }
    };
    switch (e.a) {
      case Act::Back: a.pop(); return;
      case Act::Menu: a.push(makeMainMenu()); return;
      case Act::Random:
        if (o_.noX) return;
        if (o_.onX) o_.onX(a);
        else { a.cmd("RANDOM"); a.poll_now(); }
        return;
      case Act::Up: case Act::Down: {
        if (!n) return;
        const int d = e.a == Act::Up ? -1 : 1;
        int i = sel_;
        for (int k = 0; k < n; k++) {  // step over group titles; wrap only on a fresh press
          i += d;
          if (i < 0 || i >= n) { if (e.repeats) return; i = (i + n) % n; }
          if (!rows_[(size_t)i].header) { sel_ = i; return; }
        }
        return;
      }
      case Act::Left:
        if (o_.arrowsChange) { if (r && r->onLeft) { r->onLeft(a); after(); } return; }
        sel_ = std::max(0, sel_ - rowsVis_);
        return;
      case Act::Right:
        if (o_.arrowsChange) { if (r && r->onRight) { r->onRight(a); after(); } return; }
        sel_ = std::min(std::max(0, n - 1), sel_ + rowsVis_);
        return;
      case Act::L1: case Act::R1:
        if (o_.resort && !o_.sortNames.empty()) {
          int k = (int)o_.sortNames.size();
          sort_ = (sort_ + (e.a == Act::R1 ? 1 : k - 1)) % k;
          rows_ = o_.resort(a, sort_);
          sel_ = first_ = 0;
          a.toast(i18n::f("Sort: {1}", {i18n::tr(o_.sortNames[(size_t)sort_])}));
        }
        return;
      case Act::Fav:
        if (!r) return;
        if (r->onY) { r->onY(a); after(); }
        else if (r->isTrack) a.toggleFavoriteFor(r->entry.path, r->entry.title, r->entry.artist, r->entry.durSec * 1000);
        return;
      case Act::SelX: if (r && r->onSelX) { r->onSelX(a); after(); } return;
      case Act::SelY: if (r && r->onSelY) { r->onSelY(a); after(); } return;
      case Act::Confirm:
        if (r && r->onConfirm) { r->onConfirm(a); after(); }
        return;
      default: return;
    }
  }

 private:
  ListOpts o_;
  std::vector<ListRow> rows_;
  int sel_ = 0, first_ = 0, rowsVis_ = 10, sort_ = 0;
  uint32_t seenEpoch_ = ~0u;
};

static std::unique_ptr<Screen> savePresetScreen(App& a) {  // asks which slot gets the current sliders
  std::vector<ListRow> rows;
  for (int slot = 1; slot <= 2; slot++) {
    ListRow r;
    r.label = i18n::f("Save to Custom {1}", {std::to_string(slot)});
    r.sub = a.st.preset == "Custom " + std::to_string(slot) ? i18n::tr("active now") : "";
    r.icon = Icon::Eq;
    r.onConfirm = [slot](App& ap) {
      ap.cmd("EQSAVE\t" + std::to_string(slot));
      ap.poll_now();
      ap.pop();
      ap.toast(i18n::f("Saved to Custom {1}", {std::to_string(slot)}));
    };
    rows.push_back(r);
  }
  ListRow cancel;
  cancel.label = "Cancel";
  cancel.icon = Icon::Exit;
  cancel.onConfirm = [](App& ap) { ap.pop(); };
  rows.push_back(cancel);
  ListOpts o;
  o.title = "Save preset to...";
  o.icon = Icon::Eq;
  o.noX = true;
  return std::make_unique<ListScreen>(o, rows);
}

void Equalizer::savePreset(App& a) { a.push(savePresetScreen(a)); }

// ---------------------------------------------------------------- playlist helpers
std::vector<PlaylistEntry> toEntries(const std::vector<Track>& ts) {
  std::vector<PlaylistEntry> v;
  for (auto& t : ts) v.push_back({t.path, t.title, t.artist, t.durMs / 1000});
  return v;
}

void appendTo(App& a, const std::string& name, const std::vector<PlaylistEntry>& items) {
  std::vector<PlaylistEntry> cur;
  a.playlists->load(name, cur);
  int added = 0;
  for (auto& it : items) {
    bool dup = false;
    for (auto& c : cur) dup |= c.path == it.path;
    if (!dup) { cur.push_back(it); added++; }
  }
  if (a.playlists->save(name, cur)) a.toast(i18n::f("Added {1} to {2}", {std::to_string(added), name}));
  else a.toast("Could not write the playlist");
}

bool validName(App& a, const std::string& n) {
  if (n.empty() || n.find('/') != std::string::npos) { a.toast("Invalid name"); return false; }
  return true;
}

void saveQueueAs(App& a) {
  if (a.queue.empty()) { a.toast("The queue is empty"); return; }
  a.push(makeTextInput("Save queue as playlist", "Queue", false, [](App& ap, const std::string& name) {
    if (!validName(ap, name)) return;
    std::vector<PlaylistEntry> v;
    for (auto& q : ap.queue) v.push_back({q.path, q.title, q.artist, q.dur / 1000});
    ap.toast(ap.playlists->save(name, v) ? i18n::f("Saved playlist {1}", {name}) : "Could not write the playlist");
  }));
}

// ---------------------------------------------------------------- track lists with sorting
bool lessBy(const Track& x, const Track& y, int by) {
  auto lw = [](const std::string& s) { return lower(s); };
  switch (by) {
    case 0: return std::make_tuple(lw(x.title), lw(x.artist)) < std::make_tuple(lw(y.title), lw(y.artist));
    case 1: return std::make_tuple(lw(x.artist), lw(x.album), x.discNo, x.trackNo, lw(x.title)) < std::make_tuple(lw(y.artist), lw(y.album), y.discNo, y.trackNo, lw(y.title));
    case 2: return std::make_tuple(lw(x.album), x.discNo, x.trackNo, lw(x.title)) < std::make_tuple(lw(y.album), y.discNo, y.trackNo, lw(y.title));
    default: return std::make_tuple(x.discNo, x.trackNo, lw(x.title)) < std::make_tuple(y.discNo, y.trackNo, lw(y.title));
  }
}

std::vector<ListRow> trackRows(const std::vector<Track>& ts) {
  auto shared = std::make_shared<std::vector<Track>>(ts);
  std::vector<ListRow> rows;
  for (size_t i = 0; i < ts.size(); i++) {
    const Track& t = ts[i];
    ListRow r;
    r.label = t.title;
    r.sub = t.artist + "   " + fmtTime(t.durMs);
    r.icon = Icon::Note;
    r.isTrack = true;
    r.entry = {t.path, t.title, t.artist, t.durMs / 1000};
    r.onConfirm = [shared, i](App& a) { a.playTracks(*shared, (int)i); a.popToRoot(); };
    rows.push_back(r);
  }
  return rows;
}

std::unique_ptr<Screen> trackList(const std::string& title, Icon icon, std::vector<Track> tracks, int defaultSort,
                                  const std::string& empty = "No tracks. Menu > Library > Rescan Library") {
  auto data = std::make_shared<std::vector<Track>>(std::move(tracks));
  auto build = [data](App&, int by) {
    std::vector<Track> v = *data;
    std::stable_sort(v.begin(), v.end(), [by](const Track& x, const Track& y) { return lessBy(x, y, by); });
    return trackRows(v);
  };
  ListOpts o;
  o.title = title;
  o.icon = icon;
  o.empty = empty;
  o.sortNames = {"Title", "Artist", "Album", "Track #"};
  o.resort = build;
  // start in the requested sort order
  std::vector<Track> v = *data;
  std::stable_sort(v.begin(), v.end(), [defaultSort](const Track& x, const Track& y) { return lessBy(x, y, defaultSort); });
  auto scr = std::make_unique<ListScreen>(o, trackRows(v));
  scr->setSort(defaultSort);
  return scr;
}

std::unique_ptr<Screen> albumList(App& a, const std::string& artist) {
  std::vector<ListRow> rows;
  for (auto& al : a.lib.albums(artist)) {
    ListRow r;
    r.label = al.album;
    r.sub = al.artist + "   " + i18n::f("{1} tracks", {std::to_string(al.tracks)});
    r.icon = Icon::Disc;
    std::string album = al.album, aa = al.artist;
    r.onConfirm = [album, aa](App& ap) { ap.push(trackList(album, Icon::Disc, ap.lib.tracksByAlbum(album, aa), 3)); };
    rows.push_back(r);
  }
  ListOpts o;
  o.title = artist.empty() ? "Albums" : artist;
  o.icon = Icon::Disc;
  o.empty = "No albums yet";
  return std::make_unique<ListScreen>(o, rows);
}

// ---------------------------------------------------------------- playlists
std::unique_ptr<Screen> playlistEntries(const std::string& name) {
  auto build = [name](App& a) {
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
      r.onConfirm = [shared, i, name](App& ap) { ap.playRows(*shared, (int)i, name); ap.popToRoot(); };
      r.onSelY = [name, i](App& ap) {  // Select+Y removes the entry from this playlist
        std::vector<PlaylistEntry> cur;
        ap.playlists->load(name, cur);
        if (i < cur.size()) { cur.erase(cur.begin() + (long)i); ap.playlists->save(name, cur); ap.toast(i18n::f("Removed from {1}", {name})); }
      };
      rows.push_back(r);
    }
    return rows;
  };
  ListOpts o;
  o.title = name;
  o.icon = name == "Favorites" ? Icon::Heart : Icon::List;
  o.empty = name == "Favorites" ? "No favorites yet. Press Y on a track." : "Empty playlist";
  o.note = "Select+Y remove";
  o.refresh = build;
  return std::make_unique<ListScreen>(o, std::vector<ListRow>{});
}

// Rows get built lazily (they need the App), so screens built before first draw use this shim.
class Deferred : public Screen {
 public:
  explicit Deferred(std::function<std::unique_ptr<Screen>(App&)> f) : f_(std::move(f)) {}
  void draw(App& a) override { ensure(a); inner_->draw(a); }
  void input(App& a, const InputEvent& e) override { ensure(a); inner_->input(a, e); }
  bool wantsVis() const override { return false; }

 private:
  void ensure(App& a) { if (!inner_) inner_ = f_(a); }
  std::function<std::unique_ptr<Screen>(App&)> f_;
  std::unique_ptr<Screen> inner_;
};

std::vector<ListRow> playlistRows(App& a) {
  std::vector<ListRow> rows;
  ListRow nw;
  nw.label = "+ New playlist from queue";
  nw.icon = Icon::List;
  nw.onConfirm = [](App& ap) { saveQueueAs(ap); };
  rows.push_back(nw);
  for (auto& n : a.playlists->list()) {
    std::vector<PlaylistEntry> v;
    a.playlists->load(n, v);
    ListRow r;
    r.label = n;
    r.sub = i18n::f("{1} tracks", {std::to_string(v.size())});
    r.icon = n == "Favorites" ? Icon::Heart : Icon::List;
    r.onConfirm = [n](App& ap) { ap.push(playlistEntries(n)); };
    if (n != "Favorites") {
      r.onSelX = [n](App& ap) {
        ap.push(makeTextInput("Rename playlist", n, false, [n](App& a2, const std::string& nn) {
          if (validName(a2, nn)) a2.toast(a2.playlists->rename(n, nn) ? "Renamed" : "Could not rename");
        }));
      };
      r.onSelY = [n](App& ap) {
        ap.push(makeConfirm(i18n::f("Delete playlist \"{1}\"?", {n}), [n](App& a2) { a2.toast(a2.playlists->remove(n) ? "Deleted" : "Could not delete"); a2.pop(); }));
      };
    }
    rows.push_back(r);
  }
  return rows;
}

// Playlist picker used by "add to playlist"; also offers a new playlist.
}  // namespace

void addToPlaylistFlow(App& a, std::vector<PlaylistEntry> items) {
  if (items.empty()) { a.toast("Nothing to add"); return; }
  auto shared = std::make_shared<std::vector<PlaylistEntry>>(std::move(items));
  std::vector<ListRow> rows;
  ListRow nw;
  nw.label = "+ New playlist...";
  nw.icon = Icon::List;
  nw.onConfirm = [shared](App& ap) {
    ap.pop();
    ap.push(makeTextInput("New playlist name", "", false, [shared](App& a2, const std::string& name) {
      if (!validName(a2, name)) return;
      std::vector<PlaylistEntry> none;
      a2.playlists->save(name, none);
      appendTo(a2, name, *shared);
    }));
  };
  rows.push_back(nw);
  for (auto& n : a.playlists->list()) {
    ListRow r;
    r.label = n;
    r.icon = n == "Favorites" ? Icon::Heart : Icon::List;
    r.onConfirm = [n, shared](App& ap) { ap.pop(); appendTo(ap, n, *shared); };
    rows.push_back(r);
  }
  ListOpts o;
  o.title = i18n::f(shared->size() == 1 ? "Add {1} track to..." : "Add {1} tracks to...", {std::to_string(shared->size())});
  o.icon = Icon::List;
  a.push(std::make_unique<ListScreen>(o, rows));
}

namespace {

// ---------------------------------------------------------------- settings
std::string onOff(bool b) { return b ? "On" : "Off"; }

std::vector<ListRow> settingsRows(App& a) {
  std::vector<ListRow> rows;
  auto add = [&](const std::string& label, const std::string& val, Icon ic, std::function<void(App&)> go,
                 std::function<void(App&)> left = nullptr, std::function<void(App&)> right = nullptr) {
    ListRow r;
    r.label = label;
    r.sub = val;
    r.icon = ic;
    r.onConfirm = go;
    r.onLeft = left ? left : go;
    r.onRight = right ? right : go;
    rows.push_back(r);
  };
  auto toggle = [](const char* key, bool def) {
    return [key, def](App& ap) { ap.settings.setBool(key, !ap.settings.getBool(key, def)); ap.saveSettings(); };
  };
  auto group = [&](const std::string& name) {
    ListRow h;
    h.label = name;
    h.header = true;
    rows.push_back(h);
  };
  group("Library");
  add("Music folder", a.settings.get("music_dir", "/roms/music"), Icon::Folder, [](App& ap) {
    ap.push(makeTextInput("Music folder", ap.settings.get("music_dir", "/roms/music"), false, [](App& a2, const std::string& p) {
      if (p.empty() || p[0] != '/') { a2.toast("Use a full path starting with /"); return; }
      a2.settings.set("music_dir", p);
      a2.saveSettings();
      a2.startScan(false);
      a2.toast("Music folder set; scanning");
    }));
  });
  add("Scan on start", onOff(a.settings.getBool("scan_on_start", true)), Icon::Library, toggle("scan_on_start", true));
  add("Playlists folder", a.settings.get("playlists_dir", "/roms/music/playlists"), Icon::List, [](App& ap) {
    ap.push(makeTextInput("Playlists folder", ap.settings.get("playlists_dir", "/roms/music/playlists"), false, [](App& a2, const std::string& p) {
      if (p.empty() || p[0] != '/') { a2.toast("Use a full path starting with /"); return; }
      a2.settings.set("playlists_dir", p);
      a2.saveSettings();
      a2.playlists = std::make_unique<Playlists>(p);
      a2.toast("Playlists folder changed");
    }));
  });
  add("Rescan library", i18n::f("{1} tracks", {std::to_string(a.lib.trackCount())}), Icon::Library, [](App& ap) { ap.startScan(false); ap.toast("Scanning new and changed files"); });
  add("Full rescan", "re-read every file", Icon::Library, [](App& ap) { ap.startScan(true); ap.toast("Re-reading every file"); });
  group("Audio");
  {
    auto flip = [](App& ap) { ap.cmd(std::string("EQMODE\t") + (ap.st.bands == 10 ? "5" : "10")); ap.poll_now(); };
    add("Equalizer bands", i18n::f("{1} bands", {std::to_string(a.st.bands)}), Icon::Eq, flip, flip, flip);
  }
  auto cyclePreset = [](bool speaker, int d) {
    return [speaker, d](App& ap) {
      const std::string cur = speaker ? ap.st.spk : ap.st.hp;
      int i = 0;
      for (int k = 0; k < 9; k++) if (cur == kPresetNames[k]) i = k;
      ap.cmd(std::string(speaker ? "SPKPRESET\t" : "HPPRESET\t") + kPresetNames[(i + d + 9) % 9]);
      ap.poll_now();
    };
  };
  add("Speaker EQ preset", a.st.spk, Icon::Speaker, cyclePreset(true, 1), cyclePreset(true, -1), cyclePreset(true, 1));
  add("Headphone EQ preset", a.st.hp, Icon::Headphones, cyclePreset(false, 1), cyclePreset(false, -1), cyclePreset(false, 1));
  group("Playback and display");
  {
    auto cycle = [](int d) {
      return [d](App& ap) {
        auto names = theme::available(ap.themeRoots());
        int cur = 0;
        for (size_t i = 0; i < names.size(); i++)
          if (names[i] == theme::name()) cur = (int)i;
        int n = (int)names.size();
        ap.settings.set("theme", names[(size_t)((cur + d + n) % n)]);
        ap.loadTheme();
        ap.saveSettings();
      };
    };
    add("Theme", theme::name(), Icon::Disc, cycle(1), cycle(-1), cycle(1));
  }
  add("On-Screen Help", a.helpVisible() ? "Hide" : "Show", Icon::List, toggle("onscreen_help", true));
  add("Sleep timer turns display off", onOff(a.st.sleepDisp), Icon::Clock, [](App& ap) {
    ap.cmd(std::string("SLEEPDISPLAY\t") + (ap.st.sleepDisp ? "off" : "on"));
    ap.poll_now();
  });
  add("Scroll long titles", onOff(a.settings.getBool("scroll_titles", true)), Icon::Note, toggle("scroll_titles", true));
  group("Controls");
  add("L1/R1 = Previous/Next", onOff(a.controls.l1r1Tracks), Icon::Next, [](App& ap) {
    ap.controls.l1r1Tracks = !ap.controls.l1r1Tracks;
    ap.settings.setBool("l1r1_tracks", ap.controls.l1r1Tracks);
    ap.saveSettings();
  });
  add("Right stick = volume", onOff(a.controls.stickVolume), Icon::Speaker, [](App& ap) {
    ap.controls.stickVolume = !ap.controls.stickVolume;
    ap.settings.setBool("stick_volume", ap.controls.stickVolume);
    ap.saveSettings();
  });
  add("Left stick = seek", onOff(a.controls.stickSeek), Icon::Next, [](App& ap) {
    ap.controls.stickSeek = !ap.controls.stickSeek;
    ap.settings.setBool("stick_seek", ap.controls.stickSeek);
    ap.saveSettings();
  });
  add("Bluetooth headset buttons", onOff(a.settings.getBool("avrcp", true)), Icon::Headphones, toggle("avrcp", true));
  group("System");
  {
    auto cycle = [](int d) {
      return [d](App& ap) {
        std::vector<std::string> opts = {"auto"};
        for (auto& l : i18n::languages()) opts.push_back(l.code);
        const std::string cur = ap.settings.get("language", "auto");
        int i = 0;
        for (size_t k = 0; k < opts.size(); k++) if (opts[k] == cur) i = (int)k;
        const std::string nx = opts[(size_t)((i + d + (int)opts.size()) % (int)opts.size())];
        ap.settings.set("language", nx);
        ap.saveSettings();
        i18n::setLanguage(nx, assetDir());
      };
    };
    const std::string cur = a.settings.get("language", "auto");
    const std::string shown = cur == "auto" ? i18n::f("Auto ({1})", {i18n::nativeName(i18n::current())}) : i18n::nativeName(cur);
    add("Language", shown, Icon::Note, cycle(1), cycle(-1), cycle(1));
  }
  add("Logging", onOff(logEnabled()), Icon::Note, [](App& ap) {
    bool on = !logEnabled();
    ap.settings.setBool("logging", on);
    ap.saveSettings();
    ap.cmd(std::string("LOGGING\t") + (on ? "on" : "off"));
    logEnable(on);
    ap.toast(on ? "Logging on" : "Logging off");
  });
  add("About", "DavMP3 " DAVMP3_VERSION, Icon::Note, [](App& ap) { ap.toast("DavMP3 " DAVMP3_VERSION ", engine davmp3d + UI davmp3"); });
  return rows;
}

// ---------------------------------------------------------------- sleep timer
std::vector<ListRow> sleepRows(App& a) {
  std::vector<ListRow> rows;
  std::string state = "Off";
  if (a.st.sleep == "track") state = "End of track";
  else if (a.st.sleep != "off") state = i18n::f("{1} min left", {std::to_string((atoi(a.st.sleep.c_str()) + 59) / 60)});
  ListRow head;
  head.label = "Status";
  head.sub = state;
  head.icon = Icon::Clock;
  rows.push_back(head);
  static const char* mins[] = {"15", "30", "45", "60", "90", "120"};
  for (const char* m : mins) {
    ListRow r;
    r.label = i18n::f("{1} minutes", {m});
    r.icon = Icon::Clock;
    std::string mm = m;
    r.onConfirm = [mm](App& ap) { ap.cmd("SLEEP\t" + mm); ap.poll_now(); ap.toast(i18n::f("Sleep timer: {1}", {i18n::f("{1} minutes", {mm})})); };
    rows.push_back(r);
  }
  ListRow eot;
  eot.label = "End of current track";
  eot.icon = Icon::Clock;
  eot.onConfirm = [](App& ap) { ap.cmd("SLEEP\ttrack"); ap.poll_now(); ap.toast("Sleep timer: end of track"); };
  rows.push_back(eot);
  ListRow cust;
  cust.label = "Custom duration...";
  cust.icon = Icon::Clock;
  cust.onConfirm = [](App& ap) {
    ap.push(makeTextInput("Sleep timer in minutes", "", true, [](App& a2, const std::string& v) {
      int m = atoi(v.c_str());
      if (m < 1 || m > 1440) { a2.toast("Enter 1 to 1440 minutes"); return; }
      a2.cmd("SLEEP\t" + std::to_string(m));
      a2.poll_now();
      a2.toast(i18n::f("Sleep timer: {1}", {i18n::f("{1} minutes", {std::to_string(m)})}));
    }));
  };
  rows.push_back(cust);
  ListRow off;
  off.label = "Turn timer off";
  off.icon = Icon::Exit;
  off.onConfirm = [](App& ap) { ap.cmd("SLEEP\toff"); ap.poll_now(); ap.toast("Sleep timer off"); };
  rows.push_back(off);
  ListRow disp;
  disp.label = "Turn display off when done";
  disp.sub = onOff(a.st.sleepDisp);
  disp.icon = Icon::Gear;
  disp.onConfirm = [](App& ap) { ap.cmd(std::string("SLEEPDISPLAY\t") + (ap.st.sleepDisp ? "off" : "on")); ap.poll_now(); };
  rows.push_back(disp);
  return rows;
}

}  // namespace

std::unique_ptr<Screen> makeNowPlaying() { return std::make_unique<NowPlaying>(); }
std::unique_ptr<Screen> makeMainMenu() { return std::make_unique<MainMenu>(); }
// ================================================================ Volume slider
// Sets the ALSA 'Playback' control through the engine (VOL), the same control ogage changes with the hardware keys.
class VolumeScreen : public Screen {
 public:
  bool overlay() const override { return true; }
  int v = -1;
  void draw(App& a) override {
    Gfx& g = a.gfx;
    if (v < 0) v = a.st.vol < 0 ? 50 : a.st.vol;
    g.fill({0, 0, g.W, g.H}, Col{0, 0, 0, 90});
    const float pw = 700;
    float px = (g.dw - pw * std::min(1.f, g.dw / 900.f)) / 2;
    R pop = g.rect(px, 400, pw, 220);
    g.rrectBorder(pop, g.px(14), std::max(2, g.px(4)), theme::popupBorder, theme::bgDeep);
    g.textCenter("Volume", pop.cx(), pop.y + g.px(18), Font::BodyBold, theme::text);
    drawIcon(g, Icon::Speaker, {pop.x + g.px(40), pop.y + g.px(100), g.px(48), g.px(48)}, theme::text);
    R tr{pop.x + g.px(110), pop.y + g.px(112), pop.w - g.px(110 + 150), g.px(24)};
    g.rrect(tr, g.px(10), theme::sliderTrack);
    g.rrect({tr.x, tr.y, std::max(g.px(20), tr.w * v / 100), tr.h}, g.px(10), theme::sliderFill);
    int kx = tr.x + tr.w * v / 100;
    g.rrectBorder({kx - g.px(14), tr.cy() - g.px(22), g.px(28), g.px(44)}, g.px(8), g.px(3), theme::knobBorder, theme::knob);
    g.textRight(std::to_string(v) + "%", pop.x + pop.w - g.px(30), pop.y + g.px(100), Font::BodyBold, theme::text);
    g.textCenter("Left/Right change   B close", pop.cx(), pop.y + g.px(170), Font::Small, theme::textDim);
  }
  void input(App& a, const InputEvent& e) override {
    if (e.a == Act::Back || e.a == Act::Confirm || e.a == Act::Menu) { a.pop(); return; }
    int d = e.a == Act::Left ? -1 : e.a == Act::Right ? 1 : 0;
    if (!d) return;
    if (v < 0) v = a.st.vol < 0 ? 50 : a.st.vol;
    v = std::max(0, std::min(100, v + d));
    a.noteVolumeSet();
    a.cmd("VOL\t" + std::to_string(v));
    a.st.vol = v;
  }
};
std::unique_ptr<Screen> makeVolume() { return std::make_unique<VolumeScreen>(); }

std::unique_ptr<Screen> makeEqualizer() { return std::make_unique<Equalizer>(); }
std::unique_ptr<Screen> makeSavePresetPopup(App& a) { return savePresetScreen(a); }
std::unique_ptr<Screen> makeQueueScreen() { return std::make_unique<QueueScreen>(); }
std::unique_ptr<Screen> makeVisualizer() { return std::make_unique<Visualizer>(); }

std::unique_ptr<Screen> makeSettings() {
  return std::make_unique<Deferred>([](App& a) {
    ListOpts o;
    o.title = "Settings";
    o.icon = Icon::Gear;
    o.arrowsChange = true;
    o.refresh = settingsRows;
    return std::make_unique<ListScreen>(o, settingsRows(a));
  });
}

std::unique_ptr<Screen> makeSleepTimer() {
  return std::make_unique<Deferred>([](App& a) {
    ListOpts o;
    o.title = "Sleep Timer";
    o.icon = Icon::Clock;
    o.refresh = sleepRows;
    return std::make_unique<ListScreen>(o, sleepRows(a));
  });
}

std::unique_ptr<Screen> makePlaylistsScreen() {
  return std::make_unique<Deferred>([](App& a) {
    ListOpts o;
    o.title = "Playlists";
    o.icon = Icon::List;
    o.note = "Select+X rename   Select+Y delete";
    o.refresh = playlistRows;
    return std::make_unique<ListScreen>(o, playlistRows(a));
  });
}

std::unique_ptr<Screen> makeSearch() {
  return makeTextInput("Search artist, album or track", "", false, [](App& a, const std::string& q) {
    if (q.empty()) return;
    a.push(trackList(i18n::f("Search: {1}", {q}), Icon::Search, a.lib.search(q), 0, i18n::f("No matches for \"{1}\"", {q})));
  });
}

std::unique_ptr<Screen> makeLibraryRoot() {
  std::vector<ListRow> rows;
  auto add = [&](const char* label, Icon ic, std::function<void(App&)> f) {
    ListRow r;
    r.label = label;
    r.icon = ic;
    r.onConfirm = f;
    rows.push_back(r);
  };
  add("All Tracks", Icon::Note, [](App& a) { a.push(trackList("All Tracks", Icon::Note, a.lib.tracks(SortBy::Title), 0)); });
  add("Artists", Icon::Disc, [](App& a) {
    std::vector<ListRow> rs;
    for (auto& ar : a.lib.artists()) {
      ListRow r;
      r.label = ar.artist;
      r.sub = i18n::f("{1} albums, {2} tracks", {std::to_string(ar.albums), std::to_string(ar.tracks)});
      r.icon = Icon::Disc;
      std::string nm = ar.artist;
      r.onConfirm = [nm](App& ap) { ap.push(albumList(ap, nm)); };
      rs.push_back(r);
    }
    ListOpts o;
    o.title = "Artists";
    o.icon = Icon::Disc;
    o.empty = "No artists yet. Menu > Library > Rescan Library";
    a.push(std::make_unique<ListScreen>(o, rs));
  });
  add("Albums", Icon::Disc, [](App& a) { a.push(albumList(a, "")); });
  add("Folders", Icon::Folder, [](App& a) { a.push(makeFolders(a.settings.get("music_dir", "/roms/music"))); });
  add("Search", Icon::Search, [](App& a) { a.push(makeSearch()); });
  add("Favorites", Icon::Heart, [](App& a) { a.push(playlistEntries("Favorites")); });
  add("Playlists", Icon::List, [](App& a) { a.push(makePlaylistsScreen()); });
  add("Rescan Library", Icon::Library, [](App& a) { a.startScan(false); a.toast("Scanning for new and changed files"); });
  add("Full Rescan", Icon::Library, [](App& a) { a.startScan(true); a.toast("Re-reading every file"); });
  ListOpts o;
  o.title = "Library";
  o.icon = Icon::Library;
  return std::make_unique<ListScreen>(o, rows);
}

// ---------------------------------------------------------------- folder browser (file manager style)
namespace {

namespace fsys = std::filesystem;

struct FsEntry { std::string name; bool dir = false; };

std::string normDir(std::string d) {
  while (d.size() > 1 && d.back() == '/') d.pop_back();
  return d.empty() ? "/" : d;
}
std::string parentOf(const std::string& d) {
  size_t p = d.rfind('/');
  return p == std::string::npos || p == 0 ? "/" : d.substr(0, p);
}
std::string baseOf(const std::string& d) { return d.substr(d.rfind('/') == std::string::npos ? 0 : d.rfind('/') + 1); }
std::string childOf(const std::string& d, const std::string& n) { return (d == "/" ? std::string() : d) + "/" + n; }

// Folders and playable audio files of one directory (dot-entries hidden). False if it cannot be read.
bool listFs(const std::string& dir, std::vector<FsEntry>& out) {
  std::error_code ec;
  fsys::directory_iterator it(dir, fsys::directory_options::skip_permission_denied, ec);
  if (ec) return false;
  for (fsys::directory_iterator end; it != end; it.increment(ec)) {
    if (ec) break;
    std::string n = it->path().filename().string();
    if (n.empty() || n[0] == '.') continue;
    std::error_code e2;
    if (it->is_directory(e2)) out.push_back({n, true});
    else if (it->is_regular_file(e2) && isAudioFile(n)) out.push_back({n, false});
  }
  std::sort(out.begin(), out.end(), [](const FsEntry& x, const FsEntry& y) {
    if (x.dir != y.dir) return x.dir;
    return lower(x.name) < lower(y.name);
  });
  return true;
}

Track trackFor(App& a, const std::string& path) {
  Track t;
  if (a.lib.trackByPath(path, t)) return t;
  t = Track{};
  t.path = path;
  std::string n = baseOf(path);
  size_t dot = n.rfind('.');
  t.title = dot == std::string::npos ? n : n.substr(0, dot);
  return t;
}

// Every audio file in a folder and all its subfolders (hidden folders skipped, capped at 5000).
std::vector<Track> collectAudio(App& a, const std::string& dir) {
  std::vector<std::string> paths;
  std::error_code ec;
  fsys::recursive_directory_iterator it(dir, fsys::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end && paths.size() < 5000; it.increment(ec)) {
    std::string n = it->path().filename().string();
    std::error_code e2;
    if (!n.empty() && n[0] == '.') { if (it->is_directory(e2)) it.disable_recursion_pending(); continue; }
    if (it->is_regular_file(e2) && isAudioFile(n)) paths.push_back(it->path().string());
  }
  std::sort(paths.begin(), paths.end(), [](const std::string& x, const std::string& y) { return lower(x) < lower(y); });
  std::vector<Track> out;
  for (auto& p : paths) out.push_back(trackFor(a, p));
  return out;
}

class FolderBrowser : public Screen {
 public:
  const char* themeKey() const override { return "folders"; }
  explicit FolderBrowser(std::string start) : dir_(normDir(std::move(start))) {}
  void draw(App& a) override { ensure(a); inner_->draw(a); }
  void input(App& a, const InputEvent& e) override {
    ensure(a);
    inner_->input(a, e);
    if (!goto_.empty()) {  // navigation requested by a row: done here, after the list has finished with the key
      std::string target = std::move(goto_), sel = std::move(gotoSel_);
      goto_.clear();
      gotoSel_.clear();
      std::vector<FsEntry> probe;
      if (!listFs(target, probe)) { a.toast(i18n::f("Cannot open {1}", {baseOf(target)})); return; }
      dir_ = target;
      build(a, sel);
    }
  }

 private:
  void ensure(App& a) {
    if (inner_) return;
    std::vector<FsEntry> probe;
    if (!listFs(dir_, probe)) dir_ = "/";
    build(a, "");
  }

  void build(App& a, const std::string& selectName) {
    std::vector<FsEntry> entries;
    listFs(dir_, entries);
    std::vector<ListRow> rows;
    std::vector<std::string> names;
    auto files = std::make_shared<std::vector<Track>>();
    for (auto& e : entries) if (!e.dir) files->push_back(trackFor(a, childOf(dir_, e.name)));

    if (dir_ != "/") {
      ListRow up;
      up.label = ".. (up one level)";
      up.icon = Icon::Up;
      up.onConfirm = [this](App&) { up_(); };
      rows.push_back(up);
      names.push_back("..");
    }
    ListRow pf;
    pf.label = "<Play Folder>";
    pf.sub = "this folder and subfolders";
    pf.icon = Icon::Play;
    const std::string here = dir_;
    pf.onConfirm = [here](App& ap) {
      auto ts = collectAudio(ap, here);
      if (ts.empty()) { ap.toast("No music in this folder"); return; }
      ap.playTracks(ts, 0, baseOf(here));
      ap.toast(i18n::f("Playing {1} tracks", {std::to_string(ts.size())}));
    };
    pf.onY = [here](App& ap) { addToPlaylistFlow(ap, toEntries(collectAudio(ap, here))); };
    rows.push_back(pf);
    names.push_back("<Play Folder>");

    size_t fi = 0;
    for (auto& e : entries) {
      ListRow r;
      names.push_back(e.name);
      if (e.dir) {
        const std::string child = childOf(dir_, e.name);
        r.label = e.name;
        r.icon = Icon::Folder;
        r.onConfirm = [this, child](App&) { goto_ = child; };
        r.onY = [child](App& ap) { addToPlaylistFlow(ap, toEntries(collectAudio(ap, child))); };
      } else {
        const Track t = (*files)[fi];
        const size_t idx = fi++;
        r.label = t.title.empty() ? e.name : t.title;
        r.sub = (t.artist.empty() ? std::string() : t.artist + "   ") + (t.durMs ? fmtTime(t.durMs) : std::string());
        r.icon = Icon::Note;
        r.isTrack = true;
        r.entry = {t.path, t.title, t.artist, t.durMs / 1000};
        r.onConfirm = [files, idx](App& ap) {
          ap.playTracks(*files, (int)idx);  // one track picked: no playlist or folder source
          ap.toast(i18n::f("Playing: {1}", {(*files)[idx].title.empty() ? i18n::tr("track") : (*files)[idx].title}));
        };
        r.onY = [t](App& ap) { addToPlaylistFlow(ap, toEntries({t})); };
      }
      rows.push_back(r);
    }

    ListOpts o;
    o.icon = Icon::Folder;
    o.noLayout = true;
    o.empty = "No folders or audio files here";
    o.hintX = "Up one level";
    o.hintY = "Add to playlist";
    o.onX = [this](App& ap) {
      if (dir_ == "/") ap.toast("Already at the top folder");
      else up_();
    };
    // Title is the path; when it is too long the left part is cut: ".../Music/Rock"
    std::string title = dir_;
    const int maxW = a.gfx.W - a.gfx.px(260);
    while (a.gfx.textW(title, Font::Time) > maxW && title.size() > 8) {
      size_t sl = title.find('/', title.size() > 3 && title.compare(0, 4, ".../") == 0 ? 4 : 1);
      if (sl == std::string::npos) break;
      title = ".../" + title.substr(sl + 1);
    }
    o.title = title;
    auto scr = std::make_unique<ListScreen>(o, rows);
    for (size_t i = 0; i < names.size(); i++)
      if (!selectName.empty() && names[i] == selectName) { scr->setSel((int)i); break; }
    inner_ = std::move(scr);
  }

  void up_() {
    goto_ = parentOf(dir_);
    gotoSel_ = baseOf(dir_);  // the cursor lands on the folder we came from
  }

  std::string dir_, goto_, gotoSel_;
  std::unique_ptr<ListScreen> inner_;
};

}  // namespace

std::unique_ptr<Screen> makeFolders(const std::string& dir) { return std::make_unique<FolderBrowser>(dir); }

}  // namespace dav
