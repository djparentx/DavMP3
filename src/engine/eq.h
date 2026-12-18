// 5- or 10-band peaking equaliser built from RBJ biquads.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace dav {

constexpr int kBands = 10;  // maximum number of bands; mode 5 uses the first five slots
using Gains = std::array<float, kBands>;
// Centre frequencies: mode 5 = 60/250/1k/4k/12k, mode 10 = 31/62/125/250/500/1k/2k/4k/8k/16k.
float bandHz(int mode, int i);

struct Preset {
  std::string name;
  Gains gains;  // dB (mode 5 uses the first five)
};

// Built-in presets in the order shown on the EQ screen (Custom 1/2 are user slots).
// The 10-band presets are the 5-band ones interpolated over log frequency.
const std::vector<Preset>& builtinPresets(int mode = 5);

class Equalizer {
 public:
  void setEnabled(bool on) { enabled_ = on; }
  bool enabled() const { return enabled_; }
  void setMode(int bands);  // 5 or 10; gains are cleared
  int bands() const { return n_; }
  void setGains(const Gains& g);  // clamped to +-12 dB, only the first bands() are used
  const Gains& gains() const { return gains_; }
  // Processes interleaved stereo float in place.
  void process(float* buf, int frames);
  static void coeffs(float hz, float gainDb, float q, double out[5]);  // b0 b1 b2 a1 a2, normalised
  bool active() const;

 private:
  struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] = {0, 0}, z2[2] = {0, 0};
  };
  void rebuild();
  bool enabled_ = false;
  int n_ = 5;
  Gains gains_{};
  std::array<Biquad, kBands> bq_{};
  // Lookahead peak limiter, only used while the EQ is active: lets boosts really raise a band
  // (no preamp cut of everything else) and only turns the level down when a peak would clip.
  static constexpr int kLook = 64;  // about 1.5 ms
  void limit(float* buf, int frames);
  std::array<float, 2 * kLook> dl_{};
  std::array<float, kLook> need_{}, mr_{};
  int pos_ = 0;
  float mrel_ = 1.f;
  double sum_ = kLook;
  bool wasActive_ = false;
};

}  // namespace dav
