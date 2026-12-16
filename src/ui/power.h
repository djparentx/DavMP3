// Power button: grabs the pwrkey input device while the UI runs so ogage no longer sees it.
#pragma once
#include <atomic>
#include <thread>

namespace dav {

class PowerWatcher {
 public:
  ~PowerWatcher() { stop(); }
  bool start();  // false if no KEY_POWER device could be opened
  void stop();   // releases the grab: ogage gets the power button back
  int takePresses() { return presses_.exchange(0); }

 private:
  void run();
  int fd_ = -1;
  std::atomic<bool> quit_{false};
  std::atomic<int> presses_{0};
  std::thread th_;
};

}  // namespace dav
