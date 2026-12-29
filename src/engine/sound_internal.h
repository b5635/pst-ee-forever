// SPDX-License-Identifier: GPL-2.0-or-later
// Adapter-internal: CSound layouts and OpenAL access shared by sound_play.cpp (playing and cutting voices, every
// system) and sound.cpp (mixer patches and the listener guard, Windows so far). The layouts are the same in the
// Linux binary: evidence for it in tools/linux_symbols.tsv.
#pragma once
#include <cstddef>
#include <cstdint>

#include "engine/sound.h"

namespace pstf::engine {

// CSound -> CSoundImp* at +0x18 (every win CSound wrapper starts "mov reg,[rcx+18h]");
// CSoundImp CResRef at +0x10 (win Play body 140494C44 "lea rcx,[rdi+10h]; call CResRef::GetResRef").
constexpr size_t kSoundImp = 0x18;
constexpr size_t kImpResRef = 0x10;
// CSoundImp OpenAL source id at +0x68, set by Play: win CSoundImp::Stop 140495AE0 "mov ecx,[rbx+68h]; ... call
// cs:__imp_alSourceStop" (lin 66B490 L19 `alSourceStop()` with this+26 dwords as the test).
constexpr size_t kImpSource = 0x68;
constexpr size_t kImpPlaced = 0x20;  // 1 = it has a place in the area (win CSoundImp::Play 140494F38 "mov dword ptr [rdi+20h],1")
constexpr size_t kImpRange = 0x30;   // how far it is heard, world px (win 140494F89)
constexpr size_t kImpBuffer = 0x6C;  // win CSoundImp::ExclusivePlay 140494765 "lea rdx,[rdi+6Ch]; call alGenBuffers"

// CVoice -> its CSound at +0x08, null once a fire-and-forget sound handed it over: CVoice::GetChannel win 1404B1190
// "mov rax,[rcx+8]; test rax,rax; jz; mov rcx,rax" (sound ? sound->GetChannel : [this+18h]); CSoundMixerImp::TransferBuffer
// lin 66F070 SetSound(0). The same CSound* CSoundMixerImp::AddSound gets (its CSoundImp at +0x18, kSoundImp).
constexpr size_t kVoiceSound = 0x08;

// OpenAL (the game links it): source state, buffer, offset.
constexpr int kAlBuffer = 0x1009, kAlSourceState = 0x1010, kAlPlaying = 0x1012, kAlSecOffset = 0x1024,
              kAlLooping = 0x1007, kAlGain = 0x100A,
              kAlSourceType = 0x1027, kAlStreaming = 0x1029;
struct Al {
  void(__cdecl* geti)(uint32_t, int, int*) = nullptr;
  void(__cdecl* getf)(uint32_t, int, float*) = nullptr;
  void(__cdecl* setf)(uint32_t, int, float) = nullptr;
  void(__cdecl* seti)(uint32_t, int, int) = nullptr;
  void(__cdecl* stop)(uint32_t) = nullptr;
  char(__cdecl* is_source)(uint32_t) = nullptr;  // asks without leaving an AL error on a deleted id
  bool ok = false;
};
const Al& AlApi();
int AlGet(uint32_t source, int what);
// Our source still plays our buffer (the mixer reuses sources: the buffer tells ours apart).
bool SourcePlaysOurs(const SoundHandle& h);

// Called for every sound the mixer starts, source and buffer made, right before it plays (AddSoundDetour).
void SetSoundStart(void (*fn)(uint64_t imp));
// The same, called before that one, with the CSound itself: [voice] speed puts other samples into the buffer (voice_speed.cpp).
void SetVoiceStart(void (*fn)(void* snd, uint64_t imp));
// How long the sound that just started with this buffer plays: `ms`, or its shorter length when [voice] speed changed it.
uint32_t StartedMs(uint32_t buffer, uint32_t ms);

void* Mixer();  // CSoundMixer*, null before the engine made it

}  // namespace pstf::engine
