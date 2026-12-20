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
  for (auto* t : frames_) if (t) SDL_DestroyTexture(t);
  for (auto* t : owned_) if (t) SDL_DestroyTexture(t);
  if (ledGlow_) SDL_DestroyTexture(ledGlow_);
  if (ledOff_) SDL_DestroyTexture(ledOff_);
  for (auto& l : lab_) if (l.t) SDL_DestroyTexture(l.t);
  for (auto& kv : fonts_) if (kv.second) TTF_CloseFont(kv.second);
}

bool VisPlugin::open(const std::string& dir) {
  Ini ini;
  if (!ini.load(dir + "/visualizer.ini")) return false;
  dir_ = dir;
  name_ = ini.get("name");
  if (name_.empty()) return false;
  dw_ = std::max(1, ini.getInt("design_w", 1024));
  dh_ = std::max(1, ini.getInt("design_h", 768));
  frame_ = ini.get("frame");
  anim_ = ini.get("anim");
  labelFont_ = ini.get("label_font");
  parseRect(ini.get("anim_rect"), animRect_);
  animZoom_ = std::max(1.f, (float)atof(ini.get("anim_zoom", "1").c_str()));  // 1 = just covers anim_rect
  animDy_ = ini.getInt("anim_dy", 0);                                         // shift down (design pixels)
  parseRect(ini.get("label_rect"), labelRect_);
  {  // led=x,y,radius: the lens of the LED in the frame, made to glow while playing
    int x, y, r;
    if (sscanf(ini.get("led").c_str(), "%d,%d,%d", &x, &y, &r) == 3) { ledX_ = x; ledY_ = y; ledR_ = r; }
  }
  parseColor(ini.get("label_color"), labelCol_);
  defFocus_ = ini.getInt("default_button", 1) - 1;
  for (int i = 1; i <= 8; i++) {
    const std::string k = "button" + std::to_string(i) + "_";
    Button b;
    b.action = ini.get(k + "action");
    if (b.action.empty() || !parseRect(ini.get(k + "rect"), b.rect)) continue;
    b.image = ini.get(k + "image");
    buttons_.push_back(b);
  }
  defFocus_ = std::max(0, std::min(defFocus_, std::max(0, (int)buttons_.size() - 1)));
  return true;
}

SDL_Texture* VisPlugin::tex(Gfx& g, const std::string& rel, int* w, int* h) {
  if (rel.empty()) return nullptr;
  SDL_Surface* s = IMG_Load((dir_ + "/" + rel).c_str());
  if (!s) { logf("visualizer %s: cannot load %s: %s", name_.c_str(), rel.c_str(), IMG_GetError()); return nullptr; }
  SDL_Texture* t = SDL_CreateTextureFromSurface(g.ren(), s);
  if (w) *w = s->w;
  if (h) *h = s->h;
  SDL_FreeSurface(s);
  if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
  if (t) owned_.push_back(t);
  return t;
}

void VisPlugin::loadAssets(Gfx& g) {
  loaded_ = true;
  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
  frameTex_ = tex(g, frame_, &frameW_, &frameH_);
  for (auto& b : buttons_) b.tex = tex(g, b.image, &b.w, &b.h);
  if (!anim_.empty()) {  // the animation is decoded once: one texture per frame
    if (IMG_Animation* an = IMG_LoadAnimation((dir_ + "/" + anim_).c_str())) {
      animW_ = an->w;
      animH_ = an->h;
      for (int i = 0; i < an->count; i++) {
        SDL_Texture* t = SDL_CreateTextureFromSurface(g.ren(), an->frames[i]);
        if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        frames_.push_back(t);
        delays_.push_back(std::max(20, an->delays[i]));
      }
      IMG_FreeAnimation(an);
    } else {
      logf("visualizer %s: cannot load %s: %s", name_.c_str(), anim_.c_str(), IMG_GetError());
    }
  }
}

// One line of the label. slot 0 = first line, 1 = second; each line is shrunk to fit its half of the label.
void VisPlugin::drawLine(Gfx& g, const SDL_Rect& r, const std::string& text, float scale, int ox, int oy, int slot) {
  if (text.empty() || r.w <= 0 || labelFont_.empty()) return;
  const int maxW = (int)(r.w * scale), maxH = (int)(r.h * scale);
  int size = std::max(8, (int)(maxH * (labelLines_ > 1 ? 0.78f : 0.62f)));
  TTF_Font* f = nullptr;
  for (;;) {  // largest size at which the whole text fits the line
    auto it = fonts_.find(size);
    if (it == fonts_.end()) it = fonts_.emplace(size, TTF_OpenFont((dir_ + "/" + labelFont_).c_str(), size)).first;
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
    g.textCenter(g.fit(text, Font::List, maxW), lx + maxW / 2, ly + maxH / 2 - g.fontH(Font::List) / 2, Font::List,
                 Col{labelCol_.r, labelCol_.g, labelCol_.b});
    return;
  }
  Lab& lab = lab_[slot];
  if (lab.text != text || lab.size != size || !lab.t) {
    if (lab.t) SDL_DestroyTexture(lab.t);
    lab.t = nullptr;
    if (SDL_Surface* sf = TTF_RenderUTF8_Blended(f, text.c_str(), labelCol_)) {
      lab.t = SDL_CreateTextureFromSurface(g.ren(), sf);
      lab.w = sf->w;
      lab.h = sf->h;
      SDL_FreeSurface(sf);
    }
    lab.text = text;
    lab.size = size;
  }
  if (!lab.t) return;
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

// The LED is part of the frame image (lit). Off: a dark lens is drawn over it. On: a soft red glow that pulses slightly.
void VisPlugin::drawLed(Gfx& g, float sc, int ox, int oy, bool on, int64_t now) {
  if (ledR_ <= 0) return;
  if (!ledGlow_) {
    ledGlow_ = radial(g.ren(), 255, 40, 40, 0.f, 2.2f, SDL_BLENDMODE_ADD);
    ledOff_ = radial(g.ren(), 26, 8, 10, 0.8f, 1.5f, SDL_BLENDMODE_BLEND);
  }
  const int cx = ox + (int)(ledX_ * sc), cy = oy + (int)(ledY_ * sc);
  if (!on) {
    const int r = (int)((ledR_ + 1) * 1.1f * sc);
    SDL_Rect d{cx - r, cy - r, 2 * r, 2 * r};
    if (ledOff_) SDL_RenderCopy(g.ren(), ledOff_, nullptr, &d);
    return;
  }
  const float pulse = 0.5f + 0.5f * std::sin((float)(now % 1800) / 1800.f * 6.2832f);
  const int r = (int)(ledR_ * (2.6f + 0.5f * pulse) * sc);
  if (ledGlow_) {
    SDL_SetTextureAlphaMod(ledGlow_, (Uint8)(150 + 60 * pulse));
    SDL_Rect d{cx - r, cy - r, 2 * r, 2 * r};
    SDL_RenderCopy(g.ren(), ledGlow_, nullptr, &d);
    const int r2 = (int)(ledR_ * 1.15f * sc);  // brighter core over the lens
    SDL_SetTextureAlphaMod(ledGlow_, (Uint8)(110 + 60 * pulse));
    SDL_Rect c{cx - r2, cy - r2, 2 * r2, 2 * r2};
    SDL_RenderCopy(g.ren(), ledGlow_, nullptr, &c);
  }
}

void VisPlugin::draw(Gfx& g, R box, const std::string& label, float spin, bool ledOn, int focus, int64_t now) {
  if (!loaded_) loadAssets(g);
  const float sc = std::min((float)box.w / dw_, (float)box.h / dh_);
  const int ox = box.x + (int)((box.w - dw_ * sc) / 2), oy = box.y + (int)((box.h - dh_ * sc) / 2);
  auto place = [&](const SDL_Rect& r) { return SDL_Rect{ox + (int)(r.x * sc), oy + (int)(r.y * sc), (int)(r.w * sc + 0.5f), (int)(r.h * sc + 0.5f)}; };

  // animation clock: forward at `spin` x, still at 0, backward when negative
  if (lastNow_ > 0) animF_ += (double)std::min<int64_t>(200, now - lastNow_) * spin;
  lastNow_ = now;

  // 1. animation, scaled to cover its rectangle and clipped to it
  if (!frames_.empty() && animRect_.w > 0) {
    int total = 0;
    for (int d : delays_) total += d;
    total = std::max(1, total);
    int t = (int)std::fmod(std::fmod(animF_, total) + total, total), fi = 0;
    while (fi + 1 < (int)frames_.size() && t >= delays_[(size_t)fi]) t -= delays_[(size_t)fi++];
    SDL_Rect clip = place(animRect_);
    const float cs = std::max((float)clip.w / animW_, (float)clip.h / animH_) * animZoom_;
    SDL_Rect dst{clip.x + (clip.w - (int)(animW_ * cs)) / 2, clip.y + (clip.h - (int)(animH_ * cs)) / 2 + (int)(animDy_ * sc),
                 (int)(animW_ * cs + 0.5f), (int)(animH_ * cs + 0.5f)};
    SDL_RenderSetClipRect(g.ren(), &clip);
    if (frames_[(size_t)fi]) SDL_RenderCopy(g.ren(), frames_[(size_t)fi], nullptr, &dst);
    SDL_RenderSetClipRect(g.ren(), nullptr);
  }
  // 2. frame (its window is transparent)
  if (frameTex_) {
    SDL_Rect dst{ox, oy, (int)(dw_ * sc + 0.5f), (int)(dh_ * sc + 0.5f)};
    SDL_RenderCopy(g.ren(), frameTex_, nullptr, &dst);
  }
  // 3. LED
  drawLed(g, sc, ox, oy, ledOn, now);
  // 4. label: two lines (first line = artist, second = playlist or folder), each shrunk to fit its half
  {
    std::string l1 = label, l2;
    size_t nl = label.find('\n');
    if (nl != std::string::npos) { l1 = label.substr(0, nl); l2 = label.substr(nl + 1); }
    labelLines_ = l2.empty() ? 1 : 2;
    if (l2.empty()) {
      drawLine(g, labelRect_, l1, sc, ox, oy, 0);
    } else {
      SDL_Rect a = labelRect_, b = labelRect_;
      a.h = b.h = labelRect_.h / 2;
      b.y += a.h;
      drawLine(g, a, l1, sc, ox, oy, 0);
      drawLine(g, b, l2, sc, ox, oy, 1);
    }
  }
  // 5. focused button highlight
  if (focus >= 0 && focus < (int)buttons_.size() && buttons_[(size_t)focus].tex) {
    const Button& b = buttons_[(size_t)focus];
    SDL_Rect dst = place({b.rect.x, b.rect.y, b.w, b.h});
    SDL_RenderCopy(g.ren(), b.tex, nullptr, &dst);
  }
}

}  // namespace dav
