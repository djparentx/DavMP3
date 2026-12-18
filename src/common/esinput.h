// Reads the button numbers of the running gamepad from EmulationStation's es_input.cfg, so one
// build fits every console variant: ES already knows the right ids for the device it runs on.
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dav {

struct EsPad {
  std::map<std::string, int> buttons;  // DavMP3 names (a b x y l1 r1 l2 r2 up down left right select start l3 r3) -> SDL joystick button index
  int axLX = -1, axRY = -1;            // left stick left/right axis, right stick up/down axis (-1 = not given)
};

// pads: (name, GUID string) of the opened joysticks. Picks the <inputConfig> whose deviceGUID
// matches one of them, else whose deviceName does. False when none matches.
bool findEsInput(const std::string& xml, const std::vector<std::pair<std::string, std::string>>& pads, EsPad& out);

}  // namespace dav
