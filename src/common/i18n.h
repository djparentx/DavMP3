// Translations. Text in the code is English and doubles as the lookup key; the
// catalogue assets/lang/<code>.tsv maps "English<TAB>translation" per line.
// A missing catalogue or a missing key simply shows the English text.
#pragma once
#include <initializer_list>
#include <string>
#include <vector>

namespace dav {
namespace i18n {

struct Lang {
  const char* code;    // folder name used by EmulationStation (and the catalogue file name)
  const char* native;  // name of the language in itself
};
const std::vector<Lang>& languages();  // first entry is English ("en")

// setting: "auto" or a code from languages(). Returns the code actually in use.
std::string setLanguage(const std::string& setting, const std::string& assetDir);
std::string current();
std::string nativeName(const std::string& code);

// "auto": EmulationStation's Language setting, then LANG, else English.
std::string detect();
std::string codeFromEs(const std::string& esValue);     // "ua" -> "uk"; unknown -> "en"
std::string codeFromLocale(const std::string& locale);  // "pt_BR.UTF-8" -> "br"

bool loadCatalog(const std::string& path);  // replaces the active catalogue
void clearCatalog();

std::string tr(const std::string& s);
// Translated text with {1}, {2} ... replaced by the arguments.
std::string f(const std::string& key, std::initializer_list<std::string> args);

}  // namespace i18n
}  // namespace dav
