// Dialog overlays: on-screen keyboard (text input) and yes/no confirmation.
#include <algorithm>

#include "common/i18n.h"
#include "ui/app.h"

namespace dav {

namespace {

class TextInput : public Screen {
 public:
  TextInput(std::string title, std::string initial, bool digits, std::function<void(App&, const std::string&)> done)
      : title_(std::move(title)), text_(std::move(initial)), digits_(digits), done_(std::move(done)) {
    rows_ = digits ? std::vector<std::string>{"1234567890"}
                   : std::vector<std::string>{"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._/"};
  }
  bool overlay() const override { return true; }

  // action row: Shift, Space, Del, OK (digits: Del, OK)
  std::vector<std::string> actions() const {
    return digits_ ? std::vector<std::string>{"Del", "OK"} : std::vector<std::string>{"Shift", "Space", "Del", "OK"};
  }

  std::string keyAt(int r, int c) const {
    char ch = rows_[(size_t)r][(size_t)c];
    if (shift_ && ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    return std::string(1, ch);
  }

  void draw(App& a) override {
    Gfx& g = a.gfx;
    g.fill({0, 0, g.W, g.H}, Col{0, 0, 0, 150});
    float kw = 66, kh = 62, gap = 8;
    int cols = 10;
    float pw = cols * (kw + gap) + 50, ph = 150 + (float)(rows_.size() + 1) * (kh + gap) + 70;
    float px = (g.dw - pw) / 2, py = (1086 - ph) / 2;
    R panel = g.rect(px, py, pw, ph);
    g.rrectBorder(panel, g.px(14), std::max(2, g.px(4)), theme::popupBorder, theme::bgDeep);
    g.textCenter(title_, panel.cx(), panel.y + g.px(14), Font::BodyBold, theme::text);
    R field = g.rect(px + 25, py + 78, pw - 50, 60);
    g.rrectBorder(field, g.px(8), g.px(3), theme::accent, theme::field);
    std::string shown = text_ + ((nowMs() / 500) % 2 ? "_" : "");
    int maxW = field.w - g.px(30);
    while (g.textW(shown, Font::Body) > maxW && shown.size() > 1) shown.erase(0, 1);
    g.text(shown, field.x + g.px(14), field.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
    float y0 = py + 160;
    for (size_t r = 0; r < rows_.size(); r++)
      for (size_t c = 0; c < rows_[r].size(); c++) {
        R k = g.rect(px + 25 + (float)c * (kw + gap), y0 + (float)r * (kh + gap), kw, kh);
        key(g, k, keyAt((int)r, (int)c), cr_ == (int)r && cc_ == (int)c);
      }
    auto acts = actions();
    float aw = (pw - 50 - gap * (float)(acts.size() - 1)) / (float)acts.size();
    for (size_t i = 0; i < acts.size(); i++) {
      R k = g.rect(px + 25 + (float)i * (aw + gap), y0 + (float)rows_.size() * (kh + gap), aw, kh);
      key(g, k, acts[i] == "Shift" && shift_ ? "SHIFT" : acts[i], cr_ == (int)rows_.size() && cc_ == (int)i);
    }
    g.textCenter(i18n::f("{1} type   {2} delete   {3} space   Start OK   {4} cancel",
                         {a.controls.label(Act::Confirm), a.controls.label(Act::Fav), a.controls.label(Act::Random), a.controls.label(Act::Back)}),
                 panel.cx(), panel.y + panel.h - g.px(48), Font::Small, theme::textDim);
  }

  void key(Gfx& g, R k, const std::string& t, bool sel) {
    g.rrectBorder(k, g.px(8), sel ? g.px(5) : g.px(2), sel ? Col{235, 242, 255} : Col{110, 114, 126}, sel ? theme::sel : theme::btnFill);
    g.textCenter(t, k.cx(), k.cy() - g.fontH(Font::Body) / 2, Font::Body, theme::text);
  }

  void input(App& a, const InputEvent& e) override {
    int nrows = (int)rows_.size();  // action row index == nrows
    auto width = [&](int r) { return r == nrows ? (int)actions().size() : (int)rows_[(size_t)r].size(); };
    switch (e.a) {
      case Act::Up: cr_ = (cr_ + nrows) % (nrows + 1); break;
      case Act::Down: cr_ = (cr_ + 1) % (nrows + 1); break;
      case Act::Left: cc_ = (cc_ + width(cr_) - 1) % width(cr_); break;
      case Act::Right: cc_ = (cc_ + 1) % width(cr_); break;
      case Act::Fav: erase(); break;
      case Act::Random: if (!digits_) type(" "); break;
      case Act::Menu: finish(a); return;
      case Act::Back: a.pop(); return;
      case Act::Confirm:
        if (cr_ < nrows) type(keyAt(cr_, cc_));
        else {
          std::string act = actions()[(size_t)cc_];
          if (act == "Shift") shift_ = !shift_;
          else if (act == "Space") type(" ");
          else if (act == "Del") erase();
          else { finish(a); return; }
        }
        break;
      default: break;
    }
    cc_ = std::min(cc_, width(cr_) - 1);
  }

 private:
  void type(const std::string& s) { if (text_.size() < 64) text_ += s; }
  void erase() {
    while (!text_.empty() && ((unsigned char)text_.back() & 0xC0) == 0x80) text_.pop_back();
    if (!text_.empty()) text_.pop_back();
  }
  void finish(App& a) {
    auto cb = done_;
    std::string t = trim(text_);
    a.pop();
    if (cb) cb(a, t);
  }
  std::string title_, text_;
  bool digits_, shift_ = false;
  std::function<void(App&, const std::string&)> done_;
  std::vector<std::string> rows_;
  int cr_ = digits_ ? 0 : 1, cc_ = 0;
};

class Confirm : public Screen {
 public:
  Confirm(std::string m, std::function<void(App&)> y) : msg_(std::move(m)), yes_(std::move(y)) {}
  bool overlay() const override { return true; }
  void draw(App& a) override {
    Gfx& g = a.gfx;
    g.fill({0, 0, g.W, g.H}, Col{0, 0, 0, 150});
    R p = g.rect((g.dw - 760) / 2.f, 380, 760, 260);
    g.rrectBorder(p, g.px(14), std::max(2, g.px(4)), theme::popupBorder, theme::bgDeep);
    g.textCenter(g.fit(msg_, Font::Body, p.w - g.px(60)), p.cx(), p.y + g.px(60), Font::Body, theme::text);
    std::string yes = i18n::f("{1} Yes", {a.controls.label(Act::Confirm)}), no = i18n::f("{1} No", {a.controls.label(Act::Back)});
    g.textCenter(yes, p.cx() - g.px(150), p.y + g.px(160), Font::BodyBold, theme::accent);
    g.textCenter(no, p.cx() + g.px(150), p.y + g.px(160), Font::BodyBold, theme::text);
  }
  void input(App& a, const InputEvent& e) override {
    if (e.a == Act::Back) a.pop();
    else if (e.a == Act::Confirm) {
      auto cb = yes_;
      a.pop();
      if (cb) cb(a);
    }
  }

 private:
  std::string msg_;
  std::function<void(App&)> yes_;
};

}  // namespace

std::unique_ptr<Screen> makeTextInput(const std::string& title, const std::string& initial, bool digitsOnly,
                                      std::function<void(App&, const std::string&)> onDone) {
  return std::make_unique<TextInput>(title, initial, digitsOnly, std::move(onDone));
}

std::unique_ptr<Screen> makeConfirm(const std::string& message, std::function<void(App&)> onYes) {
  return std::make_unique<Confirm>(message, std::move(onYes));
}

}  // namespace dav
