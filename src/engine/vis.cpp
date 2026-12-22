#include "engine/vis.h"

#include <algorithm>
#include <chrono>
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
  return snapshot(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

VisTap::Frame VisTap::snapshot(int64_t nowMs) {
  Frame f;
  // Bars fall by the clock, not by the number of polls: a bar keeps 70% of its height per 33 ms, however often it is asked.
  const float dtMs = lastMs_ ? (float)std::max<int64_t>(1, std::min<int64_t>(500, nowMs - lastMs_)) : 33.f;
  lastMs_ = nowMs;
  const float keep = std::pow(0.70f, dtMs / 33.f);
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
  // Second, short FFT over the newest ~23 ms: quick response for the bars above ~250 Hz.
  std::vector<std::complex<float>> s(kVisFftShort);
  for (int i = 0; i < kVisFftShort; i++) {
    uint32_t idx = (end + (uint32_t)(kVisFft - kVisFftShort + i)) % kVisFft;
    float w = 0.5f - 0.5f * std::cos(2.f * (float)M_PI * (float)i / (kVisFftShort - 1));
    s[(size_t)i] = ring_[idx] * w;
  }
  fft(s);
  // Log-spaced bars from ~40 Hz to ~16 kHz. Bars below 250 Hz read the long FFT (10.8 Hz bins keep the
  // bass bars apart), the others the short one (43 Hz bins, 23 ms window).
  for (int b = 0; b < kVisBars; b++) {
    float lo = 40.f * std::pow(16000.f / 40.f, (float)b / kVisBars);
    float hi = 40.f * std::pow(16000.f / 40.f, (float)(b + 1) / kVisBars);
    const bool longWin = lo < 250.f;
    const std::vector<std::complex<float>>& sp = longWin ? a : s;
    const int n = longWin ? kVisFft : kVisFftShort;
    const float hzPerBin = (float)kRate / (float)n;
    int i0 = std::max(1, (int)(lo / hzPerBin)), i1 = std::max(i0 + 1, (int)(hi / hzPerBin));
    float m = 0;
    for (int i = i0; i < i1 && i < n / 2; i++) m = std::max(m, std::abs(sp[(size_t)i]));
    float db = 20.f * std::log10(m / (n / 4.f) + 1e-6f);  // 0 dB = full scale sine
    float v = std::max(0.f, std::min(1.f, (db + 70.f) / 70.f));
    // fast attack, release timed by the clock
    smooth_[(size_t)b] = v > smooth_[(size_t)b] ? v : smooth_[(size_t)b] * keep + v * (1.f - keep);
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
