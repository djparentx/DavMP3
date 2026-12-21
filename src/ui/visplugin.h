// Visualizer plugins: a folder under visualizers/ holding a visualizer.ini and its images / fonts.
// A plugin is data only (no code): layers drawn in a fixed order, plus optional pressable buttons and a level meter.
// Keys starting with "wide." in visualizer.ini replace the plain keys on wide (about 16:9) screens, "square." on square ones.
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>

#include <map>
#include <string>
#include <vector>

#include "ui/gfx.h"

namespace dav {

class VisPlugin {
 public:
  ~VisPlugin();
  // Reads <dir>/visualizer.ini; false = missing or unusable.
  bool open(const std::string& dir);
  const std::string& name() const { return name_; }
  // "Writing" choices for the label font (ini: writing=cursive,print and writing_<name>_font / _scale). Empty = no choice.
  int writingCount() const { return (int)writing_.size(); }
  const std::string& writingName(int i) const { return writing_[(size_t)i].name; }
  void setWriting(const std::string& name);  // unknown name = the first choice
  // "Cassette Type" choices (ini: types=A,B and type_<name>_overlay / type_<name>_label_gif): an image drawn over the
  // animation, and where the label goes (in the animation's own pixels). Empty = no choice.
  int typeCount() const { return (int)types_.size(); }
  const std::string& typeName(int i) const { return types_[(size_t)i].name; }
  void setType(const std::string& name);  // unknown name = the first type
  // "Label" choices (ini: label_modes=Playlist,Track): which text goes on line 2; the app decides what each means.
  int labelModeCount() const { return (int)labelModes_.size(); }
  const std::string& labelModeName(int i) const { return labelModes_[(size_t)i]; }
  void setPastel(bool on) { pastel_ = on; }  // the "Visualizer Colour" setting: the meter uses soft pastel colours
  bool pastel() const { return pastel_; }
  // Buttons of the layout used on the last draw (the standard layout before the first draw).
  int buttonCount() const { return (int)cur().buttons.size(); }
  int defaultFocus() const { return cur().defFocus; }
  const std::string& action(int i) const { return cur().buttons[(size_t)i].action; }

  // Draws into `box` (design area scaled to fit, centred). Textures are created on first use.
  // label: "line1\nline2"; spin: animation speed (1 normal, 0 still, negative = reverse); ledOn: the LED glows;
  // left/right: output levels 0..255 for the meter; focus: button with the highlight (-1 = none).
  // The meter alone, filling `box` (small visualizer on the main view); false = the plugin has no meter.
  bool drawBar(Gfx& g, R box, int left, int right, int64_t nowMs);
  void draw(Gfx& g, R box, const std::string& label, float spin, bool ledOn, int left, int right, int focus, int64_t nowMs);

 private:
  struct Button {
    SDL_Rect rect{};        // design units; the highlight image is stretched to it
    std::string action;     // prev | play | pause | next
    std::string image;
    SDL_Texture* tex = nullptr;
  };
  struct Meter {            // segments per channel, lit one after another from the anchor (bottom, or left)
    std::vector<std::vector<SDL_Rect>> cells;  // [channel][k]: k = 0 lights first
    std::vector<SDL_Color> lit;                // lit colour of segment k
    float unlit = 0.09f;    // unlit segment = lit colour * this + a dark base
    int glow = 1;
    SDL_Rect bg{};          // dark glass drawn behind the segments (optional)
    SDL_Color bgCol{7, 7, 6, 255};
  };
  struct Layout {
    bool valid = false;
    int dw = 1024, dh = 768, defFocus = 0, animDx = 0, animDy = 0;
    float animZoom = 1.f;
    std::string frame, anim, labelFont;
    SDL_Rect animRect{}, labelRect{};
    SDL_Color labelCol{30, 40, 110, 255};
    int ledX = 0, ledY = 0, ledR = 0;
    std::string ledOff;                 // image drawn over the LED while it is off (sized for a 13 px lens radius)
    SDL_Texture* ledOffTex = nullptr;
    int ledOffW = 0, ledOffH = 0;
    std::vector<Button> buttons;
    Meter meter;
    SDL_Texture* frameTex = nullptr;
  };
  struct Anim {
    std::vector<SDL_Texture*> frames;
    std::vector<int> delays;
    int w = 0, h = 0, total = 1;
  };

  const Layout& cur() const { return sel_ == 1 ? wide_ : sel_ == 2 ? sq_ : std_; }
  static void parse(const class Ini& ini, const std::string& prefix, Layout& l);
  void loadAssets(Gfx& g, Layout& l);
  SDL_Texture* tex(Gfx& g, const std::string& rel);
  void drawLine(Gfx& g, const Layout& l, const SDL_Rect& r, const std::string& text, float scale, int ox, int oy, int slot);
  void drawLed(Gfx& g, const Layout& l, float sc, int ox, int oy, bool on, int64_t now);
  void drawMeter(Gfx& g, const Layout& l, float sc, int ox, int oy, int left, int right, int64_t now);
  void drawCell(Gfx& g, R r, SDL_Color c, bool lit, const Meter& m, float sc, int unlitAlpha = 255);
  void ensureGlow(SDL_Renderer* ren);
  void stepLevels(int left, int right, int64_t now);

  struct Type { std::string name, overlay; SDL_Rect labelGif{}; bool hasLabel = false; };
  std::vector<Type> types_;
  int typeSel_ = 0;
  std::vector<std::string> labelModes_;
  std::map<std::string, SDL_Texture*> overlays_;
  struct Writing { std::string name, font; float scale = 1.f, opacity = 1.f; };
  std::vector<Writing> writing_;
  int writingSel_ = 0;
  bool pastel_ = false;
  SDL_Color segColor(const SDL_Color& c, int k, int n) const;
  std::string dir_, name_;
  Layout std_, wide_, sq_;
  int sel_ = 0;  // layout used on the last draw: 0 standard, 1 wide, 2 square
  bool loaded_[3] = {false, false, false};
  std::map<std::string, Anim> anims_;
  int64_t lastNow_ = 0;
  double animF_ = 0;  // animation clock (ms): runs forward, stands still or runs backward
  float lvl_[2] = {0, 0};
  int64_t lvlAt_ = 0;
  SDL_Texture *ledGlow_ = nullptr, *meterGlow_ = nullptr;
  std::map<std::pair<std::string, int>, TTF_Font*> fonts_;  // (font file, size)
  int labelLines_ = 1;
  struct Lab { std::string text, font; int size = 0; SDL_Texture* t = nullptr; int w = 0, h = 0; } lab_[2];
  std::vector<SDL_Texture*> owned_;
};

// Plugins found under the given roots (each root holds one folder per plugin).
std::vector<std::string> findVisPlugins(const std::vector<std::string>& roots);

}  // namespace dav
