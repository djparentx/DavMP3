// 5-band peaking equaliser built from RBJ biquads.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace dav {

constexpr int kBands = 5;
extern const float kBandHz[kBands];

struct Preset {
  std::string name;
  std::array<float, kBands> gains;  // dB
};

// Built-in presets in the order shown on the EQ screen (Custom 1/2 are user slots).
const std::vector<Preset>& builtinPresets();

class Equalizer {
 public:
  void setEnabled(bool on) { enabled_ = on; }
  bool enabled() const { return enabled_; }
  void setGains(const std::array<float, kBands>& g);  // clamped to +-12 dB
  const std::array<float, kBands>& gains() const { return gains_; }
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
  std::array<float, kBands> gains_{};
  std::array<Biquad, kBands> bq_{};
  float preampLin_ = 1.f;
};

}  // namespace dav
