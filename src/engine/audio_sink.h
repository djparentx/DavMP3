// Output back-ends. Spec string: "alsa[:device]" (default), "null" (real-time, silent),
// "raw:/path/out.wav" (writes a WAV as fast as possible, for tests).
#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace dav {

class AudioSink {
 public:
  virtual ~AudioSink() = default;
  virtual bool write(const int16_t* interleaved, int frames) = 0;  // blocks until accepted
  virtual std::string name() const = 0;
};

std::unique_ptr<AudioSink> openSink(const std::string& spec);

}  // namespace dav
