// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter for TLK fetches and CSound. The only place that knows these layouts.
// Pointers passed in are valid for the current call only; never store them.
#pragma once
#include <cstdint>
#include <vector>

#include "platform/abi.h"
#include <string>

namespace pstf::engine {

struct StrRes;  // engine STR_RES (opaque)

// Signature of CTlkTable::Fetch on Windows x64 (see symbols.h).
using TlkFetchFn = char(__fastcall*)(void* tlk, uint32_t strref, StrRes* out, int no_prefix);

bool SoundApiAvailable();  // manifest bytes of every CSound function we call match

// Facts about a fetched STR_RES.
uint32_t TextLength(const StrRes* r);  // CString length
bool HasSound(const StrRes* r);        // TLK entry carried a sound resref
bool SetTextSound(StrRes* r, const char* resref);  // the sound of a fetched text, as Fetch sets it (win 1404A0971)
uint32_t PlayTimeMs(StrRes* r);        // CSound::GetPlayTime

// Plays the STR_RES sound the way the engine plays its own non-positional voice lines
// (CScreenInventory::SetErrorString, lin 3F5DA0): SetChannel(NARRATIO=0, no area),
// SetFireForget(1), Play(0). Fire-and-forget: survives the STR_RES destructor.
bool PlayNarration(StrRes* r);

// Plays NAME.WAV (override / BIFF) the same way, no TLK entry needed. Returns its length in ms, 0 when it did not
// play ([voice] speed counts: the time it really takes). Built as CLUAConsole::PlaySound does (lin 27DB00, win 140226530): CSound(), SetResRef, SetFireForget, Play.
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
// The same at a point of an area (a 3D channel: it fades with distance from the view), as the engine plays a
// creature's casting sound: SetChannel(channel, area), Play(x, y, z, 0). area = SpriteInfo::area (identity of the
// CGameArea); xyz = null plays it like PlaySoundFileHandle. 0 = it did not play.
bool PlayAtAvailable();
uint32_t PlaySoundFileAt(const char* resref, int channel, uint64_t area, const int* xyz, SoundHandle* out);
bool SoundAudible(const SoundHandle& h);  // still playing, and still our buffer
bool SoundOwned(const SoundHandle& h);    // the source still has our buffer (stopped or not: the mixer still lists it)
void StopSound(const SoundHandle& h);
bool SeekSound(const SoundHandle& h, uint32_t ms);  // false: not ours any more
bool LoopSound(const SoundHandle& h);               // plays round and round until StopSound
float SoundGain(const SoundHandle& h);              // the volume the engine gave it (its sliders included), -1 not ours
void SetSoundGain(const SoundHandle& h, float gain);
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

// One copy of each sound: when a sound starts, the voices still playing the same file are stopped first, oldest first,
// until at most `copies` play with the new one (rules: modules/sound/sound_logic.h CutsEarlierCopy, CopiesToCut;
// looping sounds are left alone). The mixer frees a stopped voice as a finished one. False = the manifest bytes differ,
// nothing hooked.
bool InstallSameSoundCut();
// How often this file was handed to the mixer to play, since the start (tests: did our sound really start?).
uint32_t SoundStarts(const char* resref);
std::string SoundStartList();  // "RES:times;.." since the start
void SetSameSoundCut(bool on);
void SetSameSoundCopies(int copies);  // [sound] same_sound_copies, clamped to 1..3
struct SameSoundStats {
  bool installed = false, on = false;
  int copies = 3;     // copies of one file allowed at once
  uint64_t cuts = 0;  // voices stopped so far
  char last[9] = {};  // the last one's file
};
SameSoundStats SameSoundState();
int StopCopies(const char* resref);           // stops every voice playing this file; how many (0 without the hook)
int CopiesPlaying(const char* resref);  // voices playing this file now (probe; -1 = no hook)

// Cut-offs. CSoundMixer::ClearChannel: every voice on the channel stops (what CSound::Play itself does
// for a type-3 channel before a new sound). False if the manifest bytes differ or there is no mixer.
bool ClearChannelAvailable();
bool ClearChannel(int channel);
// Voices the mixer has on `channel` now (probe; -1 unreadable).
int VoicesOn(int channel);
// [sound] duck. The mixer's voices now: each one's channel and, while its CSound still owns it (sounds an object keeps, such
// as the area's background sounds; not fire-and-forget ones, which keep only source and buffer), its OpenAL source.
struct MixerVoice {
  int channel = -1;
  uint32_t source = 0;  // 0 = not known (a fire-and-forget voice)
  bool playing = true;  // a known source plays now; an unknown one is counted while the mixer lists it
};
bool ListVoices(std::vector<MixerVoice>* out);  // false = no mixer yet, or the list is unreadable
// OpenAL sources numbered 1..highest that stream and play now: the music (the mixer's sounds have one buffer each).
void StreamingSources(uint32_t highest, std::vector<uint32_t>* out);
bool SourceStreams(uint32_t source);  // still a source that streams and plays
float SourceGain(uint32_t source);    // -1 = no such source
void SetSourceGain(uint32_t source, float gain);
// Builds a STR_RES as CGameTrigger::OnActionButton does, calls `fetch` on it with the engine's TLK,
// destroys it. Probe for tests (plays nothing by itself). False if the manifest bytes differ.
bool WithFetchedStrref(uint32_t strref, TlkFetchFn fetch);

// The sound listener (CGameArea::SetListenPosition, every frame) scans the visibility map with no bound and reads
// past its end when the view reaches past the bottom of the area (map screen, zoomed-in view at the edge): a crash
// when that memory is not mapped. The guard hooks it: a scan that stays inside runs the engine's own function, one
// that would leave the map is done by modules/sound/listen_logic.h with the cells past the end unexplored.
bool InstallListenGuard();
void SetListenGuardOn(bool on);  // probe: off = every call goes to the engine (the crash comes back)
// Probe: every cell of the map reads as unexplored to the guard (a fresh area), so the map screen's view takes the
// guarded path. Only for tests.
void SetListenGuardUnexplored(bool on);
struct ListenGuardStats {
  bool installed = false, on = false;
  uint64_t calls = 0, guarded = 0;     // engine calls seen; calls whose scan would have left the map
  int64_t past = 0;                    // cells past the end that were not read
  int last_index = -1, map_cells = -1; // largest index the last guarded scan wanted, and the map's size
  int view_x = 0, view_y = 0, rect_w = 0, rect_h = 0, vis_w = 0, vis_h = 0;  // the last call's view and map
};
ListenGuardStats ListenGuardState();
// Test probe (page heap for one buffer): on = the visible area's visibility map is copied to the end of a page with a
// no-access page after it, so any read past its end faults at once (the reporter's unlucky heap layout, every time);
// off = copied back to the engine's own buffer. Must be off before the area is unloaded. Returns the map's bytes, 0 = no.
int VisMapGuardPage(bool on);

}  // namespace pstf::engine
