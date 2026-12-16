#include "engine/decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cstring>

#include "common/util.h"

namespace dav {

Decoder::~Decoder() {
  if (swr_) swr_free(&swr_);
  if (frm_) av_frame_free(&frm_);
  if (pkt_) av_packet_free(&pkt_);
  if (cc_) avcodec_free_context(&cc_);
  if (fmt_) avformat_close_input(&fmt_);
}

void Decoder::resetSwr() {
  if (swr_) swr_free(&swr_);
  AVChannelLayout out;
  av_channel_layout_default(&out, 2);
  AVChannelLayout in;
  if (cc_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC || cc_->ch_layout.nb_channels == 0) {
    av_channel_layout_default(&in, cc_->ch_layout.nb_channels > 0 ? cc_->ch_layout.nb_channels : 2);
  } else {
    av_channel_layout_copy(&in, &cc_->ch_layout);
  }
  swr_alloc_set_opts2(&swr_, &out, AV_SAMPLE_FMT_FLT, kRate, &in, cc_->sample_fmt, cc_->sample_rate, 0, nullptr);
  av_channel_layout_uninit(&in);
  if (swr_ && swr_init(swr_) < 0) swr_free(&swr_);
}

bool Decoder::open(const std::string& path) {
  path_ = path;
  if (avformat_open_input(&fmt_, path.c_str(), nullptr, nullptr) < 0) return false;
  if (avformat_find_stream_info(fmt_, nullptr) < 0) return false;
  const AVCodec* codec = nullptr;
  stream_ = av_find_best_stream(fmt_, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
  if (stream_ < 0 || !codec) return false;
  cc_ = avcodec_alloc_context3(codec);
  if (!cc_) return false;
  AVStream* st = fmt_->streams[stream_];
  avcodec_parameters_to_context(cc_, st->codecpar);
  if (avcodec_open2(cc_, codec, nullptr) < 0) return false;
  resetSwr();
  if (!swr_) return false;
  pkt_ = av_packet_alloc();
  frm_ = av_frame_alloc();
  tb_ = av_q2d(st->time_base);
  if (fmt_->duration > 0)
    durMs_ = fmt_->duration / 1000;
  else if (st->duration > 0)
    durMs_ = (int64_t)(st->duration * tb_ * 1000.0);
  return true;
}

int64_t Decoder::posMs() const { return (baseFrames_ + outFrames_) * 1000 / kRate; }

void Decoder::convert(AVFrame* f) {
  int maxOut = swr_get_out_samples(swr_, f->nb_samples) + 256;
  size_t old = fifo_.size();
  fifo_.resize(old + (size_t)maxOut * 2);
  uint8_t* outp = (uint8_t*)(fifo_.data() + old);
  int n = swr_convert(swr_, &outp, maxOut, (const uint8_t**)f->extended_data, f->nb_samples);
  if (n < 0) n = 0;
  fifo_.resize(old + (size_t)n * 2);
}

bool Decoder::fill() {
  // Returns true if the fifo grew (or may grow), false only at the very end.
  while (true) {
    int r = avcodec_receive_frame(cc_, frm_);
    if (r == 0) {
      if (needSync_) {
        // First frame after a seek: learn where in the stream we really are.
        int64_t pts = frm_->best_effort_timestamp;
        if (pts != AV_NOPTS_VALUE) {
          int64_t startFrames = (int64_t)(pts * tb_ * kRate);
          baseFrames_ = startFrames;
          outFrames_ = 0;
        }
        needSync_ = false;
      }
      size_t before = fifo_.size();
      convert(frm_);
      av_frame_unref(frm_);
      // Frame-accurate seek: discard audio that is before the requested position.
      if (seekTargetFrames_ >= 0) {
        int64_t have = (int64_t)((fifo_.size() - before) / 2);
        int64_t startAt = baseFrames_ + outFrames_;
        (void)startAt;
        int64_t skip = seekTargetFrames_ - baseFrames_;
        if (skip > 0) {
          int64_t drop = std::min<int64_t>(skip, have);
          fifo_.erase(fifo_.begin() + (long)before, fifo_.begin() + (long)before + (long)drop * 2);
          baseFrames_ += drop;
          if (baseFrames_ >= seekTargetFrames_) seekTargetFrames_ = -1;
        } else {
          seekTargetFrames_ = -1;
        }
      }
      if (fifo_.size() > fifoPos_) return true;
      continue;
    }
    if (r == AVERROR_EOF) {
      if (!ended_) {  // flush the resampler tail
        ended_ = true;
        int maxOut = swr_get_out_samples(swr_, 0) + 256;
        size_t old = fifo_.size();
        fifo_.resize(old + (size_t)maxOut * 2);
        uint8_t* outp = (uint8_t*)(fifo_.data() + old);
        int n = swr_convert(swr_, &outp, maxOut, nullptr, 0);
        fifo_.resize(old + (size_t)std::max(n, 0) * 2);
        return n > 0;
      }
      return false;
    }
    if (r != AVERROR(EAGAIN)) return false;  // real decode error: treat as end
    // need more input
    if (flushed_) return false;
    int rr = av_read_frame(fmt_, pkt_);
    if (rr < 0) {
      avcodec_send_packet(cc_, nullptr);  // enter draining mode
      flushed_ = true;
      continue;
    }
    if (pkt_->stream_index == stream_) avcodec_send_packet(cc_, pkt_);  // errors: skip bad packet
    av_packet_unref(pkt_);
  }
}

int Decoder::read(float* out, int frames) {
  int got = 0;
  while (got < frames) {
    size_t avail = (fifo_.size() - fifoPos_) / 2;
    if (avail == 0) {
      fifo_.clear();
      fifoPos_ = 0;
      if (!fill()) break;
      continue;
    }
    int n = (int)std::min<size_t>(avail, (size_t)(frames - got));
    memcpy(out + (size_t)got * 2, fifo_.data() + fifoPos_, (size_t)n * 2 * sizeof(float));
    fifoPos_ += (size_t)n * 2;
    got += n;
  }
  outFrames_ += got;
  return got;
}

bool Decoder::seek(int64_t ms) {
  if (!fmt_) return false;
  if (ms < 0) ms = 0;
  if (durMs_ > 0 && ms > durMs_) ms = durMs_;
  int64_t ts = ms * 1000;  // AV_TIME_BASE units
  if (av_seek_frame(fmt_, -1, ts, AVSEEK_FLAG_BACKWARD) < 0) return false;
  avcodec_flush_buffers(cc_);
  resetSwr();
  fifo_.clear();
  fifoPos_ = 0;
  flushed_ = ended_ = false;
  baseFrames_ = ms * kRate / 1000;
  outFrames_ = 0;
  seekTargetFrames_ = baseFrames_;
  needSync_ = true;
  return swr_ != nullptr;
}

}  // namespace dav
