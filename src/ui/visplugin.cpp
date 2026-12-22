#include "ui/visplugin.h"

#include <SDL_image.h>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <sys/stat.h>

namespace dav {

namespace {
constexpr size_t kMemLimit = 96u << 20;      // a script may use at most this much memory
constexpr int kInstrLimit = 4000000;         // VM instructions per call into the script (about 20 ms of work or more)
constexpr size_t kTextCacheMax = 64;

uint32_t nextCp(const std::string& s, size_t& i) {
  unsigned char c = (unsigned char)s[i++];
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
  uint32_t cp = c & (0x3F >> n);
  while (n-- > 0 && i < s.size()) cp = (cp << 6) | ((unsigned char)s[i++] & 0x3F);
  return cp;
}

Uint8 clamp8(lua_Integer v) { return (Uint8)std::max<lua_Integer>(0, std::min<lua_Integer>(255, v)); }
}  // namespace

std::vector<std::string> findVisPlugins(const std::vector<std::string>& roots) {
  std::vector<std::string> out;
  for (auto& root : roots) {
    DIR* d = opendir(root.c_str());
    if (!d) continue;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) {
      std::string n = e->d_name;
      if (n == "." || n == "..") continue;
      struct stat st;
      if (stat((root + "/" + n + "/plugin.lua").c_str(), &st) == 0) names.push_back(n);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (auto& n : names) out.push_back(root + "/" + n);
  }
  return out;
}

// ------------------------------------------------------------------ the `dav` API seen by scripts
struct LuaApi {
  static VisPlugin* self(lua_State* L) { return *(VisPlugin**)lua_getextraspace(L); }
  static SDL_Renderer* ren(lua_State* L) {
    VisPlugin* p = self(L);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");  // smooth scaling for the textures created next
    return p->g_ ? p->g_->ren() : nullptr;
  }
  static SDL_Rect rect(lua_State* L, int i) {
    return SDL_Rect{(int)luaL_checkinteger(L, i), (int)luaL_checkinteger(L, i + 1), (int)luaL_checkinteger(L, i + 2),
                    (int)luaL_checkinteger(L, i + 3)};
  }

  static int log(lua_State* L) {
    logf("visualizer %s: %s", self(L)->name_.c_str(), luaL_checkstring(L, 1));
    return 0;
  }

  // dav.exists(file) -> true when the file exists in the plugin folder (to find optional files, such as font1.ttf / font1.otf)
  static int exists(lua_State* L) {
    const std::string rel = luaL_checkstring(L, 1);
    struct stat st;
    lua_pushboolean(L, VisPlugin::safePath(rel) && stat((self(L)->dir_ + "/" + rel).c_str(), &st) == 0 && S_ISREG(st.st_mode));
    return 1;
  }

  // dav.image(file) -> id, w, h (nil when it cannot be loaded). Loaded once; ids stay valid.
  static int image(lua_State* L) {
    VisPlugin* p = self(L);
    const std::string rel = luaL_checkstring(L, 1);
    auto it = p->imgByPath_.find(rel);
    if (it == p->imgByPath_.end()) {
      VisPlugin::Img im;
      if (ren(L) && VisPlugin::safePath(rel)) {
        if (SDL_Surface* s = IMG_Load((p->dir_ + "/" + rel).c_str())) {
          im.t = SDL_CreateTextureFromSurface(ren(L), s);
          im.w = s->w;
          im.h = s->h;
          SDL_FreeSurface(s);
          if (im.t) SDL_SetTextureBlendMode(im.t, SDL_BLENDMODE_BLEND);
        } else {
          logf("visualizer %s: cannot load %s: %s", p->name_.c_str(), rel.c_str(), IMG_GetError());
        }
      }
      if (!im.t && !ren(L)) return 0;  // no renderer yet (script top level): try again later
      p->imgs_.push_back(im);
      it = p->imgByPath_.emplace(rel, (int)p->imgs_.size()).first;
    }
    const auto& im = p->imgs_[(size_t)it->second - 1];
    if (!im.t) return 0;
    lua_pushinteger(L, it->second);
    lua_pushinteger(L, im.w);
    lua_pushinteger(L, im.h);
    return 3;
  }

  // dav.draw(id, x, y, w, h [, alpha 0-255, r, g, b, add])
  static int draw(lua_State* L) {
    VisPlugin* p = self(L);
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 1 || id > (lua_Integer)p->imgs_.size() || !p->imgs_[(size_t)id - 1].t || !ren(L)) return 0;
    SDL_Texture* t = p->imgs_[(size_t)id - 1].t;
    SDL_Rect d = rect(L, 2);
    SDL_SetTextureAlphaMod(t, clamp8(luaL_optinteger(L, 6, 255)));
    SDL_SetTextureColorMod(t, clamp8(luaL_optinteger(L, 7, 255)), clamp8(luaL_optinteger(L, 8, 255)), clamp8(luaL_optinteger(L, 9, 255)));
    SDL_SetTextureBlendMode(t, lua_toboolean(L, 10) ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    SDL_RenderCopy(ren(L), t, nullptr, &d);
    SDL_SetTextureAlphaMod(t, 255);
    SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return 0;
  }

  // dav.animation(file) -> id, w, h, total_ms  (GIF or other animated image; decoded once)
  static int animation(lua_State* L) {
    VisPlugin* p = self(L);
    const std::string rel = luaL_checkstring(L, 1);
    auto it = p->animByPath_.find(rel);
    if (it == p->animByPath_.end()) {
      if (!ren(L)) return 0;
      VisPlugin::Anim a;
      if (VisPlugin::safePath(rel)) {
        if (IMG_Animation* an = IMG_LoadAnimation((p->dir_ + "/" + rel).c_str())) {
          a.w = an->w;
          a.h = an->h;
          a.total = 0;
          for (int i = 0; i < an->count; i++) {
            SDL_Texture* t = SDL_CreateTextureFromSurface(ren(L), an->frames[i]);
            if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            a.frames.push_back(t);
            a.delays.push_back(std::max(20, an->delays[i]));
            a.total += a.delays.back();
          }
          a.total = std::max(1, a.total);
          IMG_FreeAnimation(an);
        } else {
          logf("visualizer %s: cannot load %s: %s", p->name_.c_str(), rel.c_str(), IMG_GetError());
        }
      }
      p->anims_.push_back(a);
      it = p->animByPath_.emplace(rel, (int)p->anims_.size()).first;
    }
    const auto& a = p->anims_[(size_t)it->second - 1];
    if (a.frames.empty()) return 0;
    lua_pushinteger(L, it->second);
    lua_pushinteger(L, a.w);
    lua_pushinteger(L, a.h);
    lua_pushinteger(L, a.total);
    return 4;
  }

  // dav.animation_draw(id, t_ms, x, y, w, h): the frame shown at time t (wraps around the total length)
  static int animationDraw(lua_State* L) {
    VisPlugin* p = self(L);
    const lua_Integer id = luaL_checkinteger(L, 1);
    if (id < 1 || id > (lua_Integer)p->anims_.size() || !ren(L)) return 0;
    const auto& a = p->anims_[(size_t)id - 1];
    int t = (int)std::fmod(std::fmod(luaL_checknumber(L, 2), a.total) + a.total, a.total), fi = 0;
    while (fi + 1 < (int)a.frames.size() && t >= a.delays[(size_t)fi]) t -= a.delays[(size_t)fi++];
    SDL_Rect d = rect(L, 3);
    if (a.frames[(size_t)fi]) SDL_RenderCopy(ren(L), a.frames[(size_t)fi], nullptr, &d);
    return 0;
  }

  static int fill(lua_State* L) {
    VisPlugin* p = self(L);
    if (!p->g_) return 0;
    const SDL_Rect r = rect(L, 1);
    p->g_->fill({r.x, r.y, r.w, r.h}, Col{clamp8(luaL_checkinteger(L, 5)), clamp8(luaL_checkinteger(L, 6)), clamp8(luaL_checkinteger(L, 7)), clamp8(luaL_optinteger(L, 8, 255))});
    return 0;
  }

  // dav.rrect(x, y, w, h, radius, r, g, b [, a])
  static int rrect(lua_State* L) {
    VisPlugin* p = self(L);
    if (!p->g_) return 0;
    const SDL_Rect r = rect(L, 1);
    p->g_->rrect({r.x, r.y, r.w, r.h}, (int)luaL_checkinteger(L, 5),
                 Col{clamp8(luaL_checkinteger(L, 6)), clamp8(luaL_checkinteger(L, 7)), clamp8(luaL_checkinteger(L, 8)), clamp8(luaL_optinteger(L, 9, 255))});
    return 0;
  }

  static int clip(lua_State* L) {
    VisPlugin* p = self(L);
    if (!p->g_) return 0;
    const SDL_Rect r = rect(L, 1);
    p->g_->clip({r.x, r.y, r.w, r.h});
    return 0;
  }
  static int unclip(lua_State* L) {
    if (VisPlugin* p = self(L)) if (p->g_) p->g_->unclip();
    return 0;
  }

  // dav.glow(kind, x, y, w, h, r, g, b, a): soft light added to what is behind. kind 1 = round, 2 = square.
  static int glow(lua_State* L) {
    VisPlugin* p = self(L);
    SDL_Renderer* rn = ren(L);
    if (!rn) return 0;
    const int kind = (int)luaL_checkinteger(L, 1);
    SDL_Texture*& t = kind == 1 ? p->roundGlow_ : p->squareGlow_;
    if (!t) {
      const int N = kind == 1 ? 96 : 64, in = 20;
      SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
      if (!s) return 0;
      for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
          float a;
          if (kind == 1) {
            const float d = std::sqrt((x + .5f - N / 2.f) * (x + .5f - N / 2.f) + (y + .5f - N / 2.f) * (y + .5f - N / 2.f)) / (N / 2.f);
            a = d >= 1.f ? 0.f : std::pow(1.f - d, 2.2f);
          } else {
            const float dx = (float)std::max(0, std::max(in - x, x - (N - 1 - in))), dy = (float)std::max(0, std::max(in - y, y - (N - 1 - in)));
            const float d = std::sqrt(dx * dx + dy * dy) / (float)(N / 2 - in);
            a = d >= 1.f ? 0.f : (1.f - d) * (1.f - d);
          }
          Uint8* px = (Uint8*)s->pixels + y * s->pitch + x * 4;
          px[0] = px[1] = px[2] = 255;
          px[3] = (Uint8)(a * 255);
        }
      t = SDL_CreateTextureFromSurface(rn, s);
      SDL_FreeSurface(s);
      if (!t) return 0;
      SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
    }
    SDL_Rect d = rect(L, 2);
    SDL_SetTextureColorMod(t, clamp8(luaL_checkinteger(L, 6)), clamp8(luaL_checkinteger(L, 7)), clamp8(luaL_checkinteger(L, 8)));
    SDL_SetTextureAlphaMod(t, clamp8(luaL_optinteger(L, 9, 255)));
    SDL_RenderCopy(rn, t, nullptr, &d);
    return 0;
  }

  // dav.font(file, size) -> id (nil when it cannot be opened)
  static int font(lua_State* L) {
    VisPlugin* p = self(L);
    const std::string rel = luaL_checkstring(L, 1);
    const int size = std::max(6, std::min(400, (int)luaL_checkinteger(L, 2)));
    auto key = std::make_pair(rel, size);
    auto it = p->fontByKey_.find(key);
    if (it == p->fontByKey_.end()) {
      TTF_Font* f = VisPlugin::safePath(rel) ? TTF_OpenFont((p->dir_ + "/" + rel).c_str(), size) : nullptr;
      if (!f) { logf("visualizer %s: cannot open font %s", p->name_.c_str(), rel.c_str()); return 0; }
      p->fonts_.push_back(f);
      it = p->fontByKey_.emplace(key, (int)p->fonts_.size()).first;
    }
    lua_pushinteger(L, it->second);
    return 1;
  }
  static TTF_Font* fontArg(lua_State* L, int i) {
    VisPlugin* p = self(L);
    const lua_Integer id = luaL_checkinteger(L, i);
    return id >= 1 && id <= (lua_Integer)p->fonts_.size() ? p->fonts_[(size_t)id - 1] : nullptr;
  }
  // dav.text_size(font, text) -> w, h
  static int textSize(lua_State* L) {
    TTF_Font* f = fontArg(L, 1);
    int w = 0, h = 0;
    if (f) TTF_SizeUTF8(f, luaL_checkstring(L, 2), &w, &h);
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
  }
  // dav.has_glyphs(font, text) -> true when the font can draw every character
  static int hasGlyphs(lua_State* L) {
    TTF_Font* f = fontArg(L, 1);
    const std::string s = luaL_checkstring(L, 2);
    bool all = f != nullptr;
    for (size_t i = 0; all && i < s.size();) if (!TTF_GlyphIsProvided32(f, nextCp(s, i))) all = false;
    lua_pushboolean(L, all);
    return 1;
  }
  // dav.text(font, text, x, y, r, g, b [, a]): top-left corner at x, y. Returns w, h.
  static int text(lua_State* L) {
    VisPlugin* p = self(L);
    TTF_Font* f = fontArg(L, 1);
    const std::string s = luaL_checkstring(L, 2);
    if (!f || s.empty() || !ren(L)) return 0;
    const Uint8 r = clamp8(luaL_checkinteger(L, 5)), g = clamp8(luaL_checkinteger(L, 6)), b = clamp8(luaL_checkinteger(L, 7));
    char key[32];
    snprintf(key, sizeof key, "%d|%02x%02x%02x|", (int)luaL_checkinteger(L, 1), r, g, b);
    const std::string k = std::string(key) + s;
    auto it = p->texts_.find(k);
    if (it == p->texts_.end()) {
      if (p->texts_.size() >= kTextCacheMax) {
        for (auto& kv : p->texts_) if (kv.second.t) SDL_DestroyTexture(kv.second.t);
        p->texts_.clear();
      }
      VisPlugin::TextTex tt;
      if (SDL_Surface* sf = TTF_RenderUTF8_Blended(f, s.c_str(), SDL_Color{r, g, b, 255})) {
        tt.t = SDL_CreateTextureFromSurface(ren(L), sf);
        tt.w = sf->w;
        tt.h = sf->h;
        SDL_FreeSurface(sf);
      }
      it = p->texts_.emplace(k, tt).first;
    }
    const auto& tt = it->second;
    if (!tt.t) return 0;
    SDL_SetTextureAlphaMod(tt.t, clamp8(luaL_optinteger(L, 8, 255)));
    SDL_Rect d{(int)luaL_checkinteger(L, 3), (int)luaL_checkinteger(L, 4), tt.w, tt.h};
    SDL_RenderCopy(ren(L), tt.t, nullptr, &d);
    lua_pushinteger(L, tt.w);
    lua_pushinteger(L, tt.h);
    return 2;
  }
  // dav.ui_text(text, x, y, w, h, r, g, b): the player's own font, centred in the rectangle and shortened to fit
  // (for characters a plugin's font does not have, such as Chinese or Japanese).
  static int uiText(lua_State* L) {
    VisPlugin* p = self(L);
    if (!p->g_) return 0;
    const std::string s = luaL_checkstring(L, 1);
    const SDL_Rect r = rect(L, 2);
    Gfx& g = *p->g_;
    g.textCenter(g.fit(s, Font::List, r.w), r.x + r.w / 2, r.y + r.h / 2 - g.fontH(Font::List) / 2, Font::List,
                 Col{clamp8(luaL_checkinteger(L, 6)), clamp8(luaL_checkinteger(L, 7)), clamp8(luaL_checkinteger(L, 8))});
    return 0;
  }
};

// ------------------------------------------------------------------ host
void* VisPlugin::alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
  size_t* used = (size_t*)ud;
  if (!ptr) osize = 0;
  if (nsize == 0) {
    if (ptr) { *used -= osize; free(ptr); }
    return nullptr;
  }
  if (*used - osize + nsize > kMemLimit) return nullptr;
  void* n = realloc(ptr, nsize);
  if (n) *used = *used - osize + nsize;
  return n;
}

bool VisPlugin::safePath(const std::string& rel) {
  if (rel.empty() || rel[0] == '/' || rel.find('\\') != std::string::npos) return false;
  size_t i = 0;
  while (i <= rel.size()) {  // no ".." component
    size_t j = rel.find('/', i);
    if (j == std::string::npos) j = rel.size();
    if (rel.compare(i, j - i, "..") == 0) return false;
    i = j + 1;
  }
  return true;
}

VisPlugin::~VisPlugin() {
  if (L_) lua_close(L_);
  for (auto& a : anims_) for (auto* t : a.frames) if (t) SDL_DestroyTexture(t);
  for (auto& i : imgs_) if (i.t) SDL_DestroyTexture(i.t);
  for (auto& kv : texts_) if (kv.second.t) SDL_DestroyTexture(kv.second.t);
  if (roundGlow_) SDL_DestroyTexture(roundGlow_);
  if (squareGlow_) SDL_DestroyTexture(squareGlow_);
  for (auto* f : fonts_) if (f) TTF_CloseFont(f);
}

static void instrHook(lua_State* L, lua_Debug*) { luaL_error(L, "script ran too long"); }

void VisPlugin::fail(const char* what) {
  const char* m = lua_gettop(L_) > 0 && lua_isstring(L_, -1) ? lua_tostring(L_, -1) : "?";
  logf("visualizer %s: %s: %s (plugin switched off)", name_.c_str(), what, m);
  lua_settop(L_, 0);
  failed_ = true;
}

bool VisPlugin::open(const std::string& dir) {
  dir_ = dir;
  name_ = dir.substr(dir.find_last_of('/') + 1);  // until the script says its name: the folder name, for the log
  const std::string script = "plugin.lua";
  FILE* f = fopen((dir + "/" + script).c_str(), "rb");
  if (!f) { logf("visualizer %s: no script %s", name_.c_str(), script.c_str()); return false; }
  std::string code;
  char buf[8192];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, f)) > 0) code.append(buf, n);
  fclose(f);

  L_ = lua_newstate(alloc, &memUsed_);
  if (!L_) return false;
  *(VisPlugin**)lua_getextraspace(L_) = this;
  // Only the safe libraries are opened; the script sees a private environment table built from them plus `dav`.
  luaL_requiref(L_, "_G", luaopen_base, 1);
  luaL_requiref(L_, "string", luaopen_string, 1);
  luaL_requiref(L_, "table", luaopen_table, 1);
  luaL_requiref(L_, "math", luaopen_math, 1);
  luaL_requiref(L_, "utf8", luaopen_utf8, 1);
  lua_settop(L_, 0);
  lua_newtable(L_);  // env
  static const char* kBase[] = {"assert", "error", "ipairs", "pairs", "next", "pcall", "xpcall", "select", "tonumber", "tostring", "type",
                                "rawget", "rawset", "rawequal", "rawlen", "setmetatable", "getmetatable"};
  for (const char* b : kBase) { lua_getglobal(L_, b); lua_setfield(L_, -2, b); }
  for (const char* lib : {"string", "table", "math", "utf8"}) { lua_getglobal(L_, lib); lua_setfield(L_, -2, lib); }
  lua_getglobal(L_, "table");
  lua_getfield(L_, -1, "unpack");
  lua_setfield(L_, -3, "unpack");
  lua_pop(L_, 1);
  lua_newtable(L_);  // dav
  static const luaL_Reg api[] = {{"log", LuaApi::log}, {"exists", LuaApi::exists}, {"image", LuaApi::image}, {"draw", LuaApi::draw},
                                 {"animation", LuaApi::animation}, {"animation_draw", LuaApi::animationDraw}, {"fill", LuaApi::fill},
                                 {"rrect", LuaApi::rrect}, {"clip", LuaApi::clip}, {"unclip", LuaApi::unclip}, {"glow", LuaApi::glow},
                                 {"font", LuaApi::font}, {"text_size", LuaApi::textSize}, {"has_glyphs", LuaApi::hasGlyphs},
                                 {"text", LuaApi::text}, {"ui_text", LuaApi::uiText}, {nullptr, nullptr}};
  luaL_setfuncs(L_, api, 0);
  lua_setfield(L_, -2, "dav");
  // stack: env
  if (luaL_loadbufferx(L_, code.data(), code.size(), ("@" + script).c_str(), "bt") != LUA_OK) { fail("cannot load script"); return false; }
  lua_pushvalue(L_, -2);
  lua_setupvalue(L_, -2, 1);  // _ENV of the chunk = env
  lua_sethook(L_, instrHook, LUA_MASKCOUNT, kInstrLimit);
  const int rc = lua_pcall(L_, 0, 1, 0);
  lua_sethook(L_, nullptr, 0, 0);
  if (rc != LUA_OK) { fail("script error"); return false; }
  if (!lua_istable(L_, -1)) { lua_pushstring(L_, "the script must return a table"); fail("bad script"); return false; }
  lua_setfield(L_, LUA_REGISTRYINDEX, "dav.plugin");
  lua_settop(L_, 0);

  lua_getfield(L_, LUA_REGISTRYINDEX, "dav.plugin");
  lua_getfield(L_, -1, "name");
  if (lua_isstring(L_, -1) && *lua_tostring(L_, -1)) name_ = lua_tostring(L_, -1);
  else { lua_pushstring(L_, "the script's table has no name"); fail("bad script"); return false; }
  lua_pop(L_, 1);
  lua_getfield(L_, -1, "draw");
  const bool hasDraw = lua_isfunction(L_, -1);
  lua_pop(L_, 1);
  if (!hasDraw) { lua_pushstring(L_, "the script has no draw function"); fail("bad script"); return false; }
  lua_getfield(L_, -1, "options");
  if (lua_istable(L_, -1)) {
    for (lua_Integer i = 1; i <= (lua_Integer)lua_rawlen(L_, -1); i++) {
      lua_rawgeti(L_, -1, i);
      Option o;
      lua_getfield(L_, -1, "key");   if (lua_isstring(L_, -1)) o.key = lua_tostring(L_, -1);   lua_pop(L_, 1);
      lua_getfield(L_, -1, "title"); if (lua_isstring(L_, -1)) o.title = lua_tostring(L_, -1); lua_pop(L_, 1);
      lua_getfield(L_, -1, "icon");  if (lua_isstring(L_, -1)) o.icon = lua_tostring(L_, -1);  lua_pop(L_, 1);
      lua_getfield(L_, -1, "values");
      if (lua_istable(L_, -1))
        for (lua_Integer k = 1; k <= (lua_Integer)lua_rawlen(L_, -1); k++) {
          lua_rawgeti(L_, -1, k);
          if (lua_isstring(L_, -1)) o.values.push_back(lua_tostring(L_, -1));
          lua_pop(L_, 1);
        }
      lua_pop(L_, 2);  // values, option
      if (!o.key.empty() && o.values.size() > 1) { if (o.title.empty()) o.title = o.key; opts_.push_back(o); }
    }
  }
  lua_pop(L_, 1);
  lua_getfield(L_, -1, "buttons");
  if (lua_istable(L_, -1))
    for (lua_Integer i = 1; i <= (lua_Integer)lua_rawlen(L_, -1); i++) {
      lua_rawgeti(L_, -1, i);
      if (lua_isstring(L_, -1)) buttons_.push_back(lua_tostring(L_, -1));
      lua_pop(L_, 1);
    }
  lua_pop(L_, 1);
  lua_getfield(L_, -1, "default_focus");
  defFocus_ = lua_isinteger(L_, -1) ? (int)lua_tointeger(L_, -1) - 1 : 0;  // 1-based in the script
  lua_pop(L_, 1);
  auto num = [&](const char* key, int def, int lo, int hi) {  // optional number from the returned table, kept inside a sane range
    lua_getfield(L_, -1, key);
    int v = lua_isnumber(L_, -1) ? (int)lua_tonumber(L_, -1) : def;
    lua_pop(L_, 1);
    return std::max(lo, std::min(hi, v));
  };
  seek_.stepMs = num("seek_step_ms", 1000, 100, 60000);
  seek_.rampMs = num("seek_ramp_ms", 1500, 0, 20000);
  seek_.maxMs = std::max(seek_.stepMs, num("seek_max_ms", 60000, 100, 600000));
  seek_.delayMs = num("seek_delay_ms", 380, 0, 5000);
  seek_.rateMs = num("seek_rate_ms", 80, 20, 2000);
  lua_pop(L_, 1);  // the returned table
  if (!buttons_.empty()) defFocus_ = std::max(0, std::min(defFocus_, (int)buttons_.size() - 1));
  return true;
}

void VisPlugin::pushOptions() {
  lua_State* L = L_;
  lua_createtable(L, 0, (int)opts_.size());
  for (const auto& o : opts_) {  // the chosen value of each option; the first value when unset or unknown
    auto it = optVal_.find(o.key);
    std::string v = o.values[0];
    if (it != optVal_.end() && std::find(o.values.begin(), o.values.end(), it->second) != o.values.end()) v = it->second;
    lua_pushstring(L, v.c_str());
    lua_setfield(L, -2, o.key.c_str());
  }
}

// The table handed to draw() / draw_bar(); rebuilt on every call.
void VisPlugin::pushCtx(R box, int left, int right, int64_t now) {
  lua_State* L = L_;
  lua_createtable(L, 0, 20);
  auto num = [&](const char* k, lua_Integer v) { lua_pushinteger(L, v); lua_setfield(L, -2, k); };
  auto str = [&](const char* k, const std::string& v) { lua_pushstring(L, v.c_str()); lua_setfield(L, -2, k); };
  num("x", box.x); num("y", box.y); num("w", box.w); num("h", box.h);
  num("left", left); num("right", right); num("now", now);
  if (focus_ >= 0) num("focus", focus_ + 1);  // 1-based like the script's button list
  lua_pushnumber(L, spin_); lua_setfield(L, -2, "spin");
  lua_pushboolean(L, playing_); lua_setfield(L, -2, "playing");
  lua_pushboolean(L, pastel_); lua_setfield(L, -2, "pastel");
  str("artist", track_.artist); str("title", track_.title); str("source", track_.source);
  pushOptions();
  lua_setfield(L, -2, "options");
}

bool VisPlugin::call(const char* fn, int nargs, int nres) {
  lua_sethook(L_, instrHook, LUA_MASKCOUNT, kInstrLimit);
  const int rc = lua_pcall(L_, nargs, nres, 0);
  lua_sethook(L_, nullptr, 0, 0);
  if (rc != LUA_OK) { fail(fn); return false; }
  return true;
}

void VisPlugin::draw(Gfx& g, R box, const Track& t, float spin, bool playing, int left, int right, int focus, int64_t now) {
  if (!ok()) return;
  g_ = &g;
  track_ = t;
  spin_ = spin;
  playing_ = playing;
  focus_ = focus;
  lua_getfield(L_, LUA_REGISTRYINDEX, "dav.plugin");
  lua_getfield(L_, -1, "draw");
  lua_remove(L_, -2);
  pushCtx(box, left, right, now);
  call("draw", 1, 0);
  g_ = nullptr;
}

void VisPlugin::opened() {
  if (!ok()) return;
  lua_getfield(L_, LUA_REGISTRYINDEX, "dav.plugin");
  lua_getfield(L_, -1, "on_open");
  lua_remove(L_, -2);
  if (lua_isfunction(L_, -1)) { pushOptions(); call("on_open", 1, 0); }
  else lua_pop(L_, 1);
}

bool VisPlugin::drawBar(Gfx& g, R box, int left, int right, int64_t now) {
  if (!ok()) return false;
  g_ = &g;
  lua_getfield(L_, LUA_REGISTRYINDEX, "dav.plugin");
  lua_getfield(L_, -1, "draw_bar");
  lua_remove(L_, -2);
  bool drawn = false;
  if (lua_isfunction(L_, -1)) {
    pushCtx(box, left, right, now);
    if (call("draw_bar", 1, 1)) { drawn = lua_toboolean(L_, -1); lua_pop(L_, 1); }
  } else {
    lua_pop(L_, 1);
  }
  g_ = nullptr;
  return drawn;
}

}  // namespace dav
