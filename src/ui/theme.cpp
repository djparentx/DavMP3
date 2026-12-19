#include "ui/theme.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>
#include <map>

#include "common/util.h"

namespace dav {
namespace theme {
namespace {

struct Palette {
#define X(n, k, r_, g_, b_) Col n{r_, g_, b_};
  DAV_THEME_COLORS(X)
#undef X
};

Palette defaultPalette() { return Palette{}; }

Palette darkPalette() {
  Palette p;
  p.bg = {0, 0, 0};            p.bgPanel = {18, 18, 20};     p.bgDeep = {10, 10, 12};     p.footer = {12, 12, 14};
  p.text = {240, 240, 240};    p.textDim = {165, 168, 176};  p.artist = {110, 170, 240};
  p.btnFill = {24, 24, 27};    p.btnBorder = {120, 124, 138}; p.btnFocus = {30, 46, 78};  p.playRow = {26, 44, 80};
  p.track = {70, 72, 78};      p.line = {80, 84, 96};        p.sliderTrack = {40, 41, 46};
  p.popupBorder = {120, 124, 138}; p.field = {18, 18, 20};
  p.titleText = p.albumText = p.timeText = p.text;
  return p;
}

Palette lightPalette() {
  Palette p;
  p.bg = {238, 236, 230};      p.bgPanel = {226, 224, 218};  p.bgDeep = {246, 245, 240};  p.footer = {222, 220, 214};
  p.accent = p.headerLine = {30, 110, 215};   p.sel = {40, 120, 225};
  p.text = {28, 30, 36};       p.textDim = {96, 100, 110};   p.artist = {30, 100, 190};
  p.btnFill = {250, 249, 245}; p.btnBorder = {120, 124, 138}; p.btnFocus = {206, 224, 250}; p.playRow = {198, 216, 244};
  p.track = {200, 198, 192};   p.line = {150, 152, 160};     p.sliderTrack = {205, 203, 197};
  p.knob = {255, 255, 255};    p.knobBorder = {100, 104, 116}; p.popupBorder = {120, 124, 138}; p.field = {255, 255, 255};
  p.titleText = p.albumText = p.timeText = p.text;
  return p;
}

void publish(const Palette& p) {
#define X(n, k, r_, g_, b_) theme::n = p.n;
  DAV_THEME_COLORS(X)
#undef X
}

bool parseColor(std::string s, Col& out) {
  s = trim(s);
  if (!s.empty() && s[0] == '#') s.erase(0, 1);
  if (s.size() != 6 && s.size() != 8) return false;
  for (char c : s)
    if (!isxdigit((unsigned char)c)) return false;
  auto b = [&](size_t i) { return (uint8_t)strtoul(s.substr(i, 2).c_str(), nullptr, 16); };
  out = {b(0), b(2), b(4), s.size() == 8 ? b(6) : (uint8_t)255};
  return true;
}

const char* kRoleKeys[kFontRoles] = {"title", "pixel", "pixel_small", "body", "list", "body_bold", "small", "time", "batt", "batt_small", "clock"};

struct State {
  std::string name = "Default", assets;
  Palette base;
  std::map<std::string, std::map<std::string, Col>> colorOv;  // screen key -> ini key -> colour
  std::vector<FontSet> sets{FontSet{}};                        // [0] = main interface
  std::map<std::string, int> setIdx;
  std::map<std::string, std::map<std::string, LRect>> layout;         // 'view' or 'view.aspect' -> element -> rectangle
  std::map<std::string, std::map<std::string, std::string>> opts;     // [buttons], [footer]
  std::map<std::string, std::map<std::string, std::string>> images;  // view ('' = main) -> key -> path or number
} S;
std::string curView, curAspect = "standard";

std::string lower(std::string s) {
  for (auto& c : s) c = (char)tolower((unsigned char)c);
  return s;
}

bool isDir(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

void setColor(Palette& p, const std::string& key, Col c, bool& found) {
  found = false;
#define X(n, k, r_, g_, b_) if (key == #k) { p.n = c; found = true; }
  DAV_THEME_COLORS(X)
#undef X
}

std::string resolvePath(const std::string& base, const std::string& rel) {
  if (!rel.empty() && rel[0] == '/') return rel;
  return base + "/" + rel;
}

bool setFont(FontSet& fs, const std::string& key, const std::string& val) {
  for (int i = 0; i < kFontRoles; i++) {
    if (key == kRoleKeys[i]) { fs.r[(size_t)i].path = val; return true; }
    if (key == std::string(kRoleKeys[i]) + "_size") {
      float v = (float)atof(val.c_str());
      if (v >= 8 && v <= 300) fs.r[(size_t)i].size = v;
      return true;
    }
  }
  return false;
}

}  // namespace

std::vector<std::string> available(const std::vector<std::string>& roots) {
  std::vector<std::string> v = {"Default", "Dark", "Light"};
  std::vector<std::string> found;
  for (const std::string& root : roots)
    if (DIR* d = opendir(root.c_str())) {
      while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        if (n == "Default" || n == "Dark" || n == "Light") continue;
        if (fileExists(root + "/" + n + "/theme.ini") && std::find(found.begin(), found.end(), n) == found.end()) found.push_back(n);
      }
      closedir(d);
    }
  std::sort(found.begin(), found.end(), [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
  v.insert(v.end(), found.begin(), found.end());
  return v;
}

bool load(const std::string& name, const std::vector<std::string>& roots) {
  State n;
  n.name = name;
  bool ok = true;
  if (name == "Dark") n.base = darkPalette();
  else if (name == "Light") n.base = lightPalette();
  else if (name == "Default" || name.empty()) n.name = "Default";
  else {
    std::string dir, txt;
    bool have = false;
    if (name.find('/') == std::string::npos && name[0] != '.')
      for (const std::string& root : roots) {
        dir = root + "/" + name;
        if (readFile(dir + "/theme.ini", txt)) { have = true; break; }
      }
    if (!have) {
      logf("theme '%s': theme.ini not found, using Default", name.c_str());
      n.name = "Default";
      ok = false;
    } else {
      n.assets = dir;
      std::string section;
      int line = 0;
      for (const std::string& raw : split(txt, '\n')) {
        line++;
        std::string l = trim(raw);
        if (l.empty() || l[0] == ';' || l[0] == '#') continue;
        if (l[0] == '[' && l.back() == ']') { section = lower(trim(l.substr(1, l.size() - 2))); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos) { logf("theme '%s' line %d: expected key = value", name.c_str(), line); continue; }
        std::string key = lower(trim(l.substr(0, eq))), val = trim(l.substr(eq + 1));
        for (size_t c = 1; c < val.size(); c++)  // a ';' after a space starts a comment
          if (val[c] == ';' && (val[c - 1] == ' ' || val[c - 1] == '\t')) { val = trim(val.substr(0, c)); break; }
        if (section == "info") {
          if (key == "assets" && !val.empty()) n.assets = resolvePath(dir, val);
          if (key == "vis_color") n.opts["info"][key] = val;
          continue;
        }
        std::string kind = section, view;
        size_t dot = section.find('.');
        if (dot != std::string::npos) { kind = section.substr(0, dot); view = section.substr(dot + 1); }
        if (kind == "colors") {
          Col c;
          if (!parseColor(val, c)) { logf("theme '%s' line %d: bad colour '%s'", name.c_str(), line, val.c_str()); continue; }
          if (view.empty()) {
            bool found;
            setColor(n.base, key, c, found);
            if (!found) logf("theme '%s' line %d: unknown colour '%s'", name.c_str(), line, key.c_str());
          } else {
            Palette tmp;
            bool found;
            setColor(tmp, key, c, found);
            if (!found) logf("theme '%s' line %d: unknown colour '%s'", name.c_str(), line, key.c_str());
            else n.colorOv[view][key] = c;
          }
        } else if (kind == "layout") {
          LRect r;
          if (lower(val) == "hidden") r.hidden = true;
          else if (sscanf(val.c_str(), "%f , %f , %f , %f", &r.x, &r.y, &r.w, &r.h) != 4 || r.w <= 0 || r.h <= 0) {
            logf("theme '%s' line %d: expected x,y,w,h or hidden", name.c_str(), line);
            continue;
          }
          n.layout[view][key] = r;
        } else if (kind == "buttons" || kind == "footer" || kind == "nowplaying" || kind == "header") {
          n.opts[kind][key] = val;
        } else if (kind == "images") {
          n.images[view][key] = val;
        } else if (kind == "fonts") {
          int idx = 0;
          if (!view.empty()) {
            auto it = n.setIdx.find(view);
            if (it == n.setIdx.end()) {
              n.sets.push_back(FontSet{});  // roles it leaves out inherit the main interface's
              it = n.setIdx.emplace(view, (int)n.sets.size() - 1).first;
            }
            idx = it->second;
          }
          if (!setFont(n.sets[(size_t)idx], key, val)) logf("theme '%s' line %d: unknown font key '%s'", name.c_str(), line, key.c_str());
        }
      }
      // image files: resolve against the assets folder, drop the ones that are missing
      for (auto& v : n.images)
        for (auto it = v.second.begin(); it != v.second.end();) {
          const std::string& k = it->first;
          const bool num = (k.size() > 6 && k.compare(k.size() - 6, 6, "_slice") == 0) || k == "background_fit";
          if (!num && lower(it->second) == "none") it->second.clear();
          else if (!num) {
            std::string full = resolvePath(n.assets, it->second);
            if (!fileExists(full)) {
              logf("theme '%s': image '%s' not found", name.c_str(), it->second.c_str());
              it = v.second.erase(it);
              continue;
            }
            it->second = full;
          }
          ++it;
        }
      // view font sets inherit what they do not set from the main interface
      for (size_t si = 1; si < n.sets.size(); si++)
        for (size_t i = 0; i < (size_t)kFontRoles; i++) {
          if (n.sets[si].r[i].path.empty()) n.sets[si].r[i].path = n.sets[0].r[i].path;
          if (n.sets[si].r[i].size == 0) n.sets[si].r[i].size = n.sets[0].r[i].size;
        }
      // drop font files that do not exist so the built-in face is used instead
      for (auto& fs : n.sets)
        for (auto& r : fs.r)
          if (!r.path.empty() && !fileExists(resolvePath(n.assets, r.path))) {
            logf("theme '%s': font '%s' not found, using the built-in font", name.c_str(), r.path.c_str());
            r.path.clear();
          } else if (!r.path.empty()) {
            r.path = resolvePath(n.assets, r.path);
          }
    }
  }
  S = n;
  publish(S.base);
  return ok;
}

int use(const std::string& key) {
  curView = key;
  publish(S.base);
  if (key.empty()) return 0;
  auto it = S.colorOv.find(key);
  if (it != S.colorOv.end()) {
    Palette p = S.base;
    for (auto& kv : it->second) {
      bool f;
      setColor(p, kv.first, kv.second, f);
    }
    publish(p);
  }
  auto si = S.setIdx.find(key);
  return si == S.setIdx.end() ? 0 : si->second;
}

bool layout(const std::string& view, const std::string& key, const std::string& aspect, LRect& out) {
  for (const std::string& v : {aspect.empty() ? std::string() : view + "." + aspect, view}) {
    if (v.empty()) continue;
    auto a = S.layout.find(v);
    if (a == S.layout.end()) continue;
    auto k = a->second.find(key);
    if (k != a->second.end()) { out = k->second; return true; }
  }
  return false;
}
std::string option(const std::string& section, const std::string& key, const std::string& def) {
  auto a = S.opts.find(section);
  if (a == S.opts.end()) return def;
  auto k = a->second.find(key);
  return k == a->second.end() ? def : k->second;
}
float optionNum(const std::string& section, const std::string& key, float def) {
  std::string v = option(section, key);
  return v.empty() ? def : (float)atof(v.c_str());
}
Col optionColor(const std::string& section, const std::string& key, Col def) {
  Col c;
  return parseColor(option(section, key), c) ? c : def;
}
void setAspect(const std::string& a) { curAspect = a; }
static const std::string* findImg(const std::string& key) {
  for (const std::string& sec : {curView + "." + curAspect, curView, curAspect, std::string()}) {
    if (sec == "." + curAspect) continue;  // no view: skip the empty-view combination
    auto v = S.images.find(sec);
    if (v == S.images.end()) continue;
    auto k = v->second.find(key);
    if (k != v->second.end()) return &k->second;
  }
  return nullptr;
}
std::string image(const std::string& key) {
  const std::string* p = findImg(key);
  return p ? *p : std::string();
}
int imageNum(const std::string& key, int def) {
  const std::string* p = findImg(key);
  return p ? atoi(p->c_str()) : def;
}
const std::vector<FontSet>& fontSets() { return S.sets; }
const std::string& assetsDir() { return S.assets; }
const std::string& name() { return S.name; }

}  // namespace theme
}  // namespace dav
