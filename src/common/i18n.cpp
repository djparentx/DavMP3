#include "common/i18n.h"

#include <cstdlib>
#include <fstream>
#include <unordered_map>

namespace dav {
namespace i18n {

static std::unordered_map<std::string, std::string> g_cat;
static std::string g_cur = "en";

const std::vector<Lang>& languages() {
  static const std::vector<Lang> v = {
      {"en", "English"},     {"br", "Português (Brasil)"}, {"de", "Deutsch"},  {"el", "Ελληνικά"},
      {"es", "Español"},     {"fr", "Français"},           {"it", "Italiano"}, {"ja", "日本語"},
      {"ko", "한국어"},      {"pl", "Polski"},             {"pt", "Português"}, {"ru", "Русский"},
      {"sv", "Svenska"},     {"uk", "Українська"},         {"vi", "Tiếng Việt"}, {"zh-CN", "简体中文"},
      {"zh-TW", "繁體中文"}};
  return v;
}

static bool known(const std::string& c) {
  for (auto& l : languages())
    if (c == l.code) return true;
  return false;
}

std::string nativeName(const std::string& code) {
  for (auto& l : languages())
    if (code == l.code) return l.native;
  return "English";
}

std::string codeFromEs(const std::string& v) {
  if (v == "ua") return "uk";
  return known(v) ? v : "en";
}

std::string codeFromLocale(const std::string& loc) {
  std::string l = loc.substr(0, loc.find_first_of(".@"));
  std::string lang = l.substr(0, l.find('_')), reg = l.find('_') == std::string::npos ? "" : l.substr(l.find('_') + 1);
  if (lang == "pt") return reg == "BR" ? "br" : "pt";
  if (lang == "zh") return (reg == "TW" || reg == "HK" || reg == "MO") ? "zh-TW" : "zh-CN";
  if (lang == "ua") return "uk";
  return known(lang) ? lang : "en";
}

static std::string esLanguage() {
  std::vector<std::string> paths;
  if (const char* h = getenv("HOME")) paths.push_back(std::string(h) + "/.emulationstation/es_settings.cfg");
  paths.push_back("/home/ark/.emulationstation/es_settings.cfg");
  for (auto& p : paths) {
    std::ifstream in(p);
    std::string line;
    while (std::getline(in, line)) {
      size_t a = line.find("name=\"Language\"");
      if (a == std::string::npos) continue;
      size_t v = line.find("value=\"", a);
      if (v == std::string::npos) continue;
      v += 7;
      size_t e = line.find('"', v);
      if (e != std::string::npos) return line.substr(v, e - v);
    }
  }
  return "";
}

std::string detect() {
  std::string es = esLanguage();
  if (!es.empty()) return codeFromEs(es);
  for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* v = getenv(var);
    if (v && *v && std::string(v) != "C" && std::string(v) != "POSIX") return codeFromLocale(v);
  }
  return "en";
}

void clearCatalog() { g_cat.clear(); }

bool loadCatalog(const std::string& path) {
  std::ifstream in(path);
  if (!in) return false;
  std::unordered_map<std::string, std::string> m;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    size_t t = line.find('\t');
    if (t == std::string::npos || t + 1 >= line.size()) continue;
    m[line.substr(0, t)] = line.substr(t + 1);
  }
  g_cat.swap(m);
  return true;
}

std::string setLanguage(const std::string& setting, const std::string& assetDir) {
  std::string code = setting == "auto" || !known(setting) ? detect() : setting;
  clearCatalog();
  g_cur = "en";
  if (code != "en" && loadCatalog(assetDir + "/lang/" + code + ".tsv")) g_cur = code;
  return g_cur;
}

std::string current() { return g_cur; }

std::string tr(const std::string& s) {
  if (g_cat.empty()) return s;
  auto it = g_cat.find(s);
  return it == g_cat.end() ? s : it->second;
}

std::string f(const std::string& key, std::initializer_list<std::string> args) {
  std::string out = tr(key);
  int n = 1;
  for (const std::string& a : args) {
    std::string tag = "{" + std::to_string(n++) + "}";
    for (size_t p = out.find(tag); p != std::string::npos; p = out.find(tag, p + a.size())) out.replace(p, tag.size(), a);
  }
  return out;
}

}  // namespace i18n
}  // namespace dav
