#include "common/esinput.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace dav {

static std::string lower(std::string s) {
  for (auto& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}

// Value of attr="..." inside one tag text ("" if absent).
static std::string attr(const std::string& tag, const std::string& name) {
  size_t p = tag.find(name + "=\"");
  if (p == std::string::npos) return "";
  p += name.size() + 2;
  size_t e = tag.find('"', p);
  return e == std::string::npos ? "" : tag.substr(p, e - p);
}

bool findEsInput(const std::string& xml, const std::vector<std::pair<std::string, std::string>>& pads, EsPad& out) {
  static const std::map<std::string, std::string> names = {
      {"a", "a"},           {"b", "b"},           {"x", "x"},         {"y", "y"},
      {"leftshoulder", "l1"}, {"rightshoulder", "r1"}, {"lefttrigger", "l2"}, {"righttrigger", "r2"},
      {"up", "up"},         {"down", "down"},     {"left", "left"},   {"right", "right"},
      {"select", "select"}, {"start", "start"},   {"leftthumb", "l3"}, {"rightthumb", "r3"}};
  struct Cfg { std::string name, guid; size_t from, to; };
  std::vector<Cfg> cfgs;
  for (size_t p = xml.find("<inputConfig"); p != std::string::npos; p = xml.find("<inputConfig", p + 1)) {
    size_t te = xml.find('>', p);
    size_t end = xml.find("</inputConfig>", p);
    if (te == std::string::npos) break;
    std::string tag = xml.substr(p, te - p);
    if (attr(tag, "type") != "joystick") continue;
    cfgs.push_back({attr(tag, "deviceName"), lower(attr(tag, "deviceGUID")), te, end == std::string::npos ? xml.size() : end});
  }
  const Cfg* pick = nullptr;
  for (auto& c : cfgs)
    for (auto& pd : pads)
      if (!pick && !c.guid.empty() && c.guid == lower(pd.second)) pick = &c;
  for (auto& c : cfgs)
    for (auto& pd : pads)
      if (!pick && !c.name.empty() && c.name == pd.first) pick = &c;
  if (!pick) return false;
  EsPad r;
  for (size_t p = xml.find("<input ", pick->from); p != std::string::npos && p < pick->to; p = xml.find("<input ", p + 1)) {
    size_t te = xml.find('>', p);
    if (te == std::string::npos) break;
    std::string tag = xml.substr(p, te - p), n = attr(tag, "name"), ty = attr(tag, "type"), id = attr(tag, "id");
    if (id.empty()) continue;
    int v = atoi(id.c_str());
    if (ty == "button") {
      auto it = names.find(n);
      if (it != names.end()) r.buttons[it->second] = v;
    } else if (ty == "axis") {
      if (n == "leftanalogleft") r.axLX = v;
      else if (n == "rightanalogup") r.axRY = v;
    }
  }
  out = r;
  return true;
}

}  // namespace dav
