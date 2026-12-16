#include "core/art.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}
#include <filesystem>
#include <functional>

#include "common/util.h"

namespace fs = std::filesystem;

namespace dav {

static std::string externalArt(const std::string& dir) {
  static const char* names[] = {"cover", "folder", "front", "album", "albumart"};
  static const char* exts[] = {".jpg", ".jpeg", ".png"};
  std::error_code ec;
  for (auto& e : fs::directory_iterator(dir, ec)) {
    std::string stem = lower(e.path().stem().string()), ext = lower(e.path().extension().string());
    for (auto n : names)
      for (auto x : exts)
        if (stem == n && ext == x) return e.path().string();
  }
  return "";
}

static bool embeddedArt(const std::string& path, std::string& bytes, std::string& ext) {
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return false;
  bool found = false;
  for (unsigned i = 0; i < fmt->nb_streams && !found; i++) {
    AVStream* s = fmt->streams[i];
    if (s->disposition & AV_DISPOSITION_ATTACHED_PIC && s->attached_pic.size > 0) {
      bytes.assign((const char*)s->attached_pic.data, (size_t)s->attached_pic.size);
      ext = s->codecpar->codec_id == AV_CODEC_ID_PNG ? ".png" : ".jpg";
      found = true;
    }
  }
  avformat_close_input(&fmt);
  return found;
}

std::string artFileFor(const std::string& trackPath, const std::string& album) {
  std::string dir = fs::path(trackPath).parent_path().string();
  std::string key = std::to_string(std::hash<std::string>{}(dir + "\n" + album));
  std::string cdir = cacheDir() + "/art";
  for (const char* ext : {".jpg", ".png"})
    if (fileExists(cdir + "/" + key + ext)) return cdir + "/" + key + ext;
  if (fileExists(cdir + "/" + key + ".none")) {
    return externalArt(dir);  // no embedded picture last time; folder art may have appeared since
  }
  std::string bytes, ext;
  if (embeddedArt(trackPath, bytes, ext)) {
    mkdirs(cdir);
    std::string out = cdir + "/" + key + ext;
    if (writeFileAtomic(out, bytes)) return out;
  }
  std::string ex = externalArt(dir);
  if (ex.empty()) {
    mkdirs(cdir);
    writeFileAtomic(cdir + "/" + key + ".none", "");
  }
  return ex;
}

bool decodeImage(const std::string& file, int maxW, int maxH, std::vector<uint8_t>& rgba, int& w, int& h) {
  AVFormatContext* fmt = nullptr;
  if (avformat_open_input(&fmt, file.c_str(), nullptr, nullptr) < 0) return false;
  bool ok = false;
  AVCodecContext* cc = nullptr;
  AVPacket* pkt = av_packet_alloc();
  AVFrame* fr = av_frame_alloc();
  do {
    if (avformat_find_stream_info(fmt, nullptr) < 0) break;
    const AVCodec* codec = nullptr;
    int si = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (si < 0 || !codec) break;
    cc = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(cc, fmt->streams[si]->codecpar);
    if (avcodec_open2(cc, codec, nullptr) < 0) break;
    bool got = false;
    while (!got && av_read_frame(fmt, pkt) >= 0) {
      if (pkt->stream_index == si && avcodec_send_packet(cc, pkt) == 0 && avcodec_receive_frame(cc, fr) == 0) got = true;
      av_packet_unref(pkt);
    }
    if (!got) {
      avcodec_send_packet(cc, nullptr);
      got = avcodec_receive_frame(cc, fr) == 0;
    }
    if (!got) break;
    double sc = std::min((double)maxW / fr->width, (double)maxH / fr->height);
    if (sc > 1.0) sc = 1.0;
    w = std::max(1, (int)(fr->width * sc));
    h = std::max(1, (int)(fr->height * sc));
    SwsContext* sws = sws_getContext(fr->width, fr->height, (AVPixelFormat)fr->format, w, h, AV_PIX_FMT_RGBA,
                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws) break;
    rgba.assign((size_t)w * h * 4, 255);
    uint8_t* dst[1] = {rgba.data()};
    int dstStride[1] = {w * 4};
    sws_scale(sws, fr->data, fr->linesize, 0, fr->height, dst, dstStride);
    sws_freeContext(sws);
    ok = true;
  } while (false);
  av_frame_free(&fr);
  av_packet_free(&pkt);
  if (cc) avcodec_free_context(&cc);
  avformat_close_input(&fmt);
  return ok;
}

}  // namespace dav
