#include "engine/vis.h"

#include <algorithm>
#include <cmath>
#include <complex>

#include "common/util.h"

namespace dav {

void VisTap::push(const float* s, int frames) {
  uint32_t p = pos_.load(std::memory_order_relaxed);
  for (int i = 0; i < frames; i++) {
    float l = s[i * 2], r = s[i * 2 + 1];
    ring_[p % kVisFft] = 0.5f * (l + r);
    ringL_[p % kVisFft] = l;
    ringR_[p % kVisFft] = r;
    p++;
  }
  pos_.store(p, std::memory_order_release);
}

static void fft(std::vector<std::complex<float>>& a) {
  const size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    float ang = -2.f * (float)M_PI / (float)len;
    std::complex<float> wl(std::cos(ang), std::sin(ang));
    for (size_t i = 0; i < n; i += len) {
      std::complex<float> w(1);
      for (size_t k = 0; k < len / 2; k++) {
        auto u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= wl;
      }
    }
  }
}

VisTap::Frame VisTap::snapshot() {
  Frame f;
  uint32_t end = pos_.load(std::memory_order_acquire);
  std::vector<std::complex<float>> a(kVisFft);
  float pl = 0, pr = 0;
  for (int i = 0; i < kVisFft; i++) {
    uint32_t idx = (end + (uint32_t)i) % kVisFft;  // oldest..newest
    float w = 0.5f - 0.5f * std::cos(2.f * (float)M_PI * (float)i / (kVisFft - 1));
    a[(size_t)i] = ring_[idx] * w;
    if (i >= kVisFft - 1024) {  // level meters keep the last ~23 ms
      pl = std::max(pl, std::fabs(ringL_[idx]));
      pr = std::max(pr, std::fabs(ringR_[idx]));
    }
  }
  fft(a);
  // Log-spaced bars from ~40 Hz to ~16 kHz.
  const float hzPerBin = (float)kRate / kVisFft;
  for (int b = 0; b < kVisBars; b++) {
    float lo = 40.f * std::pow(16000.f / 40.f, (float)b / kVisBars);
    float hi = 40.f * std::pow(16000.f / 40.f, (float)(b + 1) / kVisBars);
    int i0 = std::max(1, (int)(lo / hzPerBin)), i1 = std::max(i0 + 1, (int)(hi / hzPerBin));
    float m = 0;
    for (int i = i0; i < i1 && i < kVisFft / 2; i++) m = std::max(m, std::abs(a[(size_t)i]));
    float db = 20.f * std::log10(m / (kVisFft / 4.f) + 1e-6f);  // 0 dB = full scale sine
    float v = std::max(0.f, std::min(1.f, (db + 70.f) / 70.f));
    // fast attack, slow release
    smooth_[(size_t)b] = v > smooth_[(size_t)b] ? v : smooth_[(size_t)b] * 0.85f + v * 0.15f;
    f.bars[(size_t)b] = (uint8_t)(smooth_[(size_t)b] * 255.f);
  }
  f.left = (uint8_t)(std::min(1.f, pl) * 255.f);
  f.right = (uint8_t)(std::min(1.f, pr) * 255.f);
  for (int i = 0; i < 64; i++) {
    uint32_t idx = (end + (uint32_t)(kVisFft - 1024 + i * (1024 / 64))) % kVisFft;
    f.scope[(size_t)i] = (int8_t)(std::max(-1.f, std::min(1.f, ring_[idx])) * 127.f);
  }
  return f;
}

}  // namespace dav
