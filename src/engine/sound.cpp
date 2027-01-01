// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/sound.h"

#include "platform/platform.h"

#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/combat.h"
#include "engine/sound_internal.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/sound/listen_logic.h"
#include "modules/sound/sound_logic.h"

namespace pstf::engine {
namespace {

bool Checked(std::initializer_list<uint32_t> rvas) {
  for (uint32_t rva : rvas)
    for (const auto& s : sym::kAll)
      if (s.rva == rva && !CheckSymbol(s)) return false;
  return true;
}

}  // namespace

bool SetStartVoices(const uint8_t* mov_edx) {
  if (!Checked({sym::kRvaStartVoices, sym::kRvaRestartVoices})) return false;
  bool ok = true;
  uint8_t code[5];
  std::memcpy(code, mov_edx, sizeof code);
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaStartVoices || s.rva == sym::kRvaRestartVoices) {
      code[0] = s.bytes[0];  // the engine's own register: edx on Windows, esi on Linux
      ok = PatchCode(s, code, sizeof code) && ok;
    }
  return ok;
}

MixerVoices ReadMixerVoices() {
  static const bool ok = Checked({sym::kRvaPlayMixerLoad});
  void* m = ok ? Mixer() : nullptr;
  if (!m) return {};
  const uint64_t imp = *reinterpret_cast<const uint64_t*>(m);
  if (!PlausiblePtr(imp)) return {};
  return {*reinterpret_cast<const int*>(imp + sym::kOffMixerMaxVoices),
          *reinterpret_cast<const int*>(imp + sym::kOffMixerVoiceCount)};
}

int FreeSoundSources() {
  using GenFn = void(__cdecl*)(int n, uint32_t* ids);
  using DeleteFn = void(__cdecl*)(int n, const uint32_t* ids);
  using ErrorFn = int(__cdecl*)();
  const auto gen = reinterpret_cast<GenFn>(plat::AlProc("alGenSources"));
  const auto del = reinterpret_cast<DeleteFn>(plat::AlProc("alDeleteSources"));
  const auto err = reinterpret_cast<ErrorFn>(plat::AlProc("alGetError"));
  if (!gen || !del || !err) return -1;
  uint32_t ids[256] = {};
  int n = 0;
  err();  // an older error of the engine's is not ours
  while (n < 256) {
    gen(1, &ids[n]);
    if (err() != 0) break;
    ++n;
  }
  if (n) del(n, ids);
  return n;
}

bool RestartSound() {
  if (!Checked({sym::kRvaInitSound, sym::kRvaUninitSound})) return false;
  using Fn = char(__fastcall*)(void* chitin);
  void* chitin = *reinterpret_cast<void* const*>(sym::kVaBaldurChitin);
  if (!PlausiblePtr(reinterpret_cast<uint64_t>(chitin))) return false;
  return reinterpret_cast<Fn>(Va(sym::kRvaUninitSound))(chitin) && reinterpret_cast<Fn>(Va(sym::kRvaInitSound))(chitin);
}

// --- one copy of each sound ---------------------------------------------------------------------------------------
namespace {

using AddSoundFn = void(__fastcall*)(void* mixer, void* snd);
AddSoundFn g_add_sound = nullptr;
SameSoundStats g_same;
int g_same_logs = 40;

sound::SoundLedger g_ledger;
std::map<std::string, uint32_t> g_starts;  // by file name
void (*g_on_start)(uint64_t imp) = nullptr;
void (*g_on_voice)(void* snd, uint64_t imp) = nullptr;

bool StillOurs(const sound::Voice& v) { return AlApi().is_source(v.source) && SourcePlaysOurs({v.source, v.buffer}); }

void __fastcall AddSoundDetour(void* mixer, void* snd) {
  const uint64_t s = reinterpret_cast<uint64_t>(snd);
  const uint64_t imp = PlausiblePtr(s) ? *reinterpret_cast<const uint64_t*>(s + kSoundImp) : 0;
  if (PlausiblePtr(imp)) {
    if (g_on_voice) g_on_voice(snd, imp);
    if (g_on_start) g_on_start(imp);
    sound::Voice v;
    std::memcpy(v.sound.res.data(), reinterpret_cast<const void*>(imp + kImpResRef), v.sound.res.size());
    v.sound.looping = *reinterpret_cast<const int*>(imp + sym::kOffSoundImpLooping) != 0;
    v.source = *reinterpret_cast<const uint32_t*>(imp + kImpSource);
    v.buffer = *reinterpret_cast<const uint32_t*>(imp + kImpBuffer);
    ++g_starts[std::string(v.sound.res.data(), strnlen(v.sound.res.data(), v.sound.res.size()))];
    // kept up to date with the switch off too, so turning it on in game knows what plays
    const std::vector<sound::Voice> copies = g_ledger.Add(v, StillOurs);
    std::vector<uint32_t> playing;  // earlier copies still heard, oldest first
    if (g_same.on)
      for (const sound::Voice& o : copies)
        if (AlGet(o.source, kAlSourceState) == kAlPlaying) playing.push_back(o.source);
    const size_t n = sound::CopiesToCut(playing.size(), g_same.copies);
    for (size_t i = 0; i < n; ++i) {
      AlApi().stop(playing[i]);  // the mixer drops it as a finished sound
      ++g_same.cuts;
      std::memcpy(g_same.last, v.sound.res.data(), v.sound.res.size());
      if (g_same_logs > 0) {
        --g_same_logs;
        Log("sound: %s starts again, its earlier copy is cut (%d at once)", g_same.last, g_same.copies);
      }
    }
  }
  g_add_sound(mixer, snd);
}

}  // namespace

void SetSoundStart(void (*fn)(uint64_t)) { g_on_start = fn; }
void SetVoiceStart(void (*fn)(void*, uint64_t)) { g_on_voice = fn; }

bool InstallSameSoundCut() {
  if (g_same.installed) return true;
  if (!AlApi().ok) return false;
  for (const auto& s : sym::kAll) {
    if (s.rva != sym::kRvaMixerAddSound) continue;
    const uint64_t tramp = InlineHook(s, sym::kMixerAddSoundCopy, reinterpret_cast<void*>(&AddSoundDetour));
    if (!tramp) return false;
    g_add_sound = reinterpret_cast<AddSoundFn>(tramp);
    g_same.installed = true;
    return true;
  }
  return false;
}

void SetSameSoundCut(bool on) { g_same.on = on; }

void SetSameSoundCopies(int copies) { g_same.copies = sound::SameSoundCopies(copies); }

SameSoundStats SameSoundState() { return g_same; }

uint32_t SoundStarts(const char* resref) {
  const auto it = g_starts.find(resref);
  return it == g_starts.end() ? 0 : it->second;
}

std::string SoundStartList() {
  std::string out;
  for (const auto& [res, n] : g_starts) out += res + ":" + std::to_string(n) + ";";
  return out;
}

int StopCopies(const char* resref) {
  if (!g_same.installed) return 0;
  const sound::PlayingSound want = sound::NamedSound(resref);
  int n = 0;
  for (const sound::Voice& v : g_ledger.voices())
    if (sound::SameFile(want, v.sound) && StillOurs(v) && AlGet(v.source, kAlSourceState) == kAlPlaying) AlApi().stop(v.source), ++n;
  return n;
}

int CopiesPlaying(const char* resref) {
  if (!g_same.installed) return -1;
  const sound::PlayingSound want = sound::NamedSound(resref);
  int n = 0;
  for (const sound::Voice& v : g_ledger.voices())
    if (sound::SameFile(want, v.sound) && StillOurs(v) && AlGet(v.source, kAlSourceState) == kAlPlaying) ++n;
  return n;
}

// --- listen guard ---------------------------------------------------------------------------------------------
namespace {

using ListenFn = uint64_t(__fastcall*)(void* area);
using MixerListenFn = uint64_t(__fastcall*)(void* mixer, int32_t x, int32_t y, int32_t z);
ListenFn g_listen_orig = nullptr;
MixerListenFn g_mixer_listen = nullptr;
bool g_listen_on = true;
bool g_listen_unexplored = false;  // test probe
ListenGuardStats g_listen;
uint64_t g_listen_logged_area = 0;
int g_listen_logs = 20;

template <class T>
T Rd(uint64_t va) {
  return *reinterpret_cast<const volatile T*>(va);
}

uint64_t __fastcall ListenDetour(void* area_ptr) {
  ++g_listen.calls;
  const uint64_t area = reinterpret_cast<uint64_t>(area_ptr);
  if (!g_listen_on || !PlausiblePtr(area)) return g_listen_orig(area_ptr);
  const uint64_t vis = area + sym::kOffAreaVisMap;
  const uint64_t tiles = Rd<uint64_t>(vis);
  sound::ListenView v;
  v.view_x = Rd<int32_t>(area + sym::kOffAreaViewX);
  v.view_y = Rd<int32_t>(area + sym::kOffAreaViewY);
  v.rect_w = Rd<int32_t>(area + sym::kOffAreaRect + 8) - Rd<int32_t>(area + sym::kOffAreaRect);
  v.rect_h = Rd<int32_t>(area + sym::kOffAreaRect + 12) - Rd<int32_t>(area + sym::kOffAreaRect + 4);
  v.vis_w = Rd<int16_t>(vis + sym::kOffVisWidth);
  v.vis_h = Rd<int16_t>(vis + sym::kOffVisHeight);
  g_listen.view_x = v.view_x, g_listen.view_y = v.view_y, g_listen.rect_w = v.rect_w, g_listen.rect_h = v.rect_h;
  g_listen.vis_w = v.vis_w, g_listen.vis_h = v.vis_h;
  // The tile words need only 2-byte alignment: PlausiblePtr (8-aligned) would hand an odd-placed map to the engine.
  if (tiles < 0x10000 || tiles >= 0x00007FFFFFFF0000ull || (tiles & 1) || v.vis_w <= 0 || v.vis_h <= 0)
    return g_listen_orig(area_ptr);
  const sound::ListenResult r = sound::ListenScan(
      v, [&](uint16_t i) { return !g_listen_unexplored && (Rd<uint16_t>(tiles + 2ull * i) & 0x8000) != 0; }, true);
  if (r.past_end == 0) return g_listen_orig(area_ptr);  // the engine reads only cells of the map: its own call
  ++g_listen.guarded;
  g_listen.past += r.past_end;
  g_listen.last_index = r.last_index;
  g_listen.map_cells = v.vis_w * v.vis_h;
  if (area != g_listen_logged_area && g_listen_logs > 0) {
    --g_listen_logs;
    g_listen_logged_area = area;
    Log("sound: listener: %.8s view %d,%d rect %dx%d would read %d cells past the visibility map (index %d of %d, "
        "%dx%d cells); those count as unexplored, listener at %d,%d",
        reinterpret_cast<const char*>(area + sym::kOffAreaWed), v.view_x, v.view_y, v.rect_w, v.rect_h, r.past_end,
        r.last_index, v.vis_w * v.vis_h, v.vis_w, v.vis_h, r.x, r.y);
  }
  const uint64_t chitin = Rd<uint64_t>(sym::kVaBaldurChitin);
  const uint64_t mixer = PlausiblePtr(chitin) ? Rd<uint64_t>(chitin + sym::kOffChitinMixer) : 0;
  if (!PlausiblePtr(mixer)) return 0;
  return g_mixer_listen(reinterpret_cast<void*>(mixer), r.x, r.y, 0);
}

}  // namespace

bool InstallListenGuard() {
  if (!Checked({sym::kRvaSetListen, sym::kRvaSetListenMixer, sym::kRvaSetListenJmp, sym::kRvaMixerSetListen,
                sym::kRvaVisMapLea, sym::kRvaVisMasks}))
    return false;
  const sym::Symbol* s = nullptr;
  for (const auto& x : sym::kAll)
    if (x.rva == sym::kRvaSetListen) s = &x;
  if (!s) return false;
  g_mixer_listen = reinterpret_cast<MixerListenFn>(Va(sym::kRvaMixerSetListen));
  const uint64_t tramp = InlineHook(*s, sym::kSetListenCopy, reinterpret_cast<void*>(&ListenDetour));
  if (!tramp) return false;
  g_listen_orig = reinterpret_cast<ListenFn>(tramp);
  g_listen.installed = true;
  return true;
}

void SetListenGuardOn(bool on) { g_listen_on = on; }
void SetListenGuardUnexplored(bool on) { g_listen_unexplored = on; }

ListenGuardStats ListenGuardState() {
  ListenGuardStats s = g_listen;
  s.on = g_listen_on && g_listen.installed;
  return s;
}

namespace {
uint64_t g_gp_area = 0, g_gp_orig = 0, g_gp_block = 0, g_gp_buf = 0;
size_t g_gp_bytes = 0;
}  // namespace

int VisMapGuardPage(bool on) {
  if (!on) {
    if (!g_gp_block) return 0;
    if (Rd<uint64_t>(g_gp_area + sym::kOffAreaVisMap) == g_gp_buf) {
      std::memcpy(reinterpret_cast<void*>(g_gp_orig), reinterpret_cast<void*>(g_gp_buf), g_gp_bytes);
      *reinterpret_cast<uint64_t*>(g_gp_area + sym::kOffAreaVisMap) = g_gp_orig;
    }
    plat::FreeBeforeGuard(reinterpret_cast<void*>(g_gp_block), g_gp_bytes);
    const int n = static_cast<int>(g_gp_bytes);
    g_gp_block = g_gp_buf = g_gp_orig = g_gp_area = 0;
    return n;
  }
  if (g_gp_block) return static_cast<int>(g_gp_bytes);
  const uint64_t area = VisibleAreaKey();
  if (!PlausiblePtr(area)) return 0;
  const uint64_t tiles = Rd<uint64_t>(area + sym::kOffAreaVisMap);
  const int w = Rd<int16_t>(area + sym::kOffAreaVisMap + sym::kOffVisWidth);
  const int h = Rd<int16_t>(area + sym::kOffAreaVisMap + sym::kOffVisHeight);
  if (!PlausiblePtr(tiles) || w <= 0 || h <= 0) return 0;
  const size_t bytes = size_t(w) * size_t(h) * 2;
  void* block = plat::AllocBeforeGuard(bytes);
  if (!block) return 0;
  const uint64_t buf = reinterpret_cast<uint64_t>(block);
  std::memcpy(reinterpret_cast<void*>(buf), reinterpret_cast<void*>(tiles), bytes);
  *reinterpret_cast<uint64_t*>(area + sym::kOffAreaVisMap) = buf;
  g_gp_area = area, g_gp_orig = tiles, g_gp_block = reinterpret_cast<uint64_t>(block), g_gp_buf = buf, g_gp_bytes = bytes;
  return static_cast<int>(bytes);
}

}  // namespace pstf::engine
