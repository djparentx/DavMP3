// Visualizer plugins: a folder under visualizers/ holding a visualizer.ini and its images / fonts.
// A plugin is data only (no code): layers drawn in a fixed order, plus optional pressable buttons.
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
  struct Button {
    SDL_Rect rect{};            // design units
    std::string action;         // prev | play | pause | next
    std::string image;          // highlight image, relative to the plugin folder
    SDL_Texture* tex = nullptr;
    int w = 0, h = 0;
  };

  ~VisPlugin();
  // Reads <dir>/visualizer.ini; false = missing or unusable.
  bool open(const std::string& dir);
  const std::string& name() const { return name_; }
  int buttonCount() const { return (int)buttons_.size(); }
  int defaultFocus() const { return defFocus_; }
  const std::string& action(int i) const { return buttons_[(size_t)i].action; }

  // Draws into `box` (design area scaled to fit, centred). Textures are created on first use.
  // focus: button with the highlight (-1 = none).
  // label: "line1\nline2"; spin: animation speed (1 normal, 0 still, negative = reverse); ledOn: the LED glows.
  void draw(Gfx& g, R box, const std::string& label, float spin, bool ledOn, int focus, int64_t nowMs);

 private:
  void loadAssets(Gfx& g);
  SDL_Texture* tex(Gfx& g, const std::string& rel, int* w, int* h);
  void drawLine(Gfx& g, const SDL_Rect& r, const std::string& text, float scale, int ox, int oy, int slot);
  void drawLed(Gfx& g, float sc, int ox, int oy, bool on, int64_t now);

  std::string dir_, name_, frame_, anim_, labelFont_;
  int dw_ = 1024, dh_ = 768, defFocus_ = 0, animDy_ = 0;
  float animZoom_ = 1.f;
  SDL_Rect animRect_{}, labelRect_{};
  SDL_Color labelCol_{30, 40, 110, 255};
  std::vector<Button> buttons_;

  bool loaded_ = false;
  SDL_Texture* frameTex_ = nullptr;
  int frameW_ = 0, frameH_ = 0;
  std::vector<SDL_Texture*> frames_;
  std::vector<int> delays_;
  int animW_ = 0, animH_ = 0;
  int64_t lastNow_ = 0;

  int labelLines_ = 1;
  int ledX_ = 0, ledY_ = 0, ledR_ = 0;  // LED in the frame (design units); 0 radius = none
  SDL_Texture *ledGlow_ = nullptr, *ledOff_ = nullptr;
  double animF_ = 0;  // animation clock (ms): runs forward, stands still or runs backward
  std::map<int, TTF_Font*> fonts_;
  struct Lab { std::string text; int size = 0; SDL_Texture* t = nullptr; int w = 0, h = 0; } lab_[2];
  std::vector<SDL_Texture*> owned_;
};

// Plugins found under the given roots (each root holds one folder per plugin).
std::vector<std::string> findVisPlugins(const std::vector<std::string>& roots);

}  // namespace dav
