// SPDX-License-Identifier: GPL-2.0-or-later
// The OpenAL device the engine plays on: which library it is, its speaker layout, where the listener looks.
#pragma once
#include <array>
#include <string>
#include <vector>

namespace pstf::engine {

// Points Torment.exe's OpenAL imports at the OpenAL Soft in `library` (UTF-16 path); call it before the engine starts its
// mixer. All of them or none. The Linux game links OpenAL Soft already: nothing to do there. False = `why`.
bool UseOpenAlSoft(const std::wstring& library, std::string* why);

struct SpeakerState {
  bool device = false;    // the engine has a device and a current context
  bool has_mode = false;  // the library can be asked for a speaker layout (ALC_SOFT_output_mode)
  int mode = 0;           // ALC_OUTPUT_MODE_SOFT, 0 unknown
  int hrtf = 0;           // headphone filters on
  int frequency = 0;
  std::string version, name;
};
SpeakerState ReadSpeakers();
bool ResetSpeakers(const std::vector<int>& attributes);  // alcResetDeviceSOFT: sounds go on playing
bool ReadListener(std::array<float, 6>* at_up);          // false: no context yet
void SetListener(const std::array<float, 6>& at_up);

}  // namespace pstf::engine
