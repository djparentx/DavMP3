// Thin drawing layer over SDL2: theme colours (sampled from the mockups), rounded
// shapes, text with cached textures, procedural icons.
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>

#include "ui/theme.h"

#include <map>
#include <tuple>
#include <string>
#include <vector>

namespace dav {

struct R {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
  int cx() const { return x + w / 2; }
  int cy() const { return y + h / 2; }
  R inset(int d) const { return {x + d, y + d, w - 2 * d, h - 2 * d}; }
};


enum class Font { Title, Pixel, PixelSmall, Body, List, BodyBold, Small, Time, Batt, BattSmall, Clock };

class Gfx {
 public:
  bool init(SDL_Renderer* r, int w, int h, const std::string& assetDir);
  ~Gfx();
  SDL_Renderer* ren() const { return r_; }
  int W = 0, H = 0;
  float s = 1.f;        // design unit (1448x1086 mockup space) -> pixels
  int dw = 1448;        // design width for this aspect ratio
  float xtra = 0;       // design units freed at the bottom when the on-screen help footer is hidden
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

  // Theme fonts: replace the font sets (index 0 = main interface), then pick one per view while drawing.
  void setFontSets(const std::vector<FontSet>& sets);
  void useFontSet(int i) { fs_ = i >= 0 && i < (int)sets_.size() ? i : 0; }

  // Theme images (external themes). All return false / do nothing when the theme has no image for the key.
  // Images are authored for the 1448x1086 design screen and scale with the UI.
  // Layout: the theme's rectangle for element `key` of `view` (design units), else `def`.
  // A hidden element comes back as an empty rectangle (w == 0): callers skip drawing and focus.
  R lay(const std::string& view, const std::string& key, R def);
  bool themeImage(const std::string& key);                  // is there an image for this key in the current view?
  bool drawBackground();                                    // "background", scaled to cover the screen
  bool drawStretched(const std::string& key, R dst);        // whole image stretched into dst
  bool drawNine(const std::string& key, R dst);             // 9-slice with "<key>_slice" image pixels per corner
  bool drawContained(const std::string& key, R dst);        // fitted inside dst, keeping the aspect ratio
  int imageSlicePx(const std::string& key) { return px((float)theme::imageNum(key + "_slice", 0)); }

  SDL_Texture* textureFromRgba(const uint8_t* rgba, int w, int h);

  void clip(R r) { SDL_Rect q{r.x, r.y, r.w, r.h}; SDL_RenderSetClipRect(r_, &q); }
  void unclip() { SDL_RenderSetClipRect(r_, nullptr); }

 private:
  TTF_Font* font(Font f);                          // primary face of a role
  TTF_Font* face(Font f, int idx);                 // 0 primary, 1 M PLUS, 2 Korean, 3 Simplified, 4 Traditional
  TTF_Font* pick(const std::string& t, Font f);    // first face that has every glyph of t
  std::map<std::pair<int, std::string>, int> pick_;
  struct Img { SDL_Texture* t = nullptr; int w = 0, h = 0; };
  const Img* img(const std::string& key);
  std::map<std::string, Img> imgs_;
  std::vector<FontSet> sets_{FontSet{}};
  int fs_ = 0;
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
  Crossfade, Bars, Library, Minimize, Exit, Heart, Search, Disc, Up, Mute
};
void drawIcon(Gfx& g, Icon ic, R box, Col c);
void drawButtonGlyph(Gfx& g, const std::string& letter, int cx, int cy, int radius);  // A/B/X/Y circle

}  // namespace dav
