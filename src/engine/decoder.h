// FFmpeg decoder: any file -> float interleaved stereo at 44.1 kHz.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct AVFormatContext;
struct AVCodecContext;
struct SwrContext;
struct AVPacket;
struct AVFrame;

namespace dav {

class Decoder {
 public:
  Decoder() = default;
  ~Decoder();
  Decoder(const Decoder&) = delete;
  Decoder& operator=(const Decoder&) = delete;

  bool open(const std::string& path);
  // Reads up to `frames` stereo frames (2 floats each). Returns frames read, 0 = end of file.
  int read(float* out, int frames);
  bool seek(int64_t ms);
  int64_t durationMs() const { return durMs_; }
  int64_t posMs() const;  // position of the next frame to be returned
  const std::string& path() const { return path_; }

 private:
  bool fill();  // decode more into fifo_; false at end of stream
  void convert(AVFrame* f);
  void resetSwr();

  std::string path_;
  AVFormatContext* fmt_ = nullptr;
  AVCodecContext* cc_ = nullptr;
  SwrContext* swr_ = nullptr;
  AVPacket* pkt_ = nullptr;
  AVFrame* frm_ = nullptr;
  int stream_ = -1;
  double tb_ = 0;
  std::vector<float> fifo_;
  size_t fifoPos_ = 0;  // in floats
  bool flushed_ = false, ended_ = false;
  int64_t baseFrames_ = 0;  // stream position (frames) of fifo start at last seek
  int64_t outFrames_ = 0;   // frames handed out since baseFrames_
  int64_t durMs_ = 0;
  int64_t seekTargetFrames_ = -1;  // drop decoded audio before this (frame-accurate seek)
  bool needSync_ = false;
};

}  // namespace dav
