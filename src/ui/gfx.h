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
// Colours in use. Reassigned by apply(); everything reads these by name.
inline Col bg{90, 91, 94};          // main background
inline Col bgPanel{73, 74, 77};     // list / queue panel
inline Col bgDeep{44, 45, 48};      // menu popup
inline Col footer{55, 55, 57};
inline Col accent{62, 154, 247};    // header line, progress, spectrum
inline Col sel{50, 132, 250};       // selected row
inline Col selText{255, 255, 255};
inline Col text{248, 248, 248};
inline Col textDim{190, 192, 200};
inline Col artist{96, 156, 227};
inline Col btnFill{59, 60, 63};
inline Col btnBorder{194, 198, 213};
inline Col btnFocus{58, 74, 104};   // focused button / highlighted queue entry fill
inline Col playRow{58, 78, 118};    // row of the track that is playing
inline Col track{183, 184, 189};    // progress track
inline Col line{159, 163, 176};
inline Col sliderTrack{30, 31, 34};
inline Col knob{228, 232, 242};     // EQ / volume slider knob
inline Col knobBorder{215, 220, 232};
inline Col popupBorder{205, 208, 218};
inline Col field{20, 21, 24};       // text entry box

// 0 = Default (grey), 1 = Dark (black), 2 = Light (off-white)
inline void apply(int id) {
  if (id == 1) {
    bg = {0, 0, 0};            bgPanel = {18, 18, 20};     bgDeep = {10, 10, 12};     footer = {12, 12, 14};
    accent = {62, 154, 247};   sel = {50, 132, 250};       selText = {255, 255, 255};
    text = {240, 240, 240};    textDim = {165, 168, 176};  artist = {110, 170, 240};
    btnFill = {24, 24, 27};    btnBorder = {120, 124, 138}; btnFocus = {30, 46, 78};  playRow = {26, 44, 80};
    track = {70, 72, 78};      line = {80, 84, 96};        sliderTrack = {40, 41, 46};
    knob = {228, 232, 242};    knobBorder = {215, 220, 232}; popupBorder = {120, 124, 138}; field = {18, 18, 20};
  } else if (id == 2) {
    bg = {238, 236, 230};      bgPanel = {226, 224, 218};  bgDeep = {246, 245, 240};  footer = {222, 220, 214};
    accent = {30, 110, 215};   sel = {40, 120, 225};       selText = {255, 255, 255};
    text = {28, 30, 36};       textDim = {96, 100, 110};   artist = {30, 100, 190};
    btnFill = {250, 249, 245}; btnBorder = {120, 124, 138}; btnFocus = {206, 224, 250}; playRow = {198, 216, 244};
    track = {200, 198, 192};   line = {150, 152, 160};     sliderTrack = {205, 203, 197};
    knob = {255, 255, 255};    knobBorder = {100, 104, 116}; popupBorder = {120, 124, 138}; field = {255, 255, 255};
  } else {
    bg = {90, 91, 94};         bgPanel = {73, 74, 77};     bgDeep = {44, 45, 48};     footer = {55, 55, 57};
    accent = {62, 154, 247};   sel = {50, 132, 250};       selText = {255, 255, 255};
    text = {248, 248, 248};    textDim = {190, 192, 200};  artist = {96, 156, 227};
    btnFill = {59, 60, 63};    btnBorder = {194, 198, 213}; btnFocus = {58, 74, 104}; playRow = {58, 78, 118};
    track = {183, 184, 189};   line = {159, 163, 176};     sliderTrack = {30, 31, 34};
    knob = {228, 232, 242};    knobBorder = {215, 220, 232}; popupBorder = {205, 208, 218}; field = {20, 21, 24};
  }
}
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

  SDL_Texture* textureFromRgba(const uint8_t* rgba, int w, int h);

  void clip(R r) { SDL_Rect q{r.x, r.y, r.w, r.h}; SDL_RenderSetClipRect(r_, &q); }
  void unclip() { SDL_RenderSetClipRect(r_, nullptr); }

 private:
  TTF_Font* font(Font f);                          // primary face of a role
  TTF_Font* face(Font f, int idx);                 // 0 primary, 1 M PLUS, 2 Korean, 3 Simplified, 4 Traditional
  TTF_Font* pick(const std::string& t, Font f);    // first face that has every glyph of t
  std::map<std::pair<int, std::string>, int> pick_;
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
