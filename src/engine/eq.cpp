#include "engine/eq.h"

#include <algorithm>
#include <cmath>

#include "common/util.h"

namespace dav {

const float kBandHz[kBands] = {60.f, 250.f, 1000.f, 4000.f, 12000.f};
static const float kQ = 0.667f;  // wide, musical bands

const std::vector<Preset>& builtinPresets() {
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

void Equalizer::setGains(const std::array<float, kBands>& g) {
  for (int i = 0; i < kBands; i++) gains_[i] = std::max(-12.f, std::min(12.f, g[i]));
  rebuild();
}

void Equalizer::rebuild() {
  float maxBoost = 0;
  for (int i = 0; i < kBands; i++) {
    double c[5];
    coeffs(kBandHz[i], gains_[i], kQ, c);
    bq_[i].b0 = c[0];
    bq_[i].b1 = c[1];
    bq_[i].b2 = c[2];
    bq_[i].a1 = c[3];
    bq_[i].a2 = c[4];  // state kept: no click when a slider moves
    maxBoost = std::max(maxBoost, gains_[i]);
  }
  preampLin_ = std::pow(10.f, -maxBoost / 20.f);  // headroom so boosts cannot clip
}

bool Equalizer::active() const {
  if (!enabled_) return false;
  for (float g : gains_)
    if (std::fabs(g) > 0.01f) return true;
  return false;
}

void Equalizer::process(float* buf, int frames) {
  if (!active()) return;
  for (int i = 0; i < frames; i++) {
    for (int ch = 0; ch < 2; ch++) {
      double x = buf[i * 2 + ch] * preampLin_;
      for (auto& b : bq_) {  // transposed direct form II
        double y = b.b0 * x + b.z1[ch];
        b.z1[ch] = b.b1 * x - b.a1 * y + b.z2[ch];
        b.z2[ch] = b.b2 * x - b.a2 * y;
        x = y;
      }
      buf[i * 2 + ch] = (float)x;
    }
  }
}

}  // namespace dav
