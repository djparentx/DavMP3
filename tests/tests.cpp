// Unit tests: EQ maths, M3U8, library scan + tags, engine gapless/crossfade/queue logic.
#include <fstream>
#include <map>
#include <linux/input.h>
#include "engine/avrcp.h"
#include "engine/vis.h"
#include "common/esinput.h"
#include "common/i18n.h"
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <thread>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "common/util.h"
#include "core/library.h"
#include "core/playlist.h"
#include "engine/engine.h"
#include "engine/eq.h"

using namespace dav;
namespace fs = std::filesystem;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                         \
  do {                                                                   \
    g_checks++;                                                          \
    if (!(c)) {                                                          \
      g_fail++;                                                          \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);                \
    }                                                                    \
  } while (0)

// Writes a stereo 16-bit WAV with a sine and optional INFO tags.
static void writeWav(const std::string& path, double secs, double hz, const char* title = nullptr,
                     const char* artist = nullptr, const char* album = nullptr, const char* track = nullptr) {
  int n = (int)(secs * kRate);
  std::string info;
  auto add = [&](const char* id, const char* v) {
    if (!v) return;
    std::string s = v;
    s.push_back(0);
    if (s.size() & 1) s.push_back(0);
    uint32_t len = (uint32_t)s.size();
    info.append(id, 4);
    info.append((const char*)&len, 4);
    info += s;
  };
  add("INAM", title);
  add("IART", artist);
  add("IPRD", album);
  add("ITRK", track);
  FILE* f = fopen(path.c_str(), "wb");
  uint32_t dataBytes = (uint32_t)n * 4, listBytes = info.empty() ? 0 : (uint32_t)info.size() + 4 + 8;
  uint32_t riff = 4 + 24 + 8 + dataBytes + listBytes;
  fwrite("RIFF", 1, 4, f);
  fwrite(&riff, 4, 1, f);
  fwrite("WAVEfmt ", 1, 8, f);
  uint32_t v32 = 16;
  uint16_t v16;
  fwrite(&v32, 4, 1, f);
  v16 = 1; fwrite(&v16, 2, 1, f);
  v16 = 2; fwrite(&v16, 2, 1, f);
  v32 = kRate; fwrite(&v32, 4, 1, f);
  v32 = kRate * 4; fwrite(&v32, 4, 1, f);
  v16 = 4; fwrite(&v16, 2, 1, f);
  v16 = 16; fwrite(&v16, 2, 1, f);
  if (!info.empty()) {
    uint32_t l = (uint32_t)info.size() + 4;
    fwrite("LIST", 1, 4, f);
    fwrite(&l, 4, 1, f);
    fwrite("INFO", 1, 4, f);
    fwrite(info.data(), 1, info.size(), f);
  }
  fwrite("data", 1, 4, f);
  fwrite(&dataBytes, 4, 1, f);
  for (int i = 0; i < n; i++) {
    int16_t s = (int16_t)(std::sin(2 * M_PI * hz * i / kRate) * 12000);
    int16_t st[2] = {s, s};
    fwrite(st, 2, 2, f);
  }
  fclose(f);
}

static double rmsGainAt(float hz, const Gains& gains, int mode = 5) {
  Equalizer eq;
  eq.setMode(mode);
  eq.setEnabled(true);
  eq.setGains(gains);
  std::vector<float> b((size_t)kRate * 2);
  for (int i = 0; i < kRate; i++) b[(size_t)i * 2] = b[(size_t)i * 2 + 1] = 0.1f * (float)std::sin(2 * M_PI * hz * i / kRate);
  eq.process(b.data(), kRate);
  double s = 0;
  for (int i = kRate / 2; i < kRate; i++) s += b[(size_t)i * 2] * b[(size_t)i * 2];
  return std::sqrt(s / (kRate / 2)) / (0.1 / std::sqrt(2.0));
}

static void testLimiter() {
  // Full-scale loud signal through +12 dB boosts: output never exceeds the ceiling, and quiet material is untouched
  Equalizer e;
  e.setEnabled(true);
  e.setGains({12, 12, 12, 12, 12});
  std::vector<float> b((size_t)kRate * 2);
  for (int i = 0; i < kRate; i++) b[(size_t)i * 2] = b[(size_t)i * 2 + 1] = 0.99f * (float)std::sin(2 * M_PI * 200 * i / kRate);
  float mx = 0;
  for (int off = 0; off < kRate; off += 1024) {
    int n = std::min(1024, kRate - off);
    e.process(b.data() + (size_t)off * 2, n);
  }
  for (float v : b) mx = std::max(mx, std::fabs(v));
  CHECK(mx <= 0.9661f);
  CHECK(mx > 0.9f);  // it limits, it does not squash the signal
}

static void testEq() {
  // +6 dB on 1 kHz really raises 1 kHz by ~6 dB and leaves a far-away frequency alone (no preamp cut)
  double at1k = rmsGainAt(1000, {0, 0, 6, 0, 0});
  CHECK(std::fabs(20 * std::log10(at1k) - 6.0) < 0.5);
  double at60 = rmsGainAt(60, {0, 0, 6, 0, 0});
  CHECK(std::fabs(20 * std::log10(at60)) < 1.0);
  // Flat is a bit-exact bypass.
  CHECK(std::fabs(rmsGainAt(1000, {0, 0, 0, 0, 0}) - 1.0) < 1e-6);
  // Clamp at +-12 dB
  Equalizer e;
  e.setGains({30, -30, 0, 0, 0});
  CHECK(e.gains()[0] == 12.f && e.gains()[1] == -12.f);
  CHECK(builtinPresets().size() == 9);
  CHECK(builtinPresets()[2].name == "Headphones");
  // 10-band mode: same preset names, gains interpolated from the 5-band ones, band centres 31 Hz .. 16 kHz
  CHECK(builtinPresets(10).size() == 9);
  CHECK(builtinPresets(10)[2].name == "Headphones");
  CHECK(bandHz(10, 0) == 31.f && bandHz(10, 9) == 16000.f && bandHz(5, 4) == 12000.f);
  CHECK(builtinPresets(10)[2].gains[0] == 5.f && builtinPresets(10)[2].gains[9] == 3.f);  // ends match the 5-band curve
  CHECK(builtinPresets(10)[0].gains[4] == 0.f);  // Flat stays flat
  {
    Equalizer t;
    t.setMode(10);
    t.setGains({0, 0, 0, 0, 0, 12, 0, 0, 0, 0});
    CHECK(t.bands() == 10 && t.gains()[5] == 12.f);
    t.setMode(5);
    CHECK(t.bands() == 5 && t.gains()[5] == 0.f);
    // 10-band: +6 dB at 1 kHz (band 5) raises 1 kHz by ~6 dB, 8 kHz stays put
    double a1k = rmsGainAt(1000, {0, 0, 0, 0, 0, 6, 0, 0, 0, 0}, 10);
    CHECK(std::fabs(20 * std::log10(a1k) - 6.0) < 0.5);
    double a8k = rmsGainAt(8000, {0, 0, 0, 0, 0, 6, 0, 0, 0, 0}, 10);
    CHECK(std::fabs(20 * std::log10(a8k)) < 1.0);
    CHECK(std::fabs(rmsGainAt(1000, Gains{}, 10) - 1.0) < 1e-6);  // flat = bypass
  }
}

static void testPlaylist() {
  std::string dir = "/tmp/davmp3-test-pl";
  fs::remove_all(dir);
  Playlists pl(dir);
  std::vector<PlaylistEntry> v = {{"/roms/music/a ü.mp3", "Tüne", "Ärtist", 215}, {"/roms/music/b.flac", "B", "", 60}};
  CHECK(pl.save("Road Trip", v));
  std::vector<PlaylistEntry> back;
  CHECK(pl.load("Road Trip", back));
  CHECK(back.size() == 2 && back[0].path == v[0].path && back[0].title == "Tüne" && back[0].artist == "Ärtist" &&
        back[0].durSec == 215 && back[1].artist.empty());
  CHECK(pl.list().front() == "Favorites");
  CHECK(pl.list().size() == 2);
  // relative entries resolve against the playlist folder
  auto rel = parseM3u8("#EXTM3U\n../x.mp3\n", "/roms/music/playlists");
  CHECK(rel.size() == 1 && rel[0].path == "/roms/music/x.mp3");
  // favorites toggle
  bool now = false;
  CHECK(pl.toggleFavorite(v[0], &now) && now && pl.isFavorite(v[0].path));
  CHECK(pl.toggleFavorite(v[0], &now) && !now && !pl.isFavorite(v[0].path));
  CHECK(pl.rename("Road Trip", "Trip2") && pl.remove("Trip2"));
  CHECK(!pl.remove("Favorites"));
  fs::remove_all(dir);
}

static void testLibrary() {
  std::string root = "/tmp/davmp3-test-lib";
  fs::remove_all(root);
  fs::remove("/tmp/davmp3-test-lib.db");
  fs::create_directories(root + "/Artist A/Album One");
  fs::create_directories(root + "/Artist B");
  writeWav(root + "/Artist A/Album One/02 second.wav", 0.5, 440, "Second", "Artist A", "Album One", "2");
  writeWav(root + "/Artist A/Album One/01 first.wav", 0.5, 440, "First", "Artist A", "Album One", "1");
  writeWav(root + "/Artist B/song.wav", 1.0, 330, "Zed", "Artist B", "Other", "1");
  writeWav(root + "/untagged.wav", 0.5, 220);
  std::string notAudio = root + "/readme.txt";
  FILE* f = fopen(notAudio.c_str(), "w"); fputs("x", f); fclose(f);

  Library lib;
  CHECK(lib.open(std::string("/tmp/davmp3-test-lib.db")));
  ScanStats s = lib.scan(root, false);
  CHECK(s.total == 4 && s.added == 4 && s.removed == 0);
  CHECK(lib.trackCount() == 4);
  auto album = lib.tracksByAlbum("Album One", "Artist A");
  CHECK(album.size() == 2 && album[0].title == "First" && album[1].title == "Second" && album[0].trackNo == 1);
  CHECK(album[0].durMs > 450 && album[0].durMs < 550);
  CHECK(lib.artists().size() == 3);  // Artist A, Artist B, Unknown Artist
  CHECK(lib.search("zed").size() == 1);
  Track t;
  CHECK(lib.trackByPath(root + "/untagged.wav", t) && t.title == "untagged" && t.artist == "Unknown Artist");
  auto dir = lib.listDir(root);
  CHECK(dir.size() == 3 && dir[0].isDir && dir[0].name == "Artist A" && dir[2].name == "untagged.wav");
  auto sub = lib.listDir(root + "/Artist A");
  CHECK(sub.size() == 1 && sub[0].isDir && sub[0].name == "Album One");

  CHECK(lib.tracksUnder(root + "/Artist A").size() == 2 && lib.tracksUnder(root).size() == 4);

  // incremental: nothing changed -> nothing re-read; delete one -> removed
  s = lib.scan(root, false);
  CHECK(s.added == 0 && s.updated == 0 && s.removed == 0);
  fs::remove(root + "/Artist B/song.wav");
  s = lib.scan(root, false);
  CHECK(s.removed == 1 && lib.trackCount() == 3);
  s = lib.scan(root, true);
  CHECK(s.updated == 3);
  fs::remove_all(root);
  fs::remove(std::string("/tmp/davmp3-test-lib.db"));
}

static std::vector<int16_t> renderAll(Engine& e, int maxFrames) {
  std::vector<int16_t> all;
  std::vector<int16_t> blk(1024 * 2);
  for (int i = 0; i < maxFrames / 1024; i++) {
    e.prefetchForTest();
    e.renderForTest(blk.data(), 1024);
    all.insert(all.end(), blk.begin(), blk.end());
  }
  return all;
}

static int longestSilence(const std::vector<int16_t>& d, size_t from, size_t to) {  // in frames, only inside audio
  int best = 0, cur = 0;
  for (size_t i = from; i < to; i++) {
    if (std::abs(d[i * 2]) < 20) best = std::max(best, ++cur);
    else cur = 0;
  }
  return best;
}

static double rmsOf(const std::vector<int16_t>& d, size_t from) {
  double a = 0;
  size_t n = 0;
  for (size_t i = from; i < d.size(); i += 2, n++) a += (double)d[i] * d[i];
  return n ? std::sqrt(a / (double)n) : 0;
}

static void testLevelMute() {
  std::string dir = "/tmp/davmp3-test-lvl";
  fs::remove_all(dir);
  fs::create_directories(dir);
  writeWav(dir + "/a.wav", 4.0, 300);
  EngineConfig cfg;
  cfg.sink = "null";
  cfg.dataDir = dir + "/data";
  cfg.watchJack = false;
  cfg.applyRoute = false;
  Engine e(cfg);
  e.handle("QADD\t" + dir + "/a.wav\tA");
  e.handle("PLAY\t0");
  auto full = renderAll(e, 8192);
  double r100 = rmsOf(full, 4096);
  CHECK(r100 > 1000);
  CHECK(e.handle("LEVEL\t50").rfind("OK", 0) == 0 && e.handle("LEVEL\t3").rfind("ERR", 0) == 0 && e.handle("LEVEL\t101").rfind("ERR", 0) == 0);
  auto half = renderAll(e, 8192);
  CHECK(std::fabs(rmsOf(half, 4096) / r100 - 0.5) < 0.05);
  CHECK(e.handle("STATUS").find("lvl=50\tmute=0") != std::string::npos);
  e.handle("MUTE\ton");
  auto mute = renderAll(e, 8192);
  CHECK(rmsOf(mute, 4096) < 5);
  CHECK(e.handle("STATUS").find("mute=1") != std::string::npos);
  e.handle("MUTE\ttoggle");
  auto back = renderAll(e, 8192);
  CHECK(std::fabs(rmsOf(back, 4096) / r100 - 0.5) < 0.05);
  // ramp: the first samples after a change are not a step
  e.handle("MUTE\ton");
  std::vector<int16_t> blk(1024 * 2);
  e.renderForTest(blk.data(), 1024);
  int maxJump = 0;
  for (size_t i = 1; i < 1024; i++) maxJump = std::max(maxJump, std::abs(blk[i * 2] - blk[(i - 1) * 2]));
  CHECK(maxJump < 4000);
}

static void testEngine() {
  std::string dir = "/tmp/davmp3-test-eng";
  fs::remove_all(dir);
  fs::create_directories(dir);
  writeWav(dir + "/a.wav", 2.0, 300);
  writeWav(dir + "/b.wav", 2.0, 600);
  EngineConfig cfg;
  cfg.sink = "null";
  cfg.dataDir = dir + "/data";
  cfg.watchJack = false;
  cfg.applyRoute = false;
  {
    Engine e(cfg);  // not started: we drive render() by hand, no audio thread
    CHECK(e.handle("QADD\t" + dir + "/a.wav\tA").rfind("OK", 0) == 0);
    CHECK(e.handle("QADD\t" + dir + "/b.wav\tB").rfind("OK", 0) == 0);
    CHECK(e.handle("QADD\t/nonexistent.mp3").rfind("OK", 0) == 0);
    CHECK(e.handle("PLAY\t5").rfind("ERR", 0) == 0);
    CHECK(e.handle("QREMOVE\t2").rfind("OK", 0) == 0);

    // gapless: 2 s + 2 s, no silent gap at the join, total exactly 4 s of audio
    CHECK(e.handle("PLAY\t0").rfind("OK", 0) == 0);
    auto d = renderAll(e, 6 * kRate);
    size_t frames = d.size() / 2, last = 0;
    for (size_t i = 0; i < frames; i++)
      if (std::abs(d[i * 2]) > 200) last = i;
    CHECK(std::llabs((long long)last - 4 * kRate) < 400);
    CHECK(longestSilence(d, 100, last - 100) < 120);  // zero crossings only
    CHECK(e.handle("STATUS").find("state=stopped") != std::string::npos);

    // crossfade 1 s: total shortens by 1 s, level stays steady through the overlap
    e.handle("CROSSFADE\t1");
    e.handle("PLAY\t0");
    d = renderAll(e, 6 * kRate);
    frames = d.size() / 2;
    last = 0;
    for (size_t i = 0; i < frames; i++)
      if (std::abs(d[i * 2]) > 200) last = i;
    CHECK(std::llabs((long long)last - 3 * kRate) < 2000);
    // equal power: sum of two ~equal-amplitude sines never exceeds ~1.5x the single level
    int peak = 0;
    for (size_t i = 0; i < frames; i++) peak = std::max(peak, (int)std::abs(d[i * 2]));
    CHECK(peak < 12000 * 1.5);

    // Repeat One: never crossfades, loops the same track
    e.handle("CROSSFADE\t1");
    e.handle("REPEAT\tone");
    e.handle("PLAY\t0");
    d = renderAll(e, 5 * kRate);
    CHECK(e.handle("STATUS").find("idx=0") != std::string::npos);
    CHECK(e.handle("STATUS").find("state=playing") != std::string::npos);
    e.handle("REPEAT\toff");

    // queue ops keep the playing index right
    e.handle("CROSSFADE\t0");
    e.handle("QADD\t" + dir + "/a.wav\tA2");
    e.handle("PLAY\t1");
    e.handle("QMOVE\t1\t0");
    CHECK(e.handle("STATUS").find("idx=0") != std::string::npos);
    e.handle("QREMOVE\t2");
    CHECK(e.handle("STATUS").find("qlen=2") != std::string::npos);
    CHECK(e.handle("EQBAND\t9\t3").rfind("ERR", 0) == 0);
    CHECK(e.handle("EQPRESET\tRock").rfind("OK", 0) == 0);
    CHECK(e.handle("STATUS").find("gains=4,1,-2,2,4") != std::string::npos);
    CHECK(e.handle("EQSAVE\t1").rfind("OK", 0) == 0);
    CHECK(e.handle("EQPRESET\tCustom 1").rfind("OK", 0) == 0);
    CHECK(e.handle("STATUS").find("gains=4,1,-2,2,4") != std::string::npos);
    CHECK(e.handle("CROSSFADE\t13").rfind("ERR", 0) == 0);
    CHECK(e.handle("NOPE").rfind("ERR", 0) == 0);
  }
  fs::remove_all(dir);
}

// ---- AutoSink: follows the system sound path ----
struct FakeSink : dav::AudioSink {
  std::string dev;
  std::vector<std::string>* log;
  FakeSink(std::string d, std::vector<std::string>* l) : dev(std::move(d)), log(l) { log->push_back("open " + dev); }
  bool write(const int16_t*, int) override { log->push_back("write " + dev); return true; }
  std::string name() const override { return dev; }
};

static void testAutoSink() {
  std::vector<std::string> log;
  bool pulseOk = true;
  dav::AutoSink a([&](const std::string& dev) -> std::unique_ptr<dav::AudioSink> {
    if (dev == "pulse" && !pulseOk) return nullptr;
    return std::make_unique<FakeSink>(dev, &log);
  });
  int16_t buf[8] = {0};
  CHECK(a.write(buf, 4));
  CHECK(log.size() == 2 && log[0] == "open default" && log[1] == "write default");  // no Bluetooth: system default
  a.setBluetooth(true);
  CHECK(a.write(buf, 4));
  CHECK(log.back() == "write pulse" && log[log.size() - 2] == "open pulse");        // switched to Bluetooth
  size_t n = log.size();
  CHECK(a.write(buf, 4) && log.size() == n + 1);                                    // no re-open on the next block
  a.setBluetooth(false);
  CHECK(a.write(buf, 4) && log.back() == "write default");                          // headset gone: back to default
  pulseOk = false;
  a.setBluetooth(true);
  CHECK(a.write(buf, 4) && log.back() == "write default");                          // pulse unusable: falls back
  CHECK(a.name() == "auto:default");

  // watcher against a fake pactl: default sink changes while the subscribe stream keeps sending events
  char dir[] = "/tmp/davmp3-pactl-XXXXXX";
  CHECK(mkdtemp(dir) != nullptr);
  std::string d = dir, sinkFile = d + "/sink";
  { FILE* f = fopen(sinkFile.c_str(), "w"); fputs("alsa_output.platform.analog\n", f); fclose(f); }
  { FILE* f = fopen((d + "/pactl").c_str(), "w");
    fprintf(f, "#!/bin/bash\ncase \"$*\" in *get-default-sink*) cat %s;; *subscribe*) while true; do sleep 0.2; echo \"Event 'change' on server #0\"; done;; esac\n", sinkFile.c_str());
    fclose(f); }
  chmod((d + "/pactl").c_str(), 0755);
  std::string oldPath = getenv("PATH");
  setenv("PATH", (d + ":" + oldPath).c_str(), 1);
  std::vector<std::string> log2;
  {
    dav::AutoSink w([&](const std::string& dev) -> std::unique_ptr<dav::AudioSink> { return std::make_unique<FakeSink>(dev, &log2); });
    w.startWatcher();
    CHECK(w.write(buf, 4) && log2.back() == "write default");
    { FILE* f = fopen(sinkFile.c_str(), "w"); fputs("bluez_output.EE_BC.1\n", f); fclose(f); }
    bool moved = false;
    for (int i = 0; i < 40 && !moved; i++) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      w.write(buf, 4);
      moved = log2.back() == "write pulse";
    }
    CHECK(moved);                                                                   // followed the Bluetooth sink
  }  // destructor stops the watcher and its pactl child
  setenv("PATH", oldPath.c_str(), 1);
  fs::remove_all(d);
}

static void testDim() {
  char dir[] = "/tmp/davmp3-bl-XXXXXX";
  CHECK(mkdtemp(dir) != nullptr);
  std::string d = dir;
  { FILE* f = fopen((d + "/brightness").c_str(), "w"); fputs("120", f); fclose(f); }
  setenv("DAVMP3_BACKLIGHT", d.c_str(), 1);
  std::string orig, now;
  CHECK(dav::dimBacklight(orig) && orig == "120");
  dav::readFile(d + "/brightness", now);
  CHECK(dav::trim(now) == "60");                       // 50% of the current level
  CHECK(dav::restoreBacklight(orig));
  dav::readFile(d + "/brightness", now);
  CHECK(dav::trim(now) == "120");
  CHECK(dav::dimBacklight(orig, 70));
  dav::readFile(d + "/brightness", now);
  CHECK(dav::trim(now) == "36");                       // dimmed BY 70%: 30% left
  CHECK(dav::restoreBacklight(orig));
  { FILE* f = fopen((d + "/brightness").c_str(), "w"); fputs("0", f); fclose(f); }
  CHECK(!dav::dimBacklight(orig));                     // screen already off: leave it alone
  unsetenv("DAVMP3_BACKLIGHT");
  fs::remove_all(d);
}

static void testAvrcp() {
  using dav::AvrcpWatcher;
  CHECK(AvrcpWatcher::commandForKey(KEY_PLAYPAUSE) == "TOGGLE" && AvrcpWatcher::commandForKey(KEY_NEXTSONG) == "NEXT");
  CHECK(AvrcpWatcher::commandForKey(KEY_PREVIOUSSONG) == "PREV" && AvrcpWatcher::commandForKey(KEY_STOPCD) == "STOP");
  CHECK(AvrcpWatcher::commandForKey(KEY_A).empty());
  std::vector<std::string> got;
  AvrcpWatcher w([&](const std::string& c) { got.push_back(c); }, "/nonexistent");
  w.onKey(KEY_NEXTSONG, 1, 1000);
  w.onKey(KEY_NEXTSONG, 1, 1100);   // double press within 150 ms: dropped
  w.onKey(KEY_NEXTSONG, 0, 1120);   // release: ignored
  w.onKey(KEY_NEXTSONG, 2, 1130);   // auto-repeat: ignored
  w.onKey(KEY_NEXTSONG, 1, 1400);
  w.onKey(KEY_PLAYPAUSE, 1, 1410);
  CHECK(got.size() == 3 && got[0] == "NEXT" && got[1] == "NEXT" && got[2] == "TOGGLE");
}

static void testEsInput() {
  const std::string xml =
      "<inputList>\n"
      "<inputConfig type=\"joystick\" deviceName=\"Other Pad\" deviceGUID=\"aaaa\">\n"
      "  <input name=\"a\" type=\"button\" id=\"7\" value=\"1\" />\n</inputConfig>\n"
      "<inputConfig type=\"joystick\" deviceName=\"GO-Super Gamepad\" deviceGUID=\"190000004B4800000011000000010000\">\n"
      "  <input name=\"a\" type=\"button\" id=\"1\" value=\"1\" />\n"
      "  <input name=\"b\" type=\"button\" id=\"0\" value=\"1\" />\n"
      "  <input name=\"leftthumb\" type=\"button\" id=\"14\" value=\"1\" />\n"
      "  <input name=\"rightthumb\" type=\"button\" id=\"15\" value=\"1\" />\n"
      "  <input name=\"up\" type=\"hat\" id=\"0\" value=\"1\" />\n"
      "  <input name=\"leftanalogleft\" type=\"axis\" id=\"0\" value=\"-1\" />\n"
      "  <input name=\"rightanalogup\" type=\"axis\" id=\"3\" value=\"-1\" />\n"
      "  <input name=\"system_hk\" type=\"button\" id=\"15\" value=\"1\" />\n"
      "</inputConfig>\n</inputList>\n";
  dav::EsPad p;
  CHECK(dav::findEsInput(xml, {{"whatever", "190000004b4800000011000000010000"}}, p));  // matched by GUID (case-insensitive)
  CHECK(p.buttons["a"] == 1 && p.buttons["b"] == 0 && p.buttons["l3"] == 14 && p.buttons["r3"] == 15);
  CHECK(p.buttons.count("up") == 0 && p.axLX == 0 && p.axRY == 3);  // hat entries are left to the hat handler
  CHECK(dav::findEsInput(xml, {{"Other Pad", "zzzz"}}, p) && p.buttons["a"] == 7);  // matched by name
  CHECK(!dav::findEsInput(xml, {{"Nope", "0000"}}, p));
  // a shuffled layout (clone console) is taken as given
  std::string x2 = "<inputConfig type=\"joystick\" deviceName=\"Clone\" deviceGUID=\"11\"><input name=\"a\" type=\"button\" id=\"0\" value=\"1\" /><input name=\"select\" type=\"button\" id=\"8\" value=\"1\" /><input name=\"rightanalogup\" type=\"axis\" id=\"4\" value=\"-1\" /></inputConfig>";
  CHECK(dav::findEsInput(x2, {{"Clone", "11"}}, p) && p.buttons["a"] == 0 && p.buttons["select"] == 8 && p.axRY == 4);
}

static void testI18n() {
  using namespace dav::i18n;
  CHECK(codeFromEs("ua") == "uk" && codeFromEs("br") == "br" && codeFromEs("xx") == "en");
  CHECK(codeFromLocale("pt_BR.UTF-8") == "br" && codeFromLocale("pt_PT") == "pt" && codeFromLocale("zh_TW.UTF-8") == "zh-TW");
  CHECK(codeFromLocale("zh_CN") == "zh-CN" && codeFromLocale("de_DE.UTF-8") == "de" && codeFromLocale("en_US.UTF-8") == "en");
  const std::string assets = std::string(DAVMP3_SRC) + "/assets";
  CHECK(setLanguage("en", assets) == "en" && tr("Settings") == "Settings");
  CHECK(f("Added {1} to {2}", {"3", "Rock"}) == "Added 3 to Rock");
  // every catalogue has the same keys and placeholders as the German one
  CHECK(setLanguage("de", assets) == "de" && tr("Settings") == "Einstellungen");
  std::map<std::string, std::string> ref;
  { std::ifstream in(assets + "/lang/de.tsv"); std::string l; while (std::getline(in, l)) { auto t = l.find('\t'); if (l[0] != '#' && t != std::string::npos) ref[l.substr(0, t)] = l.substr(t + 1); } }
  CHECK(ref.size() >= 200);
  for (auto& lg : languages()) {
    if (std::string(lg.code) == "en") continue;
    std::ifstream in(assets + "/lang/" + lg.code + ".tsv");
    CHECK(in.good());
    std::map<std::string, std::string> m;
    std::string l;
    while (std::getline(in, l)) { auto t = l.find('\t'); if (l[0] != '#' && t != std::string::npos) m[l.substr(0, t)] = l.substr(t + 1); }
    CHECK(m.size() == ref.size());
    for (auto& kv : ref) {
      auto it = m.find(kv.first);
      bool ok = it != m.end() && !it->second.empty();
      for (const char* ph : {"{1}", "{2}", "{3}", "{4}"})
        if (ok && (kv.first.find(ph) != std::string::npos) != (it->second.find(ph) != std::string::npos)) ok = false;
      if (!ok) printf("bad catalogue entry %s: %s\n", lg.code, kv.first.c_str());
      CHECK(ok);
    }
  }
  CHECK(setLanguage("ko", assets) == "ko" && f("Volume {1}%", {"7"}) == "볼륨 7%");
  CHECK(setLanguage("auto", "/nonexistent") == "en");
  setLanguage("en", assets);
}

// Spectrum bars fall by the clock: two polls 33 ms apart end where one poll 66 ms later does, and a slow poll rate falls no slower.
static void testVisFall() {
  auto load = [](VisTap& v, float amp) {
    std::vector<float> blk(kVisFft * 2);
    for (int i = 0; i < kVisFft; i++) blk[(size_t)i * 2] = blk[(size_t)i * 2 + 1] = amp * (float)std::sin(2.0 * M_PI * 1000.0 * i / 44100.0);
    v.push(blk.data(), kVisFft);
  };
  VisTap a, b;
  load(a, 0.5f); load(b, 0.5f);
  auto a0 = a.snapshot(1000), b0 = b.snapshot(1000);
  int peak = 0, peakIdx = 0;
  for (int i = 0; i < kVisBars; i++) if (a0.bars[(size_t)i] > peak) { peak = a0.bars[(size_t)i]; peakIdx = i; }
  CHECK(peak > 100);
  CHECK(a0.bars == b0.bars);
  load(a, 0.f); load(b, 0.f);  // silence
  a.snapshot(1033);
  auto a2 = a.snapshot(1066);
  auto b2 = b.snapshot(1066);
  const int d = std::abs((int)a2.bars[(size_t)peakIdx] - (int)b2.bars[(size_t)peakIdx]);
  CHECK(d <= 2);                                      // same fall, however many polls
  CHECK(a2.bars[(size_t)peakIdx] < peak * 0.55);      // 0.7 ^ 2 = 0.49 of the height after 66 ms
  CHECK(a2.bars[(size_t)peakIdx] > peak * 0.40);
}

int main() {
  testVisFall();
  testEq();
  testLimiter();
  testPlaylist();
  testLibrary();
  testEngine();
  testLevelMute();
  testAutoSink();
  testDim();
  testI18n();
  testEsInput();
  testAvrcp();
  printf("%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
