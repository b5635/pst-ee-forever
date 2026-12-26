// SPDX-License-Identifier: GPL-2.0-or-later
// Speaker setups ([sound] surround). What the numbers sound like: tests/tools/test_openal_soft.py.
#include <vector>

#include "core/options_catalog.h"
#include "mini_test.h"
#include "modules/sound/spatial_logic.h"

using namespace pstf::sound;

TEST_CASE("spatial: the speakers number picks OpenAL's output mode") {
  CHECK(DeviceAttributes(SpeakersFrom(0), true) == (std::vector<int>{0x19AC, 0x19AD, 0x1992, 2, 0}));
  CHECK(DeviceAttributes(SpeakersFrom(1), true) == (std::vector<int>{0x19AC, 0x19B2, 0x1992, 1, 0}));
  CHECK(DeviceAttributes(SpeakersFrom(2), true) == (std::vector<int>{0x19AC, 0x19AE, 0x1992, 0, 0}));
  CHECK(DeviceAttributes(SpeakersFrom(4), true) == (std::vector<int>{0x19AC, 0x1504, 0x1992, 0, 0}));
  CHECK(DeviceAttributes(SpeakersFrom(6), true) == (std::vector<int>{0x19AC, 0x1506, 0x1992, 0, 0}));
  CHECK(DeviceAttributes(SpeakersFrom(1), false) == (std::vector<int>{0x1992, 1, 0}));  // an old OpenAL Soft
  CHECK(SpeakersFrom(7) == Speakers::Auto && SpeakersFrom(-1) == Speakers::Auto);
}

TEST_CASE("spatial: a device that plays something else is noticed") {
  CHECK(GotSpeakers(Speakers::Auto, kModeStereo));
  CHECK(GotSpeakers(Speakers::Stereo, kModeStereo) && GotSpeakers(Speakers::Stereo, kModeStereoBasic));
  CHECK(GotSpeakers(Speakers::Surround51, kMode51));
  CHECK(!GotSpeakers(Speakers::Surround51, kModeStereo) && !GotSpeakers(Speakers::Headphones, kMode51));
  for (int i = 1; i <= kSpeakersMax; ++i) CHECK(SpeakersOf(ModeFor(SpeakersFrom(i))) == i);
  CHECK(SpeakersOf(kModeMono) == 0);
}

TEST_CASE("spatial: the listener faces the map, right stays right") {
  CHECK(SameOrientation(ListenerOrientation(0), {0, 0, 1, 0, -1, 0}));      // straight down at the map
  CHECK(SameOrientation(ListenerOrientation(100), {0, -1, 0, 0, 0, -1}));   // toward the top of the screen
  CHECK(SameOrientation(ListenerOrientation(500), ListenerOrientation(100)));
  for (int d = 0; d <= 100; d += 10) {
    const Orientation o = ListenerOrientation(d);
    CHECK(std::fabs(o[1] * o[5] - o[2] * o[4] - 1) < 0.001f);  // at x up = +x
    CHECK(o[2] >= -0.001f && !SameOrientation(o, kEngineListener));
  }
}

TEST_CASE("spatial: the options windows show the speakers by name") {
  CHECK(pstf::OptionValueName("sound.speakers", 0) == "Auto");
  CHECK(pstf::OptionValueName("sound.speakers", 1) == "Headphones");
  CHECK(pstf::OptionValueName("lighting.torch_art", 1) == "Original" && pstf::OptionValueName("lighting.torch_art", 3).empty());
  CHECK(pstf::OptionValueName("sound.speakers", 4) == "5.1");
  CHECK(pstf::OptionValueName("sound.speakers", kSpeakersMax) == "7.1");
  CHECK(pstf::OptionValueName("sound.speakers", kSpeakersMax + 1).empty() && pstf::OptionValueName("sound.max_voices", 1).empty());
}

TEST_CASE("spatial: sound options sit on the Sound page, voices on their own") {
  for (const pstf::Feature& f : pstf::Features()) {
    const std::string id = f.id;
    if (id.rfind("sound.", 0) == 0) CHECK_MSG(std::string(f.category) == "sound", id.c_str());
    if (id.rfind("voice.", 0) == 0) CHECK_MSG(std::string(f.category) == "audio", id.c_str());
  }
  CHECK(pstf::AdvancedCategory("sound.listen_guard") == "sound");
}
