// Visualiser data computed from the real post-EQ output (not from the compressed source).
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace dav {

constexpr int kVisBars = 32;
constexpr int kVisFft = 4096;       // long window: bass bars
constexpr int kVisFftShort = 1024;  // short window: everything above ~250 Hz

class VisTap {
 public:
  // Audio thread: push the final stereo float block (post-EQ).
  void push(const float* stereo, int frames);
  // Control thread: magnitude of each bar 0..255, plus stereo peak levels 0..255.
  struct Frame {
    std::array<uint8_t, kVisBars> bars{};
    uint8_t left = 0, right = 0;
    std::array<int8_t, 64> scope{};  // oscilloscope, -127..127
  };
  Frame snapshot();                // bar release is timed by the clock: 30% of a bar's height per 33 ms
  Frame snapshot(int64_t nowMs);   // same, with the time given (for tests)

 private:
  std::array<float, kVisFft> ring_{};
  std::array<float, kVisFft> ringL_{}, ringR_{};
  std::atomic<uint32_t> pos_{0};
  std::array<float, kVisBars> smooth_{};
  int64_t lastMs_ = 0;  // time of the previous snapshot
};

}  // namespace dav
