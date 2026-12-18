// Procedural icons drawn from primitives so they scale to every resolution.
#include <cmath>

#include "ui/gfx.h"

namespace dav {

static const char* kIconNames[] = {"note", "speaker", "headphones", "prev", "next", "play", "pause", "folder", "list", "gear", "eq",
                                   "shuffle", "repeat", "clock", "gapless", "crossfade", "bars", "library", "minimize", "exit",
                                   "heart", "search", "disc", "up", "mute"};

void drawIcon(Gfx& g, Icon ic, R b, Col c) {
  if (g.drawContained(std::string("icon_") + kIconNames[(int)ic], b)) return;  // the theme supplies its own picture
  const float x = (float)b.x, y = (float)b.y, w = (float)b.w, h = (float)b.h;
  const float cx = x + w / 2, cy = y + h / 2, u = std::min(w, h);  // u = icon unit box
  const float th = std::max(1.5f, u * 0.09f);
  auto P = [&](float fx, float fy) { return SDL_FPoint{cx - u / 2 + fx * u, cy - u / 2 + fy * u}; };
  auto L = [&](float a, float bb, float c2, float d, float t = -1) {
    auto p = P(a, bb), q = P(c2, d);
    g.line(p.x, p.y, q.x, q.y, t < 0 ? th : t, c);
  };
  switch (ic) {
    case Icon::Prev:
      g.poly({P(0.5, 0.15), P(0.5, 0.85), P(0.05, 0.5)}, c);
      g.poly({P(0.95, 0.15), P(0.95, 0.85), P(0.5, 0.5)}, c);
      break;
    case Icon::Next:
      g.poly({P(0.5, 0.15), P(0.5, 0.85), P(0.95, 0.5)}, c);
      g.poly({P(0.05, 0.15), P(0.05, 0.85), P(0.5, 0.5)}, c);
      break;
    case Icon::Play: g.poly({P(0.2, 0.1), P(0.2, 0.9), P(0.9, 0.5)}, c); break;
    case Icon::Pause:
      g.fill({(int)P(0.18f, 0.1f).x, (int)P(0.18f, 0.1f).y, (int)(u * 0.24f), (int)(u * 0.8f)}, c);
      g.fill({(int)P(0.58f, 0.1f).x, (int)P(0.58f, 0.1f).y, (int)(u * 0.24f), (int)(u * 0.8f)}, c);
      break;
    case Icon::Note:
      g.disc(P(0.3f, 0.78f).x, P(0.3f, 0.78f).y, u * 0.17f, c);
      g.disc(P(0.78f, 0.68f).x, P(0.78f, 0.68f).y, u * 0.17f, c);
      L(0.43f, 0.76f, 0.43f, 0.15f, th * 1.3f);
      L(0.9f, 0.66f, 0.9f, 0.05f, th * 1.3f);
      g.poly({P(0.4f, 0.1f), P(0.93f, 0.0f), P(0.93f, 0.25f), P(0.4f, 0.36f)}, c);
      break;
    case Icon::Speaker:
      g.poly({P(0.05f, 0.38f), P(0.28f, 0.38f), P(0.55f, 0.15f), P(0.55f, 0.85f), P(0.28f, 0.62f), P(0.05f, 0.62f)}, c);
      g.arc(P(0.55f, 0.5f).x, P(0.55f, 0.5f).y, u * 0.2f, -0.9f, 0.9f, th, c);
      g.arc(P(0.55f, 0.5f).x, P(0.55f, 0.5f).y, u * 0.36f, -0.9f, 0.9f, th, c);
      break;
    case Icon::Mute:  // speaker with a cross
      g.poly({P(0.05f, 0.38f), P(0.28f, 0.38f), P(0.5f, 0.15f), P(0.5f, 0.85f), P(0.28f, 0.62f), P(0.05f, 0.62f)}, c);
      g.line(P(0.62f, 0.34f).x, P(0.62f, 0.34f).y, P(0.95f, 0.66f).x, P(0.95f, 0.66f).y, th * 1.1f, c);
      g.line(P(0.95f, 0.34f).x, P(0.95f, 0.34f).y, P(0.62f, 0.66f).x, P(0.62f, 0.66f).y, th * 1.1f, c);
      break;
    case Icon::Headphones:
      g.arc(cx, P(0, 0.55f).y, u * 0.4f, (float)M_PI, 2 * (float)M_PI, th * 1.2f, c);
      g.rrect({(int)P(0.08f, 0.52f).x, (int)P(0.08f, 0.52f).y, (int)(u * 0.2f), (int)(u * 0.38f)}, (int)(u * 0.07f), c);
      g.rrect({(int)P(0.72f, 0.52f).x, (int)P(0.72f, 0.52f).y, (int)(u * 0.2f), (int)(u * 0.38f)}, (int)(u * 0.07f), c);
      break;
    case Icon::Up: {  // supplied "corner up right" arrow, rotated 90 deg counter-clockwise
      static const float pv[11][2] = {{22, 30}, {47.75f, 30}, {36.75f, 19}, {48.25f, 19}, {62.25f, 33}, {47.25f, 48},
                                      {36.75f, 48}, {47.75f, 37}, {29, 37}, {29, 59}, {22, 59}};
      static const int tri[9][3] = {{1, 2, 3}, {1, 3, 4}, {0, 1, 4}, {4, 5, 6}, {4, 6, 7}, {0, 4, 7}, {0, 7, 8}, {10, 0, 8}, {8, 9, 10}};
      SDL_FPoint q[11];
      for (int i = 0; i < 11; i++) {  // (dx, dy) -> (dy, -dx) is a 90 degree counter-clockwise turn on screen
        float dx = pv[i][0] - 42.125f, dy = pv[i][1] - 39.f;
        q[i] = P(0.5f + dy / 44.f, 0.5f - dx / 44.f);
      }
      for (auto& t : tri) g.poly({q[t[0]], q[t[1]], q[t[2]]}, c);
      break;
    }
    case Icon::Folder:
      g.rrect({(int)P(0.05f, 0.2f).x, (int)P(0.05f, 0.2f).y, (int)(u * 0.4f), (int)(u * 0.2f)}, (int)(u * 0.05f), c);
      g.rrect({(int)P(0.05f, 0.3f).x, (int)P(0.05f, 0.3f).y, (int)(u * 0.9f), (int)(u * 0.55f)}, (int)(u * 0.07f), c);
      break;
    case Icon::List:
      for (int i = 0; i < 3; i++) {
        float yy = 0.2f + i * 0.3f;
        g.disc(P(0.1f, yy).x, P(0.1f, yy).y, u * 0.07f, c);
        L(0.28f, yy, 0.95f, yy, th * 1.1f);
      }
      break;
    case Icon::Gear: {
      for (int i = 0; i < 8; i++) {
        float a = (float)M_PI / 4 * i;
        L(0.5f + std::cos(a) * 0.3f, 0.5f + std::sin(a) * 0.3f, 0.5f + std::cos(a) * 0.46f, 0.5f + std::sin(a) * 0.46f, u * 0.17f);
      }
      g.ring(cx, cy, u * 0.27f, u * 0.2f, c);  // body with a hole
      break;
    }
    case Icon::Eq:
      for (int i = 0; i < 3; i++) {
        float xx = 0.2f + i * 0.3f, kn = i == 0 ? 0.35f : i == 1 ? 0.65f : 0.45f;
        L(xx, 0.08f, xx, 0.92f, th);
        g.fill({(int)(P(xx, kn).x - u * 0.12f), (int)(P(xx, kn).y - u * 0.06f), (int)(u * 0.24f), (int)(u * 0.12f)}, c);
      }
      break;
    case Icon::Shuffle:
      L(0.05f, 0.3f, 0.35f, 0.3f); L(0.35f, 0.3f, 0.65f, 0.7f); L(0.65f, 0.7f, 0.8f, 0.7f);
      L(0.05f, 0.7f, 0.35f, 0.7f); L(0.35f, 0.7f, 0.65f, 0.3f); L(0.65f, 0.3f, 0.8f, 0.3f);
      g.poly({P(0.78f, 0.15f), P(0.98f, 0.3f), P(0.78f, 0.45f)}, c);
      g.poly({P(0.78f, 0.55f), P(0.98f, 0.7f), P(0.78f, 0.85f)}, c);
      break;
    case Icon::Repeat:
      L(0.2f, 0.3f, 0.8f, 0.3f); L(0.8f, 0.3f, 0.8f, 0.5f); L(0.2f, 0.7f, 0.8f, 0.7f); L(0.2f, 0.5f, 0.2f, 0.7f);
      g.poly({P(0.55f, 0.1f), P(0.8f, 0.3f), P(0.55f, 0.5f)}, c);
      g.poly({P(0.45f, 0.5f), P(0.2f, 0.7f), P(0.45f, 0.9f)}, c);
      break;
    case Icon::Clock:
      g.ring(cx, cy, u * 0.42f, th, c);
      L(0.5f, 0.5f, 0.5f, 0.22f); L(0.5f, 0.5f, 0.7f, 0.6f);
      break;
    case Icon::Gapless:
      L(0.02f, 0.5f, 0.25f, 0.5f); L(0.25f, 0.5f, 0.38f, 0.2f); L(0.38f, 0.2f, 0.52f, 0.8f); L(0.52f, 0.8f, 0.65f, 0.5f); L(0.65f, 0.5f, 0.98f, 0.5f);
      break;
    case Icon::Crossfade:
      g.ring(P(0.35f, 0.5f).x, cy, u * 0.3f, th, c);
      g.ring(P(0.65f, 0.5f).x, cy, u * 0.3f, th, c);
      break;
    case Icon::Bars:
      g.fill({(int)P(0.12f, 0.45f).x, (int)P(0.12f, 0.45f).y, (int)(u * 0.16f), (int)(u * 0.45f)}, c);
      g.fill({(int)P(0.42f, 0.15f).x, (int)P(0.42f, 0.15f).y, (int)(u * 0.16f), (int)(u * 0.75f)}, c);
      g.fill({(int)P(0.72f, 0.3f).x, (int)P(0.72f, 0.3f).y, (int)(u * 0.16f), (int)(u * 0.6f)}, c);
      break;
    case Icon::Library: drawIcon(g, Icon::Folder, b, c); break;
    case Icon::Minimize: g.rrect({(int)P(0.08f, 0.35f).x, (int)P(0.08f, 0.35f).y, (int)(u * 0.84f), (int)(u * 0.3f)}, (int)(u * 0.06f), c); break;
    case Icon::Exit:
      L(0.1f, 0.5f, 0.6f, 0.5f); g.poly({P(0.5f, 0.28f), P(0.78f, 0.5f), P(0.5f, 0.72f)}, c);
      L(0.55f, 0.1f, 0.92f, 0.1f); L(0.92f, 0.1f, 0.92f, 0.9f); L(0.55f, 0.9f, 0.92f, 0.9f);
      break;
    case Icon::Heart:
      g.disc(P(0.3f, 0.35f).x, P(0.3f, 0.35f).y, u * 0.22f, c);
      g.disc(P(0.7f, 0.35f).x, P(0.7f, 0.35f).y, u * 0.22f, c);
      g.poly({P(0.1f, 0.45f), P(0.9f, 0.45f), P(0.5f, 0.92f)}, c);
      break;
    case Icon::Search:
      g.ring(P(0.42f, 0.42f).x, P(0.42f, 0.42f).y, u * 0.28f, th, c);
      L(0.62f, 0.62f, 0.92f, 0.92f, th * 1.3f);
      break;
    case Icon::Disc:
      g.ring(cx, cy, u * 0.42f, th, c);
      g.disc(cx, cy, u * 0.1f, c);
      break;
  }
}

void drawButtonGlyph(Gfx& g, const std::string& letter, int cx, int cy, int radius) {
  std::string lc = letter;
  for (auto& ch : lc) ch = (char)tolower((unsigned char)ch);
  if (g.drawContained("glyph_" + lc, {cx - radius, cy - radius, 2 * radius, 2 * radius})) return;  // theme picture for this button
  g.disc((float)cx, (float)cy, (float)radius, theme::glyphRing);
  g.disc((float)cx, (float)cy, (float)radius * 0.82f, theme::glyphFace);
  g.disc((float)cx, (float)cy, (float)radius * 0.66f, theme::glyphBg);
  int w = g.textW(letter, Font::BodyBold), h = g.fontH(Font::BodyBold);
  g.text(letter, cx - w / 2, cy - h / 2, Font::BodyBold, theme::glyphText);
}

}  // namespace dav
