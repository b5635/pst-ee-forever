// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter for TLK fetches and CSound. The only place that knows these layouts.
// Pointers passed in are valid for the current call only; never store them.
#pragma once
#include <cstdint>

namespace pstf::engine {

struct StrRes;  // engine STR_RES (opaque)

// Signature of CTlkTable::Fetch on Windows x64 (see symbols.h).
using TlkFetchFn = char(__fastcall*)(void* tlk, uint32_t strref, StrRes* out, int no_prefix);

bool SoundApiAvailable();  // manifest bytes of every CSound function we call match

// Facts about a fetched STR_RES.
uint32_t TextLength(const StrRes* r);  // CString length
bool HasSound(const StrRes* r);        // TLK entry carried a sound resref
uint32_t PlayTimeMs(StrRes* r);        // CSound::GetPlayTime

// Plays the STR_RES sound the way the engine plays its own non-positional voice lines
// (CScreenInventory::SetErrorString, lin 3F5DA0): SetChannel(NARRATIO=0, no area),
// SetFireForget(1), Play(0). Fire-and-forget: survives the STR_RES destructor.
bool PlayNarration(StrRes* r);

// Plays NAME.WAV (override / BIFF) the same way, no TLK entry needed. Returns its length in ms, 0 when it did not
// play. Built as CLUAConsole::PlaySound does (lin 27DB00, win 140226530): CSound(), SetResRef, SetFireForget, Play.
bool PlayFileAvailable();
uint32_t PlayNarrationFile(const char* resref);
uint32_t PlaySoundFile(const char* resref, int channel);  // the same on any SNDCHANN.2DA channel, no area

// The voice a PlaySoundFileHandle started: the engine's own OpenAL source (CSoundImp +0x68) and the buffer it plays.
// The mixer owns the voice; we only ask whether it still plays, stop it (the mixer then frees it as a finished
// sound) or move it (AL_SEC_OFFSET). A paused source would be thrown away by the mixer (it keeps only PLAYING
// ones, lin 66D9A0), so a pause is a stop plus a later play from the same offset.
struct SoundHandle {
  uint32_t source = 0, buffer = 0;
};
uint32_t PlaySoundFileHandle(const char* resref, int channel, SoundHandle* out);
bool SoundAudible(const SoundHandle& h);  // still playing, and still our buffer
bool SoundOwned(const SoundHandle& h);    // the source still has our buffer (stopped or not: the mixer still lists it)
void StopSound(const SoundHandle& h);
bool SeekSound(const SoundHandle& h, uint32_t ms);  // false: not ours any more
int SoundOffsetMs(const SoundHandle& h);            // where it plays, -1 not ours

// How many sounds the mixer plays at once. SetStartVoices writes `mov_edx` (5 bytes, sound_logic.h MovEdx) over the
// number in both places that start the mixer; call it before the engine starts. False = nothing was changed.
bool SetStartVoices(const uint8_t* mov_edx);
struct MixerVoices {
  int limit = -1, used = -1;  // -1 = no mixer yet
};
MixerVoices ReadMixerVoices();
int FreeSoundSources();  // OpenAL sources the driver still gives (takes and returns them; 256 at most, -1 unknown)
bool RestartSound();     // CChitin::UninitSound + InitSound, as world map travel does. Probe for tests.

// Cut-offs. CSoundMixer::ClearChannel: every voice on the channel stops (what CSound::Play itself does
// for a type-3 channel before a new sound). False if the manifest bytes differ or there is no mixer.
bool ClearChannelAvailable();
bool ClearChannel(int channel);
// Voices the mixer has on `channel` now (probe; -1 unreadable).
int VoicesOn(int channel);
// Builds a STR_RES as CGameTrigger::OnActionButton does, calls `fetch` on it with the engine's TLK,
// destroys it. Probe for tests (plays nothing by itself). False if the manifest bytes differ.
bool WithFetchedStrref(uint32_t strref, TlkFetchFn fetch);

}  // namespace pstf::engine
