#include "ui/gfx.h"

#include <SDL_image.h>
#include <sys/stat.h>

#include <cmath>
#include <tuple>

#include "common/i18n.h"
#include "common/util.h"

namespace dav {

static SDL_Color sc(Col c) { return {c.r, c.g, c.b, c.a}; }
static uint32_t pack(Col c) { return (uint32_t)c.r << 24 | (uint32_t)c.g << 16 | (uint32_t)c.b << 8 | c.a; }

bool Gfx::init(SDL_Renderer* r, int w, int h, const std::string& assetDir) {
  r_ = r;
  W = w;
  H = h;
  assets_ = assetDir;
  s = (float)h / 1086.f;
  dw = (int)std::round((float)w / s);
  if (dw > 1448 && (float)w / h < 1.4f) s = (float)w / 1448.f;  // 4:3-ish: fit width exactly
  if ((float)w / h < 1.1f) {  // square screens: design width 1086
    s = (float)w / 1086.f;
  }
  dw = (int)std::round((float)w / s);
  theme::setAspect(dw < 1200 ? "square" : dw > 1700 ? "wide" : "standard");
  if (TTF_WasInit() == 0 && TTF_Init() != 0) return false;
  SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
  return font(Font::Body) && font(Font::Pixel);
}

Gfx::~Gfx() {
  for (auto& c : cache_) SDL_DestroyTexture(c.second.t);
  for (auto& i : imgs_) if (i.second.t) SDL_DestroyTexture(i.second.t);
  for (auto& f : fonts_) TTF_CloseFont(f.second);
  TTF_Quit();
}

// face + design pixel size per role
static void fontSpec(Font f, const char*& file, float& size, bool& bold) {
  bold = false;
  switch (f) {
    case Font::Title: file = "PixelOperator-Bold.ttf"; size = 104; break;
    case Font::Pixel: file = "PixelOperator.ttf"; size = 76; break;
    case Font::PixelSmall: file = "PixelOperator.ttf"; size = 62; break;
    case Font::Time: file = "PixelOperator-Bold.ttf"; size = 66; break;
    case Font::Clock: file = "PixelOperator-Bold.ttf"; size = 66; break;  // Now Playing elapsed / total time
    case Font::Body: file = "MPLUSRounded1c-Medium.ttf"; size = 40; break;
    case Font::List: file = "MPLUSRounded1c-Medium.ttf"; size = 36; break;
    case Font::BodyBold: file = "MPLUSRounded1c-Bold.ttf"; size = 38; break;
    case Font::Small: file = "MPLUSRounded1c-Medium.ttf"; size = 30; break;
    case Font::Batt: file = "MPLUSRounded1c-Medium.ttf"; size = 30; break;         // 75% of Body
    case Font::BattSmall: file = "MPLUSRounded1c-Medium.ttf"; size = 22.5f; break;  // 75% of Small
  }
}

TTF_Font* Gfx::font(Font f) { return face(f, 0); }

static bool boldRole(Font f) { return f == Font::Title || f == Font::Time || f == Font::BodyBold; }

void Gfx::setFontSets(const std::vector<FontSet>& sets) {
  for (auto& c : cache_) SDL_DestroyTexture(c.second.t);
  cache_.clear();
  for (auto& f : fonts_) TTF_CloseFont(f.second);
  fonts_.clear();
  pick_.clear();
  for (auto& i : imgs_) if (i.second.t) SDL_DestroyTexture(i.second.t);
  imgs_.clear();
  sets_ = sets.empty() ? std::vector<FontSet>{FontSet{}} : sets;
  fs_ = 0;
}

TTF_Font* Gfx::face(Font f, int idx) {
  const int key = ((fs_ * kFontRoles) + (int)f) * 8 + idx;
  auto it = fonts_.find(key);
  if (it != fonts_.end()) return it->second;
  const char* file = "PixelOperator.ttf";
  float size = 40;
  bool bold = false;
  fontSpec(f, file, size, bold);
  std::string name = file;
  if (idx == 1) name = boldRole(f) ? "MPLUSRounded1c-Bold.ttf" : "MPLUSRounded1c-Medium.ttf";
  else if (idx == 2) name = "NotoSansKR-subset.otf";
  else if (idx == 3) name = "NotoSansSC-subset.otf";
  else if (idx == 4) name = "NotoSansTC-subset.otf";
  const FontRole& ov = sets_[(size_t)fs_].r[(size_t)f];
  const bool themed = idx == 0 && !ov.path.empty();
  if (idx == 0 && ov.size > 0) size = ov.size;
  TTF_Font* t = nullptr;
  if (themed) t = TTF_OpenFont(ov.path.c_str(), std::max(8, px(size)));  // falls back to the built-in face if it will not open
  if (!t) t = TTF_OpenFont((assets_ + "/fonts/" + name).c_str(), std::max(8, px(size)));
  if (t) {
    if (!themed && (bold || (idx >= 2 && boldRole(f)))) TTF_SetFontStyle(t, TTF_STYLE_BOLD);
    TTF_SetFontHinting(t, TTF_HINTING_LIGHT);
  }
  fonts_[key] = t;
  return t;
}

// Decode UTF-8 into code points (invalid bytes become U+FFFD).
static std::vector<uint32_t> codepoints(const std::string& s) {
  std::vector<uint32_t> v;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i];
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    uint32_t cp = n == 1 ? (c < 0x80 ? c : 0xFFFD) : c & (0xFF >> (n + 1));
    for (int k = 1; k < n; k++) cp = i + (size_t)k < s.size() ? (cp << 6) | ((unsigned char)s[i + (size_t)k] & 0x3F) : cp;
    v.push_back(cp);
    i += (size_t)n;
  }
  return v;
}

// SDL_ttf draws a string with one face only, so choose the first face (primary, M PLUS,
// then Korean / Simplified / Traditional Noto subsets) that has every glyph of the text.
TTF_Font* Gfx::pick(const std::string& t, Font f) {
  bool ascii = true;
  for (unsigned char c : t)
    if (c >= 0x80) { ascii = false; break; }
  if (ascii) return font(f);
  auto key = std::make_pair((int)f + fs_ * kFontRoles, t);
  auto it = pick_.find(key);
  if (it != pick_.end()) return face(f, it->second);
  std::vector<uint32_t> cps = codepoints(t);
  bool hangul = false, kana = false, han = false;
  for (uint32_t c : cps) {
    if ((c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) || (c >= 0xAC00 && c <= 0xD7AF)) hangul = true;
    else if (c >= 0x3040 && c <= 0x30FF) kana = true;
    else if ((c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF)) han = true;
  }
  std::vector<int> order = {0, 1, 2, 3, 4};
  const std::string lang = i18n::current();
  if (hangul && !kana) order = {2, 0, 1, 3, 4};
  else if (han && !kana && lang == "zh-CN") order = {3, 4, 2, 0, 1};
  else if (han && !kana && lang == "zh-TW") order = {4, 3, 2, 0, 1};
  else if (han && !kana && lang == "ko") order = {2, 3, 4, 0, 1};
  int best = 0, bestMiss = 1 << 30;
  for (int idx : order) {
    TTF_Font* ft = face(f, idx);
    if (!ft) continue;
    int miss = 0;
    for (uint32_t c : cps)
      if (c > 32 && c <= 0xFFFF && !TTF_GlyphIsProvided(ft, (Uint16)c)) miss++;
    if (miss < bestMiss) { bestMiss = miss; best = idx; }
    if (!miss) break;
  }
  if (pick_.size() > 3000) pick_.clear();
  pick_[key] = best;
  return face(f, best);
}

Gfx::Tex& Gfx::cached(const std::string& t, Font f, Col c) {
  Key k{t, (int)f + fs_ * kFontRoles, pack(c)};
  auto it = cache_.find(k);
  if (it != cache_.end()) return it->second;
  if (cache_.size() > 400) {
    for (auto& e : cache_) SDL_DestroyTexture(e.second.t);
    cache_.clear();
  }
  Tex tex{nullptr, 0, 0};
  TTF_Font* ft = pick(t, f);
  if (ft && !t.empty()) {
    SDL_Surface* sf = TTF_RenderUTF8_Blended(ft, t.c_str(), sc(c));
    if (sf) {
      tex.t = SDL_CreateTextureFromSurface(r_, sf);
      tex.w = sf->w;
      tex.h = sf->h;
      SDL_FreeSurface(sf);
    }
  }
  return cache_[k] = tex;
}

int Gfx::textMarquee(const std::string& t0, int x, int y, Font f, Col c, int maxW, int64_t sinceMs) {
  const std::string t = i18n::tr(t0);
  int tw = textW(t, f);
  if (tw <= maxW) return text(t, x, y, f, c);
  const int over = tw - maxW, speed = std::max(1, px(60));
  const int64_t pause = 1500, scrollMs = (int64_t)over * 1000 / speed;
  int64_t ph = (nowMs() - sinceMs) % (pause + scrollMs + pause);
  int off = ph < pause ? 0 : ph < pause + scrollMs ? (int)((ph - pause) * speed / 1000) : over;
  clip({x, y - 2, maxW, fontH(f) + 4});
  text(t, x - off, y, f, c);
  unclip();
  return maxW;
}

int Gfx::textW(const std::string& t0, Font f) {
  int w = 0, h = 0;
  const std::string t = i18n::tr(t0);
  if (TTF_Font* ft = pick(t, f)) TTF_SizeUTF8(ft, t.c_str(), &w, &h);
  return w;
}
int Gfx::fontH(Font f) { return font(f) ? TTF_FontHeight(font(f)) : 10; }

int Gfx::text(const std::string& t0, int x, int y, Font f, Col c) {
  Tex& tx = cached(i18n::tr(t0), f, c);
  if (!tx.t) return 0;
  SDL_Rect d{x, y, tx.w, tx.h};
  SDL_RenderCopy(r_, tx.t, nullptr, &d);
  return tx.w;
}
int Gfx::textRight(const std::string& t, int xr, int y, Font f, Col c) { return text(t, xr - textW(t, f), y, f, c); }
int Gfx::textCenter(const std::string& t, int xc, int y, Font f, Col c) { return text(t, xc - textW(t, f) / 2, y, f, c); }

std::string Gfx::fit(const std::string& t0, Font f, int maxW) {
  const std::string t = i18n::tr(t0);
  if (textW(t, f) <= maxW) return t;
  std::string s = t;
  while (!s.empty()) {
    // drop one UTF-8 code point
    size_t i = s.size() - 1;
    while (i > 0 && (s[i] & 0xC0) == 0x80) i--;
    s.erase(i);
    if (textW(s + "...", f) <= maxW) return s + "...";
  }
  return "";
}

void Gfx::fill(R r, Col c) {
  SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
  SDL_Rect q{r.x, r.y, r.w, r.h};
  SDL_RenderFillRect(r_, &q);
}

void Gfx::vgrad(R r, Col top, Col bot) {
  std::vector<SDL_Vertex> v(4);
  auto mk = [&](float x, float y, Col c) { return SDL_Vertex{{x, y}, {c.r, c.g, c.b, c.a}, {0, 0}}; };
  v[0] = mk((float)r.x, (float)r.y, top);
  v[1] = mk((float)(r.x + r.w), (float)r.y, top);
  v[2] = mk((float)(r.x + r.w), (float)(r.y + r.h), bot);
  v[3] = mk((float)r.x, (float)(r.y + r.h), bot);
  int idx[6] = {0, 1, 2, 0, 2, 3};
  SDL_RenderGeometry(r_, nullptr, v.data(), 4, idx, 6);
}

void Gfx::poly(const std::vector<SDL_FPoint>& pts, Col c) {
  if (pts.size() < 3) return;
  std::vector<SDL_Vertex> v;
  for (auto& p : pts) v.push_back({p, {c.r, c.g, c.b, c.a}, {0, 0}});
  std::vector<int> idx;
  for (size_t i = 1; i + 1 < pts.size(); i++) {
    idx.push_back(0);
    idx.push_back((int)i);
    idx.push_back((int)i + 1);
  }
  SDL_RenderGeometry(r_, nullptr, v.data(), (int)v.size(), idx.data(), (int)idx.size());
}

static std::vector<SDL_FPoint> rrectPts(R r, int rad) {
  rad = std::max(0, std::min(rad, std::min(r.w, r.h) / 2));
  std::vector<SDL_FPoint> p;
  const int seg = 8;
  struct C { float cx, cy, a0; } cs[4] = {{(float)(r.x + r.w - rad), (float)(r.y + rad), -(float)M_PI / 2},
                                          {(float)(r.x + r.w - rad), (float)(r.y + r.h - rad), 0},
                                          {(float)(r.x + rad), (float)(r.y + r.h - rad), (float)M_PI / 2},
                                          {(float)(r.x + rad), (float)(r.y + rad), (float)M_PI}};
  for (auto& c : cs)
    for (int i = 0; i <= seg; i++) {
      float a = c.a0 + (float)M_PI / 2 * i / seg;
      p.push_back({c.cx + std::cos(a) * rad, c.cy + std::sin(a) * rad});
    }
  return p;
}

void Gfx::rrect(R r, int rad, Col c) { poly(rrectPts(r, rad), c); }

void Gfx::rrectBorder(R r, int rad, int bw, Col border, Col fillc) {
  rrect(r, rad, border);
  rrect(r.inset(bw), std::max(0, rad - bw), fillc);
}

void Gfx::line(float x1, float y1, float x2, float y2, float thick, Col c) {
  float dx = x2 - x1, dy = y2 - y1, len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.001f) return;
  float nx = -dy / len * thick / 2, ny = dx / len * thick / 2;
  poly({{x1 + nx, y1 + ny}, {x2 + nx, y2 + ny}, {x2 - nx, y2 - ny}, {x1 - nx, y1 - ny}}, c);
}

void Gfx::disc(float cx, float cy, float rad, Col c) {
  std::vector<SDL_FPoint> p;
  for (int i = 0; i < 28; i++) {
    float a = 2 * (float)M_PI * i / 28;
    p.push_back({cx + std::cos(a) * rad, cy + std::sin(a) * rad});
  }
  poly(p, c);
}

void Gfx::arc(float cx, float cy, float rad, float a0, float a1, float thick, Col c) {
  const int seg = 20;
  for (int i = 0; i < seg; i++) {
    float t0 = a0 + (a1 - a0) * i / seg, t1 = a0 + (a1 - a0) * (i + 1) / seg;
    line(cx + std::cos(t0) * rad, cy + std::sin(t0) * rad, cx + std::cos(t1) * rad, cy + std::sin(t1) * rad, thick, c);
  }
}

void Gfx::ring(float cx, float cy, float rad, float thick, Col c) { arc(cx, cy, rad, 0, 2 * (float)M_PI, thick, c); }

const Gfx::Img* Gfx::img(const std::string& key) {
  const std::string path = theme::image(key);
  if (path.empty()) return nullptr;
  auto it = imgs_.find(path);
  if (it == imgs_.end()) {
    Img im;
    struct stat st;
    if (stat(path.c_str(), &st) == 0 && st.st_size <= 8 * 1024 * 1024) {
      static bool init = false;
      if (!init) { IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG); init = true; }
      if (SDL_Surface* sf = IMG_Load(path.c_str())) {
        if (sf->w <= 2560 && sf->h <= 2560) {
          im.t = SDL_CreateTextureFromSurface(r_, sf);
          im.w = sf->w;
          im.h = sf->h;
          if (im.t) SDL_SetTextureScaleMode(im.t, SDL_ScaleModeLinear);
        } else logf("theme image %s is larger than 2560 px, ignored", path.c_str());
        SDL_FreeSurface(sf);
      } else logf("theme image %s: %s", path.c_str(), IMG_GetError());
    } else logf("theme image %s missing or over 8 MB, ignored", path.c_str());
    if (imgs_.size() > 64) { for (auto& i : imgs_) if (i.second.t) SDL_DestroyTexture(i.second.t); imgs_.clear(); }
    it = imgs_.emplace(path, im).first;
  }
  return it->second.t ? &it->second : nullptr;
}

R Gfx::lay(const std::string& view, const std::string& key, R def) {
  theme::LRect t;
  const char* asp = dw < 1200 ? "square" : dw > 1700 ? "wide" : "standard";
  // while On-Screen Help is hidden a theme may give "<key>_nohelp" instead
  if (!(xtra > 0 && theme::layout(view, key + "_nohelp", asp, t)) && !theme::layout(view, key, asp, t)) return def;
  if (t.hidden) return R{0, 0, 0, 0};
  R r = rect(t.x, t.y, t.w, t.h);
  r.x = std::max(0, std::min(r.x, W - 1));
  r.y = std::max(0, std::min(r.y, H - 1));
  r.w = std::max(1, std::min(r.w, W - r.x));
  r.h = std::max(1, std::min(r.h, H - r.y));
  return r;
}

bool Gfx::themeImage(const std::string& key) { return img(key) != nullptr; }

bool Gfx::drawBackground() {
  const Img* im = xtra > 0 ? img("background_nohelp") : nullptr;  // optional picture for hidden On-Screen Help
  if (!im) im = img("background");
  if (!im) return false;
  if (theme::image("background_fit") == "stretch") {
    SDL_Rect dst{0, 0, W, H};
    SDL_RenderCopy(r_, im->t, nullptr, &dst);
    return true;
  }
  float sc = std::max((float)W / im->w, (float)H / im->h);
  int sw = std::min(im->w, (int)std::ceil(W / sc)), sh = std::min(im->h, (int)std::ceil(H / sc));
  SDL_Rect src{(im->w - sw) / 2, (im->h - sh) / 2, sw, sh}, dst{0, 0, W, H};
  SDL_RenderCopy(r_, im->t, &src, &dst);
  return true;
}

bool Gfx::drawStretched(const std::string& key, R d) {
  const Img* im = img(key);
  if (!im) return false;
  SDL_Rect dst{d.x, d.y, d.w, d.h};
  SDL_RenderCopy(r_, im->t, nullptr, &dst);
  return true;
}

bool Gfx::drawContained(const std::string& key, R d) {
  const Img* im = img(key);
  if (!im) return false;
  float sc = std::min((float)d.w / im->w, (float)d.h / im->h);
  int w = std::max(1, (int)(im->w * sc)), h = std::max(1, (int)(im->h * sc));
  SDL_Rect dst{d.cx() - w / 2, d.cy() - h / 2, w, h};
  SDL_RenderCopy(r_, im->t, nullptr, &dst);
  return true;
}

bool Gfx::drawNine(const std::string& key, R d) {
  const Img* im = img(key);
  if (!im) return false;
  int sl = std::max(0, std::min(theme::imageNum(key + "_slice", 0), std::min(im->w, im->h) / 2 - 1));
  if (sl == 0) return drawStretched(key, d);
  int ds = std::max(1, std::min(px((float)sl), std::min(d.w, d.h) / 2));  // corner size on screen
  const int sx[3] = {0, sl, im->w - sl}, sw[3] = {sl, im->w - 2 * sl, sl};
  const int sy[3] = {0, sl, im->h - sl}, sh[3] = {sl, im->h - 2 * sl, sl};
  const int dx[3] = {d.x, d.x + ds, d.x + d.w - ds}, dw[3] = {ds, d.w - 2 * ds, ds};
  const int dy[3] = {d.y, d.y + ds, d.y + d.h - ds}, dh[3] = {ds, d.h - 2 * ds, ds};
  for (int j = 0; j < 3; j++)
    for (int i = 0; i < 3; i++) {
      if (sw[i] <= 0 || sh[j] <= 0 || dw[i] <= 0 || dh[j] <= 0) continue;
      SDL_Rect s{sx[i], sy[j], sw[i], sh[j]}, t{dx[i], dy[j], dw[i], dh[j]};
      SDL_RenderCopy(r_, im->t, &s, &t);
    }
  return true;
}

SDL_Texture* Gfx::textureFromRgba(const uint8_t* rgba, int w, int h) {
  SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormatFrom((void*)rgba, w, h, 32, w * 4, SDL_PIXELFORMAT_ABGR8888);
  if (!sf) return nullptr;
  SDL_Texture* t = SDL_CreateTextureFromSurface(r_, sf);
  SDL_FreeSurface(sf);
  if (t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
  return t;
}

}  // namespace dav
