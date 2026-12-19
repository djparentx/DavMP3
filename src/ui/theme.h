// Colour schemes and theme files. Built-in themes (Default, Dark, Light) are drawn in code;
// external themes are folders under the themes directory, each with a theme.ini.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dav {

struct Col {
  uint8_t r, g, b, a = 255;
};

// X(cppName, ini_key, r, g, b): every colour a theme can set, with its Default value.
#define DAV_THEME_COLORS(X)                                                                  \
  X(bg, bg, 90, 91, 94)                    /* main background */                             \
  X(bgPanel, bg_panel, 73, 74, 77)         /* list / queue panel */                          \
  X(bgDeep, bg_deep, 44, 45, 48)           /* menu popup */                                  \
  X(footer, footer, 55, 55, 57)                                                              \
  X(accent, accent, 62, 154, 247)          /* header line, progress, spectrum */             \
  X(sel, sel, 50, 132, 250)                /* selected row */                                \
  X(selText, sel_text, 255, 255, 255)                                                        \
  X(text, text, 248, 248, 248)                                                               \
  X(textDim, text_dim, 190, 192, 200)                                                        \
  X(artist, artist, 96, 156, 227)                                                            \
  X(btnFill, btn_fill, 59, 60, 63)                                                           \
  X(btnBorder, btn_border, 194, 198, 213)                                                    \
  X(btnFocus, btn_focus, 58, 74, 104)      /* focused button / highlighted queue entry */    \
  X(playRow, play_row, 58, 78, 118)        /* row of the track that is playing */            \
  X(track, track, 183, 184, 189)           /* progress track */                              \
  X(line, line, 159, 163, 176)                                                               \
  X(sliderTrack, slider_track, 30, 31, 34)                                                   \
  X(knob, knob, 228, 232, 242)                                                               \
  X(knobBorder, knob_border, 215, 220, 232)                                                  \
  X(popupBorder, popup_border, 205, 208, 218)                                                \
  X(field, field, 20, 21, 24)              /* text entry box */                              \
  X(heart, heart, 240, 90, 140)            /* favourite mark */                              \
  X(cursorBorder, cursor_border, 230, 240, 255) /* queue cursor */                           \
  X(focusRing, focus_ring, 235, 242, 255)  /* focus outline on EQ controls */                \
  X(pickBorder, pick_border, 255, 190, 80) /* EQ preset cursor, "moving" highlight */        \
  X(btnFocusBorder, btn_focus_border, 120, 190, 255)                                         \
  X(rule, rule, 70, 130, 220)              /* thin separator lines */                        \
  X(menuSep, menu_sep, 150, 154, 166)                                                        \
  X(warn, warn, 240, 190, 90)                                                                \
  X(eqTick, eq_tick, 40, 41, 44)                                                             \
  X(sliderFill, slider_fill, 50, 130, 245) /* EQ + volume slider fill */                     \
  X(sliderFillOff, slider_fill_off, 85, 95, 115)                                             \
  X(knobOff, knob_off, 110, 120, 140)                                                        \
  X(progressFill, progress_fill, 78, 163, 253)                                               \
  X(progressHandle, progress_handle, 235, 240, 250)                                          \
  X(visPanel, vis_panel, 34, 35, 38)                                                         \
  X(visGrid, vis_grid, 70, 72, 78)                                                           \
  X(visBg, vis_bg, 18, 19, 24)             /* full-screen visualizer */                      \
  X(meterBg, meter_bg, 20, 20, 22)                                                           \
  X(meterPeak, meter_peak, 240, 90, 80)                                                      \
  X(artFrame, art_frame, 205, 207, 214)                                                      \
  X(artBg, art_bg, 20, 20, 24)                                                               \
  X(batLow, bat_low, 235, 85, 75)                                                            \
  X(batMid, bat_mid, 240, 190, 70)                                                           \
  X(batOk, bat_ok, 90, 205, 110)                                                             \
  X(batBolt, bat_bolt, 255, 214, 0)                                                          \
  X(glyphRing, glyph_ring, 190, 205, 235)  /* A/B/X/Y button glyphs and the START pill */    \
  X(glyphFace, glyph_face, 30, 90, 190)                                                      \
  X(glyphBg, glyph_bg, 20, 22, 26)                                                           \
  X(glyphText, glyph_text, 70, 150, 250)                                                     \
  X(muteCol, mute, 255, 96, 96)                                                              \
  X(headerLine, header_line, 62, 154, 247) /* line under the top bar (transparent hides it) */ \
  X(titleText, title_text, 248, 248, 248)  /* Now Playing: track title */                     \
  X(albumText, album_text, 248, 248, 248)  /* Now Playing: album line */                      \
  X(timeText, time_text, 248, 248, 248)    /* Now Playing: elapsed / total time */

// Font roles a theme can replace (same order as enum Font in gfx.h).
constexpr int kFontRoles = 11;
struct FontRole {
  std::string path;  // file inside the theme's assets folder (or absolute); empty = built-in
  float size = 0;    // design units; 0 = built-in size
};
struct FontSet {
  std::array<FontRole, kFontRoles> r;
};

namespace theme {

// Colours in use. Reassigned by use(); everything reads these by name.
#define X(n, k, r_, g_, b_) inline Col n{r_, g_, b_};
DAV_THEME_COLORS(X)
#undef X

// Names offered in Settings: Default, Dark, Light, then every folder under root holding a theme.ini.
std::vector<std::string> available(const std::vector<std::string>& roots);
// Load a theme by name; false = it could not be read and Default is active instead.
bool load(const std::string& name, const std::vector<std::string>& roots);
// Apply the colours for one view ("" = main interface; "eq", "folders" may override colours and fonts).
// Returns the font set index to pass to Gfx::useFontSet().
int use(const std::string& screenKey);
// Images (external themes only). Keys: background, header, footer, panel, button, button_focus, art_frame,
// icon_<name>, glyph_<letter>, start_pill; numeric: <key>_slice; background_fit = cover|stretch.
// Lookup order: [images.<view>.<aspect>], [images.<view>], [images.<aspect>], [images]. A value of "none" cancels an image.
std::string image(const std::string& key);       // absolute path for the view being drawn ("" = none)
int imageNum(const std::string& key, int def);
// Layout: [layout.<view>] and [layout.<view>.square|wide] give an element a rectangle in design units, or "hidden".
struct LRect { float x = 0, y = 0, w = 0, h = 0; bool hidden = false; };
bool layout(const std::string& view, const std::string& key, const std::string& aspect, LRect& out);
// Screen shape for image lookups: "square", "standard" (about 4:3) or "wide". Set once by Gfx.
void setAspect(const std::string& a);
// Plain options from [buttons], [footer] and [nowplaying].
std::string option(const std::string& section, const std::string& key, const std::string& def = "");
float optionNum(const std::string& section, const std::string& key, float def);
// A colour (#RRGGBB or #RRGGBBAA) from a theme option such as [header] text; def when absent or invalid.
Col optionColor(const std::string& section, const std::string& key, Col def);
const std::vector<FontSet>& fontSets();
const std::string& assetsDir();   // where the current theme's fonts and images live ("" for built-ins)
const std::string& name();

}  // namespace theme
}  // namespace dav
