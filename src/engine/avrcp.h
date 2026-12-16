// Bluetooth headset buttons. BlueZ turns AVRCP (play/pause/next/previous) into a
// kernel input device named like "J90 Pro (AVRCP)". This watches /dev/input for such
// devices, follows them as the headset connects and disconnects, and turns their
// media keys into engine commands. Lives in the engine, so it works while the UI is
// minimized.
#pragma once
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace dav {

class AvrcpWatcher {
 public:
  using Run = std::function<void(const std::string&)>;  // runs one engine command line
  AvrcpWatcher(Run run, std::string settingsPath, std::string inputDir = "/dev/input");
  ~AvrcpWatcher() { stop(); }
  void start();
  void stop();

  // Engine command for a Linux key code ("" = not a media key we use).
  static std::string commandForKey(int code);
  // Handles one key event (value 1 = press, 2 = repeat). Drops repeats and double presses within 150 ms.
  void onKey(int code, int value, int64_t nowMs);

 private:
  void loop();
  Run run_;
  std::string settings_, dir_;
  std::atomic<bool> stop_{false};
  std::thread th_;
  int lastCode_ = -1;
  int64_t lastAt_ = 0;
};

}  // namespace dav
