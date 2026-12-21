#include "ui/visplugin.h"

#include <SDL_image.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <dirent.h>
#include <sys/stat.h>

#include "common/util.h"

namespace dav {

namespace {
bool parseRect(const std::string& s, SDL_Rect& r) {
  int x, y, w, h;
  if (sscanf(s.c_str(), "%d,%d,%d,%d", &x, &y, &w, &h) != 4) return false;
  r = {x, y, w, h};
  return true;
}
bool parseColor(const std::string& s, SDL_Color& c) {
  unsigned v;
  if (s.size() != 7 || s[0] != '#' || sscanf(s.c_str() + 1, "%x", &v) != 1) return false;
  c = {(Uint8)(v >> 16), (Uint8)(v >> 8), (Uint8)v, 255};
  return true;
}
// Next UTF-8 code point.
uint32_t nextCp(const std::string& s, size_t& i) {
  unsigned char c = (unsigned char)s[i++];
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
  uint32_t cp = c & (0x3F >> n);
  while (n-- > 0 && i < s.size()) cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
  return cp;
}
}  // namespace

std::vector<std::string> findVisPlugins(const std::vector<std::string>& roots) {
  std::vector<std::string> out;
  for (auto& root : roots) {
    DIR* d = opendir(root.c_str());
    if (!d) continue;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n == "." || n == "..") continue;
      struct stat st;
      if (stat((root + "/" + n + "/visualizer.ini").c_str(), &st) == 0) names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (auto& n : names) out.push_back(root + "/" + n);
  }
  return out;
}

VisPlugin::~VisPlugin() {
  for (auto& kv : anims_) for (auto* t : kv.second.frames) if (t) SDL_DestroyTexture(t);
  for (auto* t : owned_) if (t) SDL_DestroyTexture(t);
  for (auto& l : lab_) if (l.t) SDL_DestroyTexture(l.t);
  if (ledGlow_) SDL_DestroyTexture(ledGlow_);
  if (meterGlow_) SDL_DestroyTexture(meterGlow_);
  for (auto& kv : fonts_) if (kv.second) TTF_CloseFont(kv.second);
}

namespace {
std::vector<std::string> csv(const std::string& s) {
  std::vector<std::string> o;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find(',', a);
    if (b == std::string::npos) b = s.size();
    std::string t = s.substr(a, b - a);
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    if (!t.empty()) o.push_back(t);
    a = b + 1;
  }
  return o;
}
}  // namespace

// Reads one layout. With prefix "wide." every key is looked up as "wide.<key>" first, then as "<key>".
void VisPlugin::parse(const Ini& ini, const std::string& prefix, Layout& l) {
  auto get = [&](const std::string& k, const std::string& def = "") { return ini.get(prefix + k, ini.get(k, def)); };
  l.dw = std::max(1, atoi(get("design_w", "1024").c_str()));
  l.dh = std::max(1, atoi(get("design_h", "768").c_str()));
  l.frame = get("frame");
  l.anim = get("anim");
  l.labelFont = get("label_font");
  parseRect(get("anim_rect"), l.animRect);
  l.animZoom = std::max(1.f, (float)atof(get("anim_zoom", "1").c_str()));  // 1 = just covers anim_rect
  l.animDx = atoi(get("anim_dx", "0").c_str());                            // shift right (design pixels)
  l.animDy = atoi(get("anim_dy", "0").c_str());                            // shift down (design pixels)
  l.ledOff = get("led_off");
  parseRect(get("label_rect"), l.labelRect);
  parseColor(get("label_color"), l.labelCol);
  {  // led=x,y,radius: the lens of the LED in the frame, made to glow while playing
    int x, y, r;
    if (sscanf(get("led").c_str(), "%d,%d,%d", &x, &y, &r) == 3) { l.ledX = x; l.ledY = y; l.ledR = r; }
  }
  l.defFocus = atoi(get("default_button", "1").c_str()) - 1;
  for (int i = 1; i <= 8; i++) {
    const std::string k = "button" + std::to_string(i) + "_";
    Button b;
    b.action = get(k + "action");
    if (b.action.empty() || !parseRect(get(k + "rect"), b.rect)) continue;
    b.image = get(k + "image");
    l.buttons.push_back(b);
  }
  l.defFocus = std::max(0, std::min(l.defFocus, std::max(0, (int)l.buttons.size() - 1)));
  // Level meter. Vertical (default): meter_x = left edge of each column, meter_w = segment width, meter_rows = top:height of
  // each segment (top first), meter_colors = lit colour of each segment (top first); lit from the bottom.
  // meter_orient=horizontal: meter_segs = x:width of each segment (left first), meter_lines = y:height of each channel's
  // row, meter_colors = lit colour of each segment (left first); lit from the left.
  {
    std::vector<SDL_Color> cols;
    for (auto& c : csv(get("meter_colors"))) {
      SDL_Color col{255, 255, 255, 255};
      parseColor(c, col);
      cols.push_back(col);
    }
    auto pairs = [&](const std::string& key) {
      std::vector<std::pair<int, int>> o;
      for (auto& r : csv(get(key))) {
        int a, b;
        if (sscanf(r.c_str(), "%d:%d", &a, &b) == 2) o.push_back({a, b});
      }
      return o;
    };
    Meter& m = l.meter;
    if (get("meter_orient") == "horizontal") {
      auto segs = pairs("meter_segs"), lines = pairs("meter_lines");
      const size_t n = std::min(segs.size(), cols.size());
      for (auto& ln : lines) {
        m.cells.emplace_back();
        for (size_t k = 0; k < n; k++) m.cells.back().push_back({segs[k].first, ln.first, segs[k].second, ln.second});
      }
      m.lit.assign(cols.begin(), cols.begin() + (long)n);
    } else {
      std::vector<int> xs;
      for (auto& x : csv(get("meter_x"))) xs.push_back(atoi(x.c_str()));
      const int w = atoi(get("meter_w", "0").c_str());
      auto rows = pairs("meter_rows");
      const size_t n = std::min(rows.size(), cols.size());
      for (int x : xs) {
        m.cells.emplace_back();
        for (size_t k = 0; k < n; k++) {  // k = 0 is the bottom segment = the last row listed
          const auto& r = rows[n - 1 - k];
          m.cells.back().push_back({x, r.first, w, r.second});
        }
      }
      for (size_t k = 0; k < n; k++) m.lit.push_back(cols[n - 1 - k]);
    }
  }
  l.meter.unlit = (float)atof(get("meter_unlit", "0.09").c_str());
  l.meter.glow = atoi(get("meter_glow", "1").c_str());
  parseRect(get("meter_bg"), l.meter.bg);
  parseColor(get("meter_bg_color", "#070706"), l.meter.bgCol);
  l.valid = true;
}

bool VisPlugin::open(const std::string& dir) {
  Ini ini;
  if (!ini.load(dir + "/visualizer.ini")) return false;
  dir_ = dir;
  name_ = ini.get("name");
  if (name_.empty()) return false;
  for (auto& n : csv(ini.get("types"))) {  // types=A,B
    Type t;
    t.name = n;
    t.overlay = ini.get("type_" + n + "_overlay");
    t.hasLabel = parseRect(ini.get("type_" + n + "_label_gif"), t.labelGif);
    types_.push_back(t);
  }
  labelModes_ = csv(ini.get("label_modes"));
  for (auto& n : csv(ini.get("writing"))) {  // writing=cursive,print
    Writing w;
    w.name = n;
    w.font = ini.get("writing_" + n + "_font");
    w.scale = std::max(0.3f, (float)atof(ini.get("writing_" + n + "_scale", "1").c_str()));
    w.opacity = std::max(0.f, std::min(1.f, (float)atof(ini.get("writing_" + n + "_opacity", "100").c_str()) / 100.f));  // percent
    if (!w.font.empty()) writing_.push_back(w);
  }
  parse(ini, "", std_);
  bool hasWide = false, hasSq = false;
  for (auto& kv : ini.all()) {
    if (kv.first.compare(0, 5, "wide.") == 0) hasWide = true;
    if (kv.first.compare(0, 7, "square.") == 0) hasSq = true;
  }
  if (hasWide) parse(ini, "wide.", wide_);
  if (hasSq) parse(ini, "square.", sq_);
  return true;
}

SDL_Texture* VisPlugin::tex(Gfx& g, const std::string& rel) {
  if (rel.empty()) return nullptr;
  SDL_Surface* s = IMG_Load((dir_ + "/" + rel).c_str());
  if (!s) { logf("visualizer %s: cannot load %s: %s", name_.c_str(), rel.c_str(), IMG_GetError()); return nullptr; }
  SDL_Texture* t = SDL_CreateTextureFromSurface(g.ren(), s);
  SDL_FreeSurface(s);
  if (t) { SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); owned_.push_back(t); }
  return t;
}

void VisPlugin::loadAssets(Gfx& g, Layout& l) {
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
  l.frameTex = tex(g, l.frame);
  if (!l.ledOff.empty()) {
    l.ledOffTex = tex(g, l.ledOff);
    if (l.ledOffTex) SDL_QueryTexture(l.ledOffTex, nullptr, nullptr, &l.ledOffW, &l.ledOffH);
  }
  for (auto& b : l.buttons) b.tex = tex(g, b.image);
  if (!l.anim.empty() && !anims_.count(l.anim)) {  // the animation is decoded once: one texture per frame
    Anim& a = anims_[l.anim];
    if (IMG_Animation* an = IMG_LoadAnimation((dir_ + "/" + l.anim).c_str())) {
      a.w = an->w;
      a.h = an->h;
      a.total = 0;
      for (int i = 0; i < an->count; i++) {
        SDL_Texture* t = SDL_CreateTextureFromSurface(g.ren(), an->frames[i]);
        if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        a.frames.push_back(t);
        a.delays.push_back(std::max(20, an->delays[i]));
        a.total += a.delays.back();
      }
      a.total = std::max(1, a.total);
      IMG_FreeAnimation(an);
    } else {
      logf("visualizer %s: cannot load %s: %s", name_.c_str(), l.anim.c_str(), IMG_GetError());
    }
  }
}

// One line of the label. slot 0 = first line, 1 = second; each line is shrunk to fit its half of the label.
// Colour of meter segment k of n (k = 0 lights first). Pastel: soft blue -> violet -> pink, as the spectrum's Pastel colours.
SDL_Color VisPlugin::segColor(const SDL_Color& c, int k, int n) const {
  if (!pastel_) return c;
  const float hue = 205.f + 105.f * (n > 1 ? (float)k / (float)(n - 1) : 0.f), sat = 0.62f, v = 1.f;
  const float cc = v * sat, hh = hue / 60.f, x = cc * (1.f - std::fabs(std::fmod(hh, 2.f) - 1.f)), m = v - cc;
  float r = 0, g = 0, b = 0;
  if (hh < 1) { r = cc; g = x; } else if (hh < 2) { r = x; g = cc; } else if (hh < 3) { g = cc; b = x; }
  else if (hh < 4) { g = x; b = cc; } else if (hh < 5) { r = x; b = cc; } else { r = cc; b = x; }
  return SDL_Color{(Uint8)((r + m) * 255), (Uint8)((g + m) * 255), (Uint8)((b + m) * 255), 255};
}

void VisPlugin::setType(const std::string& name) {
  typeSel_ = 0;
  for (size_t i = 0; i < types_.size(); i++) if (types_[i].name == name) typeSel_ = (int)i;
}

void VisPlugin::setWriting(const std::string& name) {
  writingSel_ = 0;
  for (size_t i = 0; i < writing_.size(); i++) if (writing_[i].name == name) writingSel_ = (int)i;
}

void VisPlugin::drawLine(Gfx& g, const Layout& l, const SDL_Rect& r, const std::string& text, float scale, int ox, int oy, int slot) {
  const std::string& fontFile = writing_.empty() ? l.labelFont : writing_[(size_t)writingSel_].font;
  const float fscale = writing_.empty() ? 1.f : writing_[(size_t)writingSel_].scale;
  const float opacity = writing_.empty() ? 1.f : writing_[(size_t)writingSel_].opacity;  // fonts differ in how big they look
  if (text.empty() || r.w <= 0 || fontFile.empty()) return;
  const int maxW = (int)(r.w * scale), maxH = (int)(r.h * scale);
  int size = std::max(8, (int)(maxH * (labelLines_ > 1 ? 0.78f : 0.62f) * fscale));
  TTF_Font* f = nullptr;
  for (;;) {  // largest size at which the whole text fits the line
    auto it = fonts_.find({fontFile, size});
    if (it == fonts_.end()) it = fonts_.emplace(std::make_pair(fontFile, size), TTF_OpenFont((dir_ + "/" + fontFile).c_str(), size)).first;
    f = it->second;
    if (!f) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(f, text.c_str(), &tw, &th);
    if (tw <= maxW || size <= 8) break;
    size = std::max(8, std::min(size - 1, (int)(size * (float)maxW / tw)));
  }
  // The handwriting font has no CJK glyphs: such text falls back to the UI font in the same colour.
  bool all = true;
  for (size_t i = 0; i < text.size();) if (!TTF_GlyphIsProvided32(f, nextCp(text, i))) { all = false; break; }
  const int lx = ox + (int)(r.x * scale), ly = oy + (int)(r.y * scale);
  if (!all) {
    auto mix = [&](Uint8 c, Uint8 paper) { return (uint8_t)(c * opacity + paper * (1.f - opacity)); };  // fade towards the paper
    g.textCenter(g.fit(text, Font::List, maxW), lx + maxW / 2, ly + maxH / 2 - g.fontH(Font::List) / 2, Font::List,
                 Col{mix(l.labelCol.r, 248), mix(l.labelCol.g, 246), mix(l.labelCol.b, 240)});
    return;
  }
  Lab& lab = lab_[slot];
  if (lab.text != text || lab.size != size || lab.font != fontFile || !lab.t) {
    if (lab.t) SDL_DestroyTexture(lab.t);
    lab.t = nullptr;
    if (SDL_Surface* sf = TTF_RenderUTF8_Blended(f, text.c_str(), l.labelCol)) {
      lab.t = SDL_CreateTextureFromSurface(g.ren(), sf);
      lab.w = sf->w;
      lab.h = sf->h;
      SDL_FreeSurface(sf);
    }
    lab.text = text;
    lab.size = size;
    lab.font = fontFile;
  }
  if (!lab.t) return;
  SDL_SetTextureAlphaMod(lab.t, (Uint8)(255 * opacity + 0.5f));
  SDL_Rect dst{lx + (maxW - lab.w) / 2, ly + (maxH - lab.h) / 2, lab.w, lab.h};
  SDL_RenderCopy(g.ren(), lab.t, nullptr, &dst);
}

namespace {
// Round soft-edged texture: colour (r,g,b), alpha = a * falloff(distance from the centre).
SDL_Texture* radial(SDL_Renderer* ren, Uint8 r, Uint8 gr, Uint8 b, float solid, float power, SDL_BlendMode mode) {
  const int N = 96;
  SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
  if (!s) return nullptr;
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      float d = std::sqrt((x + .5f - N / 2.f) * (x + .5f - N / 2.f) + (y + .5f - N / 2.f) * (y + .5f - N / 2.f)) / (N / 2.f);
      float a = d >= 1.f ? 0.f : d <= solid ? 1.f : std::pow(1.f - (d - solid) / (1.f - solid), power);
      Uint8* px = (Uint8*)s->pixels + y * s->pitch + x * 4;
      px[0] = r; px[1] = gr; px[2] = b; px[3] = (Uint8)(a * 255);
    }
  SDL_Texture* t = SDL_CreateTextureFromSurface(ren, s);
  SDL_FreeSurface(s);
  if (t) SDL_SetTextureBlendMode(t, mode);
  return t;
}
}  // namespace

// The LED is part of the frame image. Off: nothing is drawn. On: a soft red glow that pulses slightly.
void VisPlugin::drawLed(Gfx& g, const Layout& l, float sc, int ox, int oy, bool on, int64_t now) {
  if (l.ledR <= 0) return;
  if (!on) {  // off: the dull-lens image over the lit LED of the frame
    if (!l.ledOffTex) return;
    const float k = sc * l.ledR / 13.f;
    const int w = (int)(l.ledOffW * k + 0.5f), h = (int)(l.ledOffH * k + 0.5f);
    SDL_Rect d{ox + (int)(l.ledX * sc) - w / 2, oy + (int)(l.ledY * sc) - h / 2, w, h};
    SDL_RenderCopy(g.ren(), l.ledOffTex, nullptr, &d);
    return;
  }
  if (!ledGlow_) ledGlow_ = radial(g.ren(), 255, 40, 40, 0.f, 2.2f, SDL_BLENDMODE_ADD);
  if (!ledGlow_) return;
  const int cx = ox + (int)(l.ledX * sc), cy = oy + (int)(l.ledY * sc);
  const float pulse = 0.5f + 0.5f * std::sin((float)(now % 1800) / 1800.f * 6.2832f);
  const int r = (int)(l.ledR * (2.6f + 0.5f * pulse) * sc);
  SDL_SetTextureAlphaMod(ledGlow_, (Uint8)(150 + 60 * pulse));
  SDL_Rect d{cx - r, cy - r, 2 * r, 2 * r};
  SDL_RenderCopy(g.ren(), ledGlow_, nullptr, &d);
  const int r2 = (int)(l.ledR * 1.15f * sc);  // brighter core over the lens
  SDL_SetTextureAlphaMod(ledGlow_, (Uint8)(110 + 60 * pulse));
  SDL_Rect c{cx - r2, cy - r2, 2 * r2, 2 * r2};
  SDL_RenderCopy(g.ren(), ledGlow_, nullptr, &c);
}

void VisPlugin::ensureGlow(SDL_Renderer* ren) {
  if (meterGlow_) return;
  const int N = 64, in = 20;  // soft square glow: alpha falls off with the distance from the inner box
  SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
  if (!sf) return;
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      float dx = std::max(0, std::max(in - x, x - (N - 1 - in))), dy = std::max(0, std::max(in - y, y - (N - 1 - in)));
      float d = std::sqrt(dx * dx + dy * dy) / (float)(N / 2 - in);
      float a = d >= 1.f ? 0.f : (1.f - d) * (1.f - d);
      Uint8* px = (Uint8*)sf->pixels + y * sf->pitch + x * 4;
      px[0] = px[1] = px[2] = 255;
      px[3] = (Uint8)(a * 255);
    }
  meterGlow_ = SDL_CreateTextureFromSurface(ren, sf);
  SDL_FreeSurface(sf);
  if (meterGlow_) SDL_SetTextureBlendMode(meterGlow_, SDL_BLENDMODE_ADD);
}

// Smoothed level of a channel: rises at once and falls back slowly (about 0.7 s for the full scale).
void VisPlugin::stepLevels(int left, int right, int64_t now) {
  const float dt = lvlAt_ ? std::min<int64_t>(200, now - lvlAt_) / 1000.f : 0.f;
  lvlAt_ = now;
  const float target[2] = {left / 255.f, right / 255.f};
  for (int ch = 0; ch < 2; ch++) lvl_[ch] = target[ch] > lvl_[ch] ? target[ch] : std::max(target[ch], lvl_[ch] - dt * 1.5f);
}

// One lit or unlit meter segment, scale sc relative to the design size.
void VisPlugin::drawCell(Gfx& g, R r, SDL_Color c, bool on, const Meter& m, float sc, int unlitAlpha) {
  const int rad = std::max(1, (int)(3 * sc));
  if (on) {
    if (m.glow && meterGlow_) {  // halo: the glow texture stretched around the segment, added to what is behind
      const int pad = std::max(2, (int)(20 * sc));
      SDL_Rect h{r.x - pad, r.y - pad, r.w + 2 * pad, r.h + 2 * pad};
      SDL_SetTextureColorMod(meterGlow_, c.r, c.g, c.b);
      SDL_SetTextureAlphaMod(meterGlow_, 150);
      SDL_RenderCopy(g.ren(), meterGlow_, nullptr, &h);
    }
    g.rrect(r, rad, Col{c.r, c.g, c.b});
    // slightly brighter lower rim, as in the picture
    g.rrect({r.x + 1, r.y + r.h - std::max(2, r.h / 8), r.w - 2, std::max(2, r.h / 8)}, rad,
            Col{(uint8_t)std::min(255, c.r + 25), (uint8_t)std::min(255, c.g + 25), (uint8_t)std::min(255, c.b + 25), 150});
  } else {  // glassy dark segment: faint tint of its colour, lighter top edge
    g.rrect(r, rad, Col{(uint8_t)(c.r * m.unlit + 20), (uint8_t)(c.g * m.unlit + 13), (uint8_t)(c.b * m.unlit + 12), (uint8_t)unlitAlpha});
    g.fill({r.x + rad, r.y, r.w - 2 * rad, std::max(1, (int)sc)}, Col{110, 100, 96, (uint8_t)(150 * unlitAlpha / 255)});
  }
}

// Segments over the frame's meter panel. A channel lights from its anchor (bottom or left) with its level.
void VisPlugin::drawMeter(Gfx& g, const Layout& l, float sc, int ox, int oy, int left, int right, int64_t now) {
  const Meter& m = l.meter;
  const int n = (int)m.lit.size();
  if (n == 0 || m.cells.empty()) return;
  ensureGlow(g.ren());
  if (m.bg.w > 0)  // dark glass behind the segments
    g.rrect({ox + (int)(m.bg.x * sc), oy + (int)(m.bg.y * sc), (int)(m.bg.w * sc), (int)(m.bg.h * sc)}, std::max(2, (int)(10 * sc)),
            Col{m.bgCol.r, m.bgCol.g, m.bgCol.b});
  stepLevels(left, right, now);
  for (int ch = 0; ch < 2 && ch < (int)m.cells.size(); ch++) {
    const int lit = (int)(lvl_[ch] * n + 0.5f);
    for (int k = 0; k < n && k < (int)m.cells[(size_t)ch].size(); k++) {  // k = 0 lights first
      const SDL_Rect& cell = m.cells[(size_t)ch][(size_t)k];
      drawCell(g, {ox + (int)(cell.x * sc), oy + (int)(cell.y * sc), (int)(cell.w * sc + 0.5f), (int)(cell.h * sc + 0.5f)},
               segColor(m.lit[(size_t)k], k, n), k < lit, m, sc);
    }
  }
}

// The horizontal meter on its own, stretched to fill `box` (used for the small visualizer on the main view).
// false = this plugin has no meter.
bool VisPlugin::drawBar(Gfx& g, R box, int left, int right, int64_t now) {
  const Layout* l = sq_.valid && !sq_.meter.lit.empty() ? &sq_ : wide_.valid && !wide_.meter.lit.empty() ? &wide_ : !std_.meter.lit.empty() ? &std_ : nullptr;
  if (!l || box.w <= 0 || box.h <= 0) return false;
  const Meter& m = l->meter;
  const int n = (int)m.lit.size();
  ensureGlow(g.ren());
  const float sc = std::max(0.3f, box.h / 115.f);  // the full meter's glass is 115 design pixels high
  g.clip(box);
  stepLevels(left, right, now);  // no backing: the segments sit straight on the screen
  const int pad = std::max(2, box.h / 10), gap = std::max(2, box.h / 12);
  const int rowH = (box.h - 2 * pad - gap) / 2;
  const float pitch = (float)(box.w - 2 * pad) / n;
  for (int ch = 0; ch < 2; ch++) {
    const int lit = (int)(lvl_[ch] * n + 0.5f);
    for (int k = 0; k < n; k++)
      drawCell(g, {box.x + pad + (int)(k * pitch), box.y + pad + ch * (rowH + gap), std::max(2, (int)(pitch * 0.82f)), rowH},
               segColor(m.lit[(size_t)k], k, n), k < lit, m, sc, 64);  // unlit segments are 75% transparent here
  }
  g.unclip();
  return true;
}

void VisPlugin::draw(Gfx& g, R box, const std::string& label, float spin, bool ledOn, int left, int right, int focus, int64_t now) {
  const bool isWide = wide_.valid && box.w >= box.h * 3 / 2;                          // about 16:9 or wider
  const bool isSq = sq_.valid && box.w * 10 <= box.h * 11 && box.h * 10 <= box.w * 11;  // about 1:1
  const int li = isWide ? 1 : isSq ? 2 : 0;
  sel_ = li;
  Layout& l = li == 1 ? wide_ : li == 2 ? sq_ : std_;
  if (!loaded_[li]) { loaded_[li] = true; loadAssets(g, l); }
  const float sc = std::min((float)box.w / l.dw, (float)box.h / l.dh);
  const int ox = box.x + (int)((box.w - l.dw * sc) / 2), oy = box.y + (int)((box.h - l.dh * sc) / 2);
  auto place = [&](const SDL_Rect& r) { return SDL_Rect{ox + (int)(r.x * sc), oy + (int)(r.y * sc), (int)(r.w * sc + 0.5f), (int)(r.h * sc + 0.5f)}; };

  // animation clock: forward at `spin` x, still at 0, backward when negative
  if (lastNow_ > 0) animF_ += (double)std::min<int64_t>(200, now - lastNow_) * spin;
  lastNow_ = now;

  SDL_Rect labelOverride{};
  bool haveLabelOverride = false;
  // 1. animation, scaled to cover its rectangle and clipped to it
  auto an = anims_.find(l.anim);
  if (an != anims_.end() && !an->second.frames.empty() && l.animRect.w > 0) {
    const Anim& a = an->second;
    int t = (int)std::fmod(std::fmod(animF_, a.total) + a.total, a.total), fi = 0;
    while (fi + 1 < (int)a.frames.size() && t >= a.delays[(size_t)fi]) t -= a.delays[(size_t)fi++];
    SDL_Rect clip = place(l.animRect);
    const float cs = std::max((float)clip.w / a.w, (float)clip.h / a.h) * l.animZoom;
    SDL_Rect dst{clip.x + (clip.w - (int)(a.w * cs)) / 2 + (int)(l.animDx * sc), clip.y + (clip.h - (int)(a.h * cs)) / 2 + (int)(l.animDy * sc),
                 (int)(a.w * cs + 0.5f), (int)(a.h * cs + 0.5f)};
    SDL_RenderSetClipRect(g.ren(), &clip);
    if (a.frames[(size_t)fi]) SDL_RenderCopy(g.ren(), a.frames[(size_t)fi], nullptr, &dst);
    if (!types_.empty() && !types_[(size_t)typeSel_].overlay.empty()) {  // the chosen cassette type's picture over the animation
      const std::string& ov = types_[(size_t)typeSel_].overlay;
      auto it = overlays_.find(ov);
      if (it == overlays_.end()) it = overlays_.emplace(ov, tex(g, ov)).first;
      if (it->second) SDL_RenderCopy(g.ren(), it->second, nullptr, &dst);
    }
    SDL_RenderSetClipRect(g.ren(), nullptr);
    if (!types_.empty() && types_[(size_t)typeSel_].hasLabel) {  // label rectangle given in the animation's own pixels
      const SDL_Rect& lg = types_[(size_t)typeSel_].labelGif;
      labelOverride = SDL_Rect{(int)((dst.x + lg.x * cs - ox) / sc + 0.5f), (int)((dst.y + lg.y * cs - oy) / sc + 0.5f),
                               (int)(lg.w * cs / sc + 0.5f), (int)(lg.h * cs / sc + 0.5f)};
      haveLabelOverride = true;
    }
  }
  // 2. frame (its window is transparent)
  if (l.frameTex) {
    SDL_Rect dst{ox, oy, (int)(l.dw * sc + 0.5f), (int)(l.dh * sc + 0.5f)};
    SDL_RenderCopy(g.ren(), l.frameTex, nullptr, &dst);
  }
  // 3. level meter and LED
  drawMeter(g, l, sc, ox, oy, left, right, now);
  drawLed(g, l, sc, ox, oy, ledOn, now);
  // 4. label: two lines (first line = artist, second = playlist or folder), each shrunk to fit its half
  {
    std::string l1 = label, l2;
    size_t nl = label.find('\n');
    if (nl != std::string::npos) { l1 = label.substr(0, nl); l2 = label.substr(nl + 1); }
    labelLines_ = l2.empty() ? 1 : 2;
    const SDL_Rect lr = haveLabelOverride ? labelOverride : l.labelRect;
    if (l2.empty()) {
      drawLine(g, l, lr, l1, sc, ox, oy, 0);
    } else {
      SDL_Rect a = lr, b = lr;
      a.h = b.h = lr.h / 2;
      b.y += a.h;
      drawLine(g, l, a, l1, sc, ox, oy, 0);
      drawLine(g, l, b, l2, sc, ox, oy, 1);
    }
  }
  // 5. focused button highlight (stretched to the button's rectangle)
  if (focus >= 0 && focus < (int)l.buttons.size() && l.buttons[(size_t)focus].tex) {
    const Button& b = l.buttons[(size_t)focus];
    SDL_Rect dst = place(b.rect);
    SDL_RenderCopy(g.ren(), b.tex, nullptr, &dst);
  }
}

}  // namespace dav
