// SPDX-License-Identifier: GPL-2.0-or-later
// [voice] speed in the fake game: the engine uploads a sound's samples and starts it as CSoundImp::ExclusivePlay does, through this
// program's own import slot for alBufferData, against a stand-in OpenAL (fake_openal.cpp).
#include <cmath>
#include <cstring>
#include <vector>

#include "core/live_options.h"
#include "core/patch.h"
#include "core/patch_math.h"
#include "engine/dialog.h"
#include "engine/sound.h"
#include "engine/voice_speed.h"
#include "linux/fake_game.h"
#include "mini_test.h"
#include "modules/voice/voice_speed.h"

extern "C" {
void alGenBuffers(int, uint32_t*);
void alGenSources(int, uint32_t*);
void alBufferData(uint32_t, int, const void*, int, int);
void alSourcei(uint32_t, int, int);
void alSourcePlay(uint32_t);
void alGetSourcei(uint32_t, int, int*);
int alGetError();
int FakeBufferBytes(uint32_t);
}

using namespace pstf;

namespace {

struct FakeSound {  // CSound: its CSoundImp at +0x18; here the channel lies behind it
  uint8_t pad[0x18] = {};
  uint8_t* imp = nullptr;
  int channel = 0;
};
int g_added = 0;
void AddSound(void*, void*) { ++g_added; }
int ChannelOfVoice(uint8_t* voice) {
  auto* snd = *reinterpret_cast<FakeSound**>(voice + 8);
  return snd ? snd->channel : *reinterpret_cast<int*>(voice + 0x18);
}

struct Played {
  uint32_t source = 0, buffer = 0;
  int bytes = 0;  // what the buffer holds when it plays
};
// What the engine does for a sound of `ms` (16 bit mono, 22050 Hz).
Played ExclusivePlay(int channel, int ms, bool looping = false) {
  alignas(16) uint8_t imp[0x100] = {};
  FakeSound snd;
  snd.imp = imp, snd.channel = channel;
  std::memcpy(imp + 0x10, "VOICE01", 7);
  *reinterpret_cast<int*>(imp + sym::kOffSoundImpLooping) = looping;
  std::vector<int16_t> pcm(static_cast<size_t>(22050 * ms / 1000));
  for (size_t i = 0; i < pcm.size(); ++i) pcm[i] = static_cast<int16_t>(8000 * std::sin(static_cast<double>(i) * 0.04));
  Played p;
  alGenBuffers(1, &p.buffer);
  alBufferData(p.buffer, 0x1101, pcm.data(), static_cast<int>(pcm.size() * 2), 22050);
  alGenSources(1, &p.source);
  alSourcei(p.source, 0x1009, static_cast<int>(p.buffer));
  *reinterpret_cast<uint32_t*>(imp + 0x68) = p.source;
  *reinterpret_cast<uint32_t*>(imp + 0x6C) = p.buffer;
  reinterpret_cast<void (*)(void*, void*)>(Va(sym::kRvaMixerAddSound))(nullptr, &snd);
  alSourcePlay(p.source);
  p.bytes = FakeBufferBytes(p.buffer);
  return p;
}
bool About(int bytes, int ms) { return std::abs(bytes / 2 * 1000 / 22050 - ms) <= 30; }

Played g_line;
void Display(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) { g_line = ExclusivePlay(7, 3000); }

const sym::Symbol& Entry(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return s;
  std::abort();
}
// Behind the first instructions, which a hook moves: `undo` them, then go to `fn`.
void Body(uint32_t rva, const std::vector<uint8_t>& undo, const void* fn) {
  uint8_t* p = Va(rva) + Entry(rva).hook_len;
  std::memcpy(p, undo.data(), undo.size());
  WriteAbsJmp(p + undo.size(), reinterpret_cast<uint64_t>(fn));
}

}  // namespace

TEST_CASE("linux: voice lines are spoken faster, and nothing else is") {
  for (const uint32_t rva : {sym::kRvaMixerAddSound, sym::kRvaVoiceGetChannel, sym::kRvaDialogDisplay, sym::kRvaDialogHold}) {
    const sym::Symbol& s = Entry(rva);
    std::memcpy(Va(rva), s.bytes, s.len);
  }
  // off (100): no hook, the engine's own bytes
  size_t writes = ImageWrites().size();
  voice::InstallVoiceSpeed({{"voice.speed", "100"}});
  CHECK(ImageWrites().size() == writes);
  CHECK(!engine::VoiceSpeedState().installed && engine::VoiceSpeed() == 100);
  CHECK(IsLive("voice.speed"));

  // the options panel: 150, with the sound module's hook in AddSound already, as in every real game
  CHECK(engine::InstallSameSoundCut());
  CHECK(ApplyLive("voice.speed", 150));
  CHECK(engine::VoiceSpeedState().installed && engine::VoiceSpeed() == 150);
  fake::Replace(sym::kRvaVoiceGetChannel, &ChannelOfVoice);
  Body(sym::kRvaMixerAddSound, {0x41, 0x5C}, reinterpret_cast<const void*>(&AddSound));  // pop r12
  Body(sym::kRvaDialogDisplay, {0x5D}, reinterpret_cast<const void*>(&Display));         // pop rbp

  // an examine line, a journal reading, a biography: channel 0
  const Played line = ExclusivePlay(0, 6000);
  CHECK(g_added == 1);  // the engine's own AddSound ran
  CHECK_MSG(About(line.bytes, 4000), std::to_string(line.bytes).c_str());
  int held = 0;
  alGetSourcei(line.source, 0x1009, &held);
  CHECK(held == static_cast<int>(line.buffer));  // the engine's buffer on the engine's source: the mixer knows both
  CHECK(engine::SoundAudible({line.source, line.buffer}));
  CHECK(alGetError() == 0);
  CHECK(engine::VoiceSpeedState().from_ms == 6000 && engine::VoiceSpeedState().sped == 1);

  // other sounds, also on the dialogue's channel in a fight, and a looping one
  for (int channel : {1, 6, 7, 8, 17}) CHECK(About(ExclusivePlay(channel, 3000).bytes, 3000));
  CHECK(About(ExclusivePlay(0, 3000, true).bytes, 3000));

  // a dialogue's line: played while the engine writes the node, with no dialogue on the world screen yet
  const auto display = reinterpret_cast<decltype(&Display)>(Va(sym::kRvaDialogDisplay));
  CHECK(!engine::DialogSpeaks());
  display(0, 0, 0, 0, 0, 0, 0, 0);
  CHECK_MSG(About(g_line.bytes, 2000), std::to_string(g_line.bytes).c_str());
  CHECK(!engine::DialogSpeaks());

  // another speed, then off: from the next line on
  CHECK(ApplyLive("voice.speed", 200));
  CHECK(About(ExclusivePlay(0, 6000).bytes, 3000));
  CHECK(ApplyLive("voice.speed", 100));
  CHECK(engine::VoiceSpeed() == 100);
  CHECK(ExclusivePlay(0, 6000).bytes == 6 * 22050 * 2);
  CHECK(ApplyLive("voice.speed", 150));
  CHECK(About(ExclusivePlay(0, 6000).bytes, 4000));
  CHECK(engine::VoiceSpeedState().unseen == 0 && engine::VoiceSpeedState().failed == 0);
  CHECK(ApplyLive("voice.speed", 100));
}
