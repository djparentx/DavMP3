#include "engine/eq.h"

#include <algorithm>
#include <cmath>

#include "common/util.h"

namespace dav {

static const float kHz5[5] = {60.f, 250.f, 1000.f, 4000.f, 12000.f};
static const float kHz10[10] = {31.f, 62.f, 125.f, 250.f, 500.f, 1000.f, 2000.f, 4000.f, 8000.f, 16000.f};
static const float kQ5 = 0.667f;   // wide, musical bands
static const float kQ10 = 1.41f;   // about one octave per band

float bandHz(int mode, int i) { return mode == 10 ? kHz10[i] : kHz5[i]; }

static const std::vector<Preset>& presets5() {
  static const std::vector<Preset> p = {
      {"Flat", {0, 0, 0, 0, 0}},
      {"Speaker", {-6, 2, 1, 3, 2}},
      {"Headphones", {5, 0, 2, 1, 3}},
      {"Rock", {4, 1, -2, 2, 4}},
      {"Pop", {-1, 2, 3, 2, -1}},
      {"Classical", {3, 0, -1, 1, 3}},
      {"Jazz", {3, 1, -1, 1, 2}},
      {"Custom 1", {0, 0, 0, 0, 0}},
      {"Custom 2", {0, 0, 0, 0, 0}},
  };
  return p;
}

// 10-band presets: the 5-band curve interpolated linearly over log frequency, rounded to 1 dB.
static const std::vector<Preset>& presets10() {
  static const std::vector<Preset> p = [] {
    std::vector<Preset> out;
    for (const Preset& src : presets5()) {
      Preset q{src.name, {}};
      for (int i = 0; i < 10; i++) {
        float f = kHz10[i], g;
        if (f <= kHz5[0]) g = src.gains[0];
        else if (f >= kHz5[4]) g = src.gains[4];
        else {
          int k = 0;
          while (k < 3 && f > kHz5[k + 1]) k++;
          float t = std::log(f / kHz5[k]) / std::log(kHz5[k + 1] / kHz5[k]);
          g = src.gains[(size_t)k] + t * (src.gains[(size_t)k + 1] - src.gains[(size_t)k]);
        }
        q.gains[(size_t)i] = std::round(g);
      }
      out.push_back(q);
    }
    return out;
  }();
  return p;
}

const std::vector<Preset>& builtinPresets(int mode) { return mode == 10 ? presets10() : presets5(); }

void Equalizer::coeffs(float hz, float gainDb, float q, double out[5]) {
  const double A = std::pow(10.0, gainDb / 40.0);
  const double w0 = 2.0 * M_PI * hz / kRate;
  const double alpha = std::sin(w0) / (2.0 * q);
  const double cw = std::cos(w0);
  const double b0 = 1 + alpha * A, b1 = -2 * cw, b2 = 1 - alpha * A;
  const double a0 = 1 + alpha / A, a1 = -2 * cw, a2 = 1 - alpha / A;
  out[0] = b0 / a0;
  out[1] = b1 / a0;
  out[2] = b2 / a0;
  out[3] = a1 / a0;
  out[4] = a2 / a0;
}

void Equalizer::setMode(int bands) {
  n_ = bands == 10 ? 10 : 5;
  gains_.fill(0.f);
  for (auto& b : bq_) b = Biquad{};  // fresh filter state
  rebuild();
}

void Equalizer::setGains(const Gains& g) {
  for (int i = 0; i < kBands; i++) gains_[i] = i < n_ ? std::max(-12.f, std::min(12.f, g[i])) : 0.f;
  rebuild();
}

void Equalizer::rebuild() {
  for (int i = 0; i < n_; i++) {
    double c[5];
    coeffs(bandHz(n_, i), gains_[i], n_ == 10 ? kQ10 : kQ5, c);
    bq_[i].b0 = c[0];
    bq_[i].b1 = c[1];
    bq_[i].b2 = c[2];
    bq_[i].a1 = c[3];
    bq_[i].a2 = c[4];  // state kept: no click when a slider moves
  }
}

bool Equalizer::active() const {
  if (!enabled_) return false;
  for (float g : gains_)
    if (std::fabs(g) > 0.01f) return true;
  return false;
}

// Lookahead limiter: the gain needed for each incoming sample goes through a minimum filter and
// then a moving average of the same length, so the gain is already low when the peak comes out of
// the delay line. Release is slow (150 ms). Ceiling -0.3 dBFS.
void Equalizer::limit(float* buf, int frames) {
  const float ceil = 0.966f, relStep = 1.f / (0.15f * (float)kRate);
  for (int i = 0; i < frames; i++) {
    float l = buf[i * 2], r = buf[i * 2 + 1];
    float peak = std::max(std::fabs(l), std::fabs(r));
    need_[(size_t)pos_] = peak > ceil ? ceil / peak : 1.f;
    dl_[(size_t)pos_ * 2] = l;
    dl_[(size_t)pos_ * 2 + 1] = r;
    float m = 1.f;
    for (float n : need_) m = std::min(m, n);
    mrel_ = std::min(m, mrel_ + relStep);
    sum_ += (double)mrel_ - (double)mr_[(size_t)pos_];
    mr_[(size_t)pos_] = mrel_;
    const float g = (float)(sum_ / kLook);
    const int rd = (pos_ + 1) % kLook;  // written kLook-1 frames ago
    buf[i * 2] = dl_[(size_t)rd * 2] * g;
    buf[i * 2 + 1] = dl_[(size_t)rd * 2 + 1] * g;
    pos_ = (pos_ + 1) % kLook;
  }
}

void Equalizer::process(float* buf, int frames) {
  if (!active()) {
    wasActive_ = false;
    return;
  }
  if (!wasActive_) {  // fresh limiter state
    dl_.fill(0.f);
    need_.fill(1.f);
    mr_.fill(1.f);
    mrel_ = 1.f;
    sum_ = kLook;
    pos_ = 0;
    wasActive_ = true;
  }
  for (int i = 0; i < frames; i++) {
    for (int ch = 0; ch < 2; ch++) {
      double x = buf[i * 2 + ch];
      for (int k = 0; k < n_; k++) {  // transposed direct form II
        Biquad& b = bq_[(size_t)k];
        double y = b.b0 * x + b.z1[ch];
        b.z1[ch] = b.b1 * x - b.a1 * y + b.z2[ch];
        b.z2[ch] = b.b2 * x - b.a2 * y;
        x = y;
      }
      buf[i * 2 + ch] = (float)x;
    }
  }
  limit(buf, frames);
}

}  // namespace dav
