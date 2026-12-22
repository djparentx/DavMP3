#include "ui/app.h"

#include "common/esinput.h"

namespace dav {

// Default joystick indices from the device's button map (SDL joystick order on the R36).
static const std::pair<const char*, int> kDefaultJoy[] = {
    {"b", 0}, {"a", 1}, {"x", 2}, {"y", 3}, {"l1", 4}, {"r1", 5}, {"l2", 6}, {"r2", 7},
    {"up", 8}, {"down", 9}, {"left", 10}, {"right", 11}, {"select", 12}, {"start", 13}, {"l3", 14}, {"r3", 15}, {"fn", 16}};

void Controls::load(const std::string& cfgPath, bool invertAB, const std::vector<std::pair<std::string, std::string>>& pads) {
  invert_ = invertAB;
  joy_.clear();
  keys_.clear();
  names_.clear();
  Ini ini;
  bool have = ini.load(cfgPath);
  const bool v2 = have && ini.getInt("config_version", 1) >= 2;
  // Button numbers come from EmulationStation's es_input.cfg for this device; the R36 numbers are the fallback.
  EsPad es;
  bool haveEs = false;
  for (std::string p : {homeDir() + "/.emulationstation/es_input.cfg", std::string("/etc/emulationstation/es_input.cfg")}) {
    std::string xml;
    if (!haveEs && readFile(p, xml)) haveEs = findEsInput(xml, pads, es);
  }
  // A controls.cfg from before version 2 holds the old R36 defaults: only values that differ from them count as the user's.
  bool custom = false;  // an old file that the user edited: leave it alone
  auto pick = [&](const char* key, int esValue, int def) {
    int base = esValue >= 0 ? esValue : def;
    if (!ini.has(key)) return base;
    int v = ini.getInt(key, base);
    if (!v2 && v != def) custom = true;
    return (v2 || v != def) ? v : base;
  };
  for (auto& d : kDefaultJoy) {
    auto it = es.buttons.find(d.first);
    int idx = pick(d.first, haveEs && it != es.buttons.end() ? it->second : -1, d.second);
    joy_[idx] = d.first;
    names_[d.first] = idx;
  }
  axLX_ = pick("axis_lx", haveEs ? es.axLX : -1, 0);
  axRY_ = pick("axis_ry", haveEs ? es.axRY : -1, 3);
  if (!v2 && !custom)  // template: every line is commented out, so only lines you uncomment override the detected layout
    writeFileAtomic(cfgPath, "# DavMP3 controls. The layout is read from EmulationStation's es_input.cfg.\n"
                             "# To override a button, remove the # and set name=SDL joystick button index.\n"
                             "# Names: a b x y l1 r1 l2 r2 up down left right select start l3 r3 fn\n"
                             "# Sticks: SDL axis numbers. axis_lx = left stick left/right (seek), axis_ry = right stick up/down (volume)\n"
                             "# a=1\n# b=0\n# axis_lx=0\n# axis_ry=3\n"
                             "config_version=2\n");
  keys_[SDLK_UP] = "up";
  keys_[SDLK_DOWN] = "down";
  keys_[SDLK_LEFT] = "left";
  keys_[SDLK_RIGHT] = "right";
  keys_[SDLK_RETURN] = "a";
  keys_[SDLK_ESCAPE] = "b";
  keys_[SDLK_x] = "x";
  keys_[SDLK_y] = "y";
  keys_[SDLK_z] = "y";
  keys_[SDLK_TAB] = "start";
  keys_[SDLK_BACKSPACE] = "select";
  keys_[SDLK_q] = "l1";
  keys_[SDLK_e] = "r1";
}

Act Controls::fromName(const std::string& n0) const {
  std::string n = n0;
  if (invert_ && n == "a") n = "b";
  else if (invert_ && n == "b") n = "a";
  if (n == "up") return Act::Up;
  if (n == "down") return Act::Down;
  if (n == "left") return Act::Left;
  if (n == "right") return Act::Right;
  if (n == "a") return Act::Confirm;
  if (n == "b") return Act::Back;
  if (n == "x") return Act::Random;
  if (n == "y") return Act::Fav;
  if (n == "start") return Act::Menu;
  if (n == "l1") return Act::L1;
  if (n == "r1") return Act::R1;
  return Act::None;
}

std::string Controls::label(Act a) const {
  switch (a) {
    case Act::Confirm: return invert_ ? "B" : "A";
    case Act::Back: return invert_ ? "A" : "B";
    case Act::Random: return "X";
    case Act::Fav: return "Y";
    default: return "";
  }
}

void Controls::press(Act a, int64_t now, std::vector<InputEvent>& out) {
  out.push_back({a, 0});
  if (a == Act::Up || a == Act::Down || a == Act::Left || a == Act::Right) {
    held_ = a;
    heldSince_ = lastRepeat_ = now;
    repeatCount_ = 0;
  }
}

void Controls::release(Act a) {
  if (held_ == a) held_ = Act::None;
}

// A stick behaves like a D-pad direction: one event on the tap, then after 380 ms repeats every 80 ms.
void Controls::stickStep(Stick& s, int dir, Act act, int64_t now, std::vector<InputEvent>& out) {
  if (dir == s.dir) return;
  s.dir = dir;
  s.rep = 0;
  s.since = s.last = now;
  if (dir) {
    InputEvent ev{act, 0};
    ev.dir = dir;
    out.push_back(ev);
  }
}

void Controls::stickTick(Stick& s, Act act, int64_t now, std::vector<InputEvent>& out, int delayMs, int rateMs) {
  if (!s.dir || now - s.since <= delayMs || now - s.last < rateMs) return;
  s.last = now;
  InputEvent ev{act, ++s.rep};
  ev.dir = s.dir;
  out.push_back(ev);
}

void Controls::tick(int64_t now, std::vector<InputEvent>& out) {
  if (locked) svol_.dir = sseek_.dir = 0;
  stickTick(svol_, Act::StickVol, now, out);
  stickTick(sseek_, Act::StickSeek, now, out, seekDelayMs, seekRateMs);
  if (held_ == Act::None) return;
  if (now - heldSince_ > 380 && now - lastRepeat_ >= 80) {
    lastRepeat_ = now;
    out.push_back({held_, ++repeatCount_});
  }
}

void Controls::translate(const SDL_Event& e, std::vector<InputEvent>& out) {
  int64_t now = nowMs();
  std::string name;
  bool down = false;
  static Uint8 lastHat = 0;
  switch (e.type) {
    case SDL_JOYBUTTONDOWN:
    case SDL_JOYBUTTONUP: {
      auto it = joy_.find(e.jbutton.button);
      if (it == joy_.end()) return;
      name = it->second;
      down = e.type == SDL_JOYBUTTONDOWN;
      break;
    }
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
      if (e.key.repeat || locked) return;
      auto it = keys_.find(e.key.keysym.sym);
      if (it == keys_.end()) return;
      name = it->second;
      down = e.type == SDL_KEYDOWN;
      break;
    }
    case SDL_JOYAXISMOTION: {
      const int v = e.jaxis.value, dz = 13000;  // dead zone about 40% of full travel
      const int dir = v > dz ? 1 : v < -dz ? -1 : 0;
      static int seen[32] = {0};
      if (e.jaxis.axis < 32 && dir != seen[e.jaxis.axis]) {  // log every change, to find the axis numbers
        seen[e.jaxis.axis] = dir;
        logf("axis %d value %d dir %d", (int)e.jaxis.axis, v, dir);
      }
      if (locked) return;
      if (e.jaxis.axis == axRY_) stickStep(svol_, stickVolume ? dir : 0, Act::StickVol, now, out);  // up = negative
      if (e.jaxis.axis == axLX_) stickStep(sseek_, stickSeek ? dir : 0, Act::StickSeek, now, out);
      return;
    }
    case SDL_JOYHATMOTION: {
      if (locked) return;
      Uint8 v = e.jhat.value, ch = v ^ lastHat;
      lastHat = v;
      struct { Uint8 bit; const char* n; } hats[] = {{SDL_HAT_UP, "up"}, {SDL_HAT_DOWN, "down"}, {SDL_HAT_LEFT, "left"}, {SDL_HAT_RIGHT, "right"}};
      for (auto& h : hats) {
        if (!(ch & h.bit)) continue;
        Act a = fromName(h.n);
        if (v & h.bit) press(a, now, out);
        else release(a);
      }
      return;
    }
    default: return;
  }
  if (name == "fn" || name == "r3") {
    fn_ = down;
    if (name == "r3") {
      if (down) { r3Down_ = true; r3Used_ = false; }
      else if (r3Down_) {  // released: a plain click is Mute (tied to the right-stick volume setting)
        r3Down_ = false;
        if (stickVolume && !r3Used_ && !locked) out.push_back({Act::Mute, 0});
      }
    }
    return;
  }
  if (locked) return;  // screen off: buttons are locked (Power is handled elsewhere)
  if (name == "l3") {  // L3 click = play/pause, tied to the left-stick seek setting
    if (down && stickSeek) out.push_back({Act::PlayPause, 0});
    return;
  }
  if (name == "select") {
    if (down) {
      select_ = true;
      selectUsed_ = false;
    } else {
      if (select_ && !selectUsed_) out.push_back({Act::Vis, 0});
      select_ = false;
    }
    return;
  }
  Act a = fromName(name);
  if (a == Act::None) return;
  if (!down) {
    release(a);
    return;
  }
  if (select_) {  // Select + button combos
    selectUsed_ = true;
    if (a == Act::Confirm) out.push_back({Act::PlayPause, 0});
    else if (a == Act::Menu) out.push_back({Act::Exit, 0});
    else if (a == Act::Fav) out.push_back({Act::SelY, 0});
    else if (a == Act::Random) out.push_back({Act::SelX, 0});
    return;
  }
  press(a, now, out);
}

}  // namespace dav
