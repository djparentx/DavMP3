// Thin drawing layer over SDL2: theme colours (sampled from the mockups), rounded
// shapes, text with cached textures, procedural icons.
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>

#include <map>
#include <tuple>
#include <string>
#include <vector>

namespace dav {

struct Col {
  uint8_t r, g, b, a = 255;
};
struct R {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  int cx() const { return x + w / 2; }
  int cy() const { return y + h / 2; }
  R inset(int d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
};

// Colours sampled from the four mockup PNGs.
namespace theme {
constexpr Col bg{90, 91, 94};          // main background
constexpr Col bgPanel{73, 74, 77};     // list / queue panel
constexpr Col bgDeep{44, 45, 48};      // menu popup
constexpr Col footer{55, 55, 57};
constexpr Col accent{62, 154, 247};    // header line, progress, spectrum
constexpr Col sel{50, 132, 250};       // selected row
constexpr Col selText{255, 255, 255};
constexpr Col text{248, 248, 248};
constexpr Col textDim{190, 192, 200};
constexpr Col artist{96, 156, 227};
constexpr Col btnFill{59, 60, 63};
constexpr Col btnBorder{194, 198, 213};
constexpr Col track{183, 184, 189};    // progress track
constexpr Col line{159, 163, 176};
constexpr Col sliderTrack{30, 31, 34};
}  // namespace theme

enum class Font { Title, Pixel, PixelSmall, Body, List, BodyBold, Small, Time, Batt, BattSmall };

class Gfx {
 public:
  bool init(SDL_Renderer* r, int w, int h, const std::string& assetDir);
  ~Gfx();
  SDL_Renderer* ren() const { return r_; }
  int W = 0, H = 0;
  float s = 1.f;        // design unit (1448x1086 mockup space) -> pixels
  int dw = 1448;        // design width for this aspect ratio
  int px(float d) const { return (int)(d * s + 0.5f); }
  R rect(float x, float y, float w, float h) const { return {px(x), px(y), px(w), px(h)}; }

  // shapes
  void fill(R r, Col c);
  void vgrad(R r, Col top, Col bot);
  void rrect(R r, int rad, Col c);
  void rrectBorder(R r, int rad, int bw, Col border, Col fillc);
  // line/disc/ring/arc take PIXEL coordinates
  void line(float x1, float y1, float x2, float y2, float thick, Col c);
  void disc(float cx, float cy, float rad, Col c);
  void ring(float cx, float cy, float rad, float thick, Col c);
  void poly(const std::vector<SDL_FPoint>& pts, Col c);  // convex
  void arc(float cx, float cy, float rad, float a0, float a1, float thick, Col c);  // radians

  // text: (x,y) is top-left; sizes are in design units
  int text(const std::string& t, int x, int y, Font f, Col c);
  int textRight(const std::string& t, int xr, int y, Font f, Col c);
  int textCenter(const std::string& t, int xc, int y, Font f, Col c);
  int textW(const std::string& t, Font f);
  int textMarquee(const std::string& t, int x, int y, Font f, Col c, int maxW, int64_t sinceMs);
  int fontH(Font f);
  std::string fit(const std::string& t, Font f, int maxW);  // adds "..." when too wide

  SDL_Texture* textureFromRgba(const uint8_t* rgba, int w, int h);

  void clip(R r) { SDL_Rect q{r.x, r.y, r.w, r.h}; SDL_RenderSetClipRect(r_, &q); }
  void unclip() { SDL_RenderSetClipRect(r_, nullptr); }

 private:
  TTF_Font* font(Font f);
  struct Key {
    std::string t; int f; uint32_t c;
    bool operator<(const Key& o) const { return std::tie(f, c, t) < std::tie(o.f, o.c, o.t); }
  };
  struct Tex { SDL_Texture* t; int w, h; };
  Tex& cached(const std::string& t, Font f, Col c);
  SDL_Renderer* r_ = nullptr;
  std::string assets_;
  std::map<int, TTF_Font*> fonts_;
  std::map<Key, Tex> cache_;
};

enum class Icon {
  Note, Speaker, Headphones, Prev, Next, Play, Pause, Folder, List, Gear, Eq, Shuffle, Repeat, Clock, Gapless,
  Crossfade, Bars, Library, Minimize, Exit, Heart, Search, Disc, Up
};
void drawIcon(Gfx& g, Icon ic, R box, Col c);
void drawButtonGlyph(Gfx& g, const std::string& letter, int cx, int cy, int radius);  // A/B/X/Y circle

}  // namespace dav
