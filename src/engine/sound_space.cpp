// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/sound_space.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "core/log.h"
#include "core/patch.h"
#include "engine/combat.h"
#include "engine/sound_internal.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/sound/space_logic.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {

constexpr int kAlPosition = 0x1004, kAlReferenceDistance = 0x1020, kAlDirectFilter = 0x20005, kAlAuxSend = 0x20006;
constexpr int kAlSourceRelative = 0x202, kAlMinGain = 0x100D, kAlMaxGain = 0x100E, kAlRolloff = 0x1021;
constexpr int kAlSpatialize = 0x1214, kAlSpatializeAuto = 2;  // AL_SOFT_source_spatialize: AL_SOURCE_SPATIALIZE_SOFT, AL_AUTO_SOFT
constexpr int kAlFilterType = 0x8001, kAlLowpass = 1, kAlLowpassGain = 1, kAlLowpassTreble = 2;
constexpr int kAlEffectType = 0x8001, kAlReverb = 1, kAlSlotEffect = 1, kAlSlotGain = 2;
constexpr int kReverbDensity = 1, kReverbDiffusion = 2, kReverbGain = 3, kReverbTreble = 4, kReverbDecay = 5, kReverbDecayTreble = 6,
              kReverbEarly = 7, kReverbEarlyDelay = 8, kReverbLate = 9, kReverbLateDelay = 10;

struct Efx {
  void(__cdecl* listener3f)(int, float, float, float) = nullptr;
  void(__cdecl* get3f)(uint32_t, int, float*, float*, float*) = nullptr;
  void(__cdecl* set3i)(uint32_t, int, int, int, int) = nullptr;
  void*(__cdecl* context)() = nullptr;
  void*(__cdecl* device)(void*) = nullptr;
  char(__cdecl* has)(void*, const char*) = nullptr;
  void(__cdecl* suspend)(void*) = nullptr;
  void(__cdecl* resume)(void*) = nullptr;
  void*(__cdecl* proc)(const char*) = nullptr;
  bool ok = false;
};
const Efx& Al3d() {
  static const Efx a = [] {
    Efx x;
    const auto get = [](auto* f, const char* n) { return (*f = reinterpret_cast<std::remove_reference_t<decltype(*f)>>(plat::AlProc(n))) != nullptr; };
    x.ok = get(&x.listener3f, "alListener3f") && get(&x.get3f, "alGetSource3f") && get(&x.set3i, "alSource3i") &&
           get(&x.context, "alcGetCurrentContext") && get(&x.device, "alcGetContextsDevice") && get(&x.has, "alcIsExtensionPresent") &&
           get(&x.suspend, "alcSuspendContext") && get(&x.resume, "alcProcessContext") && get(&x.proc, "alGetProcAddress");
    return x;
  }();
  return a;
}

// Objects of the running context: made again for a new mixer (world map travel starts one).
struct Effects {
  void* context = nullptr;
  bool ok = false;
  uint32_t filter = 0, effect = 0, slot = 0;
  void(__cdecl* filterf)(uint32_t, int, float) = nullptr;
  void(__cdecl* effectf)(uint32_t, int, float) = nullptr;
  void(__cdecl* sloti)(uint32_t, int, int) = nullptr;
  void(__cdecl* slotf)(uint32_t, int, float) = nullptr;
};
Effects g_fx;
float g_echo[3] = {0, 1, 0.5f};

void ApplyEcho() {
  if (!g_fx.ok) return;
  if (g_echo[0] > 0) {
    const std::pair<int, float> v[] = {{kReverbDensity, 1}, {kReverbDiffusion, 1}, {kReverbGain, 0.32f}, {kReverbTreble, 0.7f},
                                       {kReverbDecay, g_echo[1]}, {kReverbDecayTreble, g_echo[2]}, {kReverbEarly, 0.3f},
                                       {kReverbEarlyDelay, 0.012f}, {kReverbLate, 1.26f}, {kReverbLateDelay, 0.02f}};
    for (const auto& [what, x] : v) g_fx.effectf(g_fx.effect, what, x);
    g_fx.sloti(g_fx.slot, kAlSlotEffect, static_cast<int>(g_fx.effect));
  }
  g_fx.slotf(g_fx.slot, kAlSlotGain, g_echo[0]);
}

bool Ready() {
  if (!Al3d().ok) return false;
  void* ctx = Al3d().context();
  if (!ctx) return false;
  if (ctx == g_fx.context) return g_fx.ok;
  g_fx = {};
  g_fx.context = ctx;
  if (!Al3d().has(Al3d().device(ctx), "ALC_EXT_EFX")) return false;
  using Gen = void(__cdecl*)(int, uint32_t*);
  using SetI = void(__cdecl*)(uint32_t, int, int);
  const auto p = [](const char* n) { return Al3d().proc(n); };
  const auto gen_f = reinterpret_cast<Gen>(p("alGenFilters")), gen_e = reinterpret_cast<Gen>(p("alGenEffects")),
             gen_s = reinterpret_cast<Gen>(p("alGenAuxiliaryEffectSlots"));
  const auto filteri = reinterpret_cast<SetI>(p("alFilteri")), effecti = reinterpret_cast<SetI>(p("alEffecti"));
  g_fx.filterf = reinterpret_cast<decltype(g_fx.filterf)>(p("alFilterf"));
  g_fx.effectf = reinterpret_cast<decltype(g_fx.effectf)>(p("alEffectf"));
  g_fx.sloti = reinterpret_cast<SetI>(p("alAuxiliaryEffectSloti"));
  g_fx.slotf = reinterpret_cast<decltype(g_fx.slotf)>(p("alAuxiliaryEffectSlotf"));
  if (!gen_f || !gen_e || !gen_s || !filteri || !effecti || !g_fx.filterf || !g_fx.effectf || !g_fx.sloti || !g_fx.slotf) return false;
  gen_f(1, &g_fx.filter);
  gen_e(1, &g_fx.effect);
  gen_s(1, &g_fx.slot);
  if (!g_fx.filter || !g_fx.effect || !g_fx.slot) return false;
  filteri(g_fx.filter, kAlFilterType, kAlLowpass);
  effecti(g_fx.effect, kAlEffectType, kAlReverb);
  g_fx.ok = true;
  ApplyEcho();
  return true;
}

float g_scale = 1;
int g_view_w = 0, g_view_h = 0;
int g_ear[3] = {-1, -1, 0};  // where the engine last put the listener
bool g_ear_known = false;
HearingStats g_stats;
void (*g_new_sound)(const PlacedSound&) = nullptr;

using Live = sound::LiveSound;
std::vector<Live> g_live;
bool StillPlays(const Live& l) { return SourcePlaysOurs({l.source, l.buffer}); }
std::set<uint32_t> g_wet;  // sources we gave a low-pass or an echo send (MuffleSound): the mixer reuses them
bool g_dry_on = true;      // probe PSTF_SoundDry(0): the A/B (sounds with no place keep what the last sound left)
DryStats g_dry;
int g_odd_logs = 8;

// Full-volume distances we set for the zoom (screen_distance): what the source had before (the engine's) and ours. A reused source kept
// ours: zoomed in once, every later sound on it came out quieter than the engine asked, also once the zoom was back.
struct Near {
  float engine, ours;
};
std::map<uint32_t, Near> g_near;
bool Same(float a, float b) { return std::fabs(a - b) < 0.001f; }
float RefDistance(uint32_t source) {
  float v = 0;
  AlApi().getf(source, kAlReferenceDistance, &v);
  return v;
}
void SetNear(uint32_t source, float v) {
  const float now = RefDistance(source);
  auto it = g_near.find(source);
  if (it == g_near.end()) it = g_near.emplace(source, Near{now, v}).first;
  else if (!Same(now, it->second.ours)) it->second.engine = now;  // the engine set it again since: that is its own
  it->second.ours = v;
  AlApi().setf(source, kAlReferenceDistance, v);
}
// Back to the engine's, unless the engine has set it again since (then that stands).
bool RestoreNear(uint32_t source) {
  const auto it = g_near.find(source);
  if (it == g_near.end()) return false;
  const bool ours = Same(RefDistance(source), it->second.ours);
  if (ours) AlApi().setf(source, kAlReferenceDistance, it->second.engine);
  g_near.erase(it);
  return ours;
}

template <class T>
T& At(uint64_t p, size_t off) {
  return *reinterpret_cast<T*>(p + off);
}
int EngineRange() { return std::max<int>(768, *reinterpret_cast<const uint16_t*>(sym::kVaScreenHeight)); }

void PlaceEar() {
  if (g_ear_known) Al3d().listener3f(kAlPosition, float(g_ear[0]), float(g_ear[1]), -sound::kEarHeight * g_scale);
}

using ListenAtFn = uint64_t(__fastcall*)(void* mixer, int32_t x, int32_t y, int32_t z);
ListenAtFn g_listen_at = nullptr;
uint64_t __fastcall ListenAtDetour(void* mixer, int32_t x, int32_t y, int32_t z) {
  void* ctx = g_scale != 1 && Al3d().ok ? Al3d().context() : nullptr;
  g_ear[0] = x, g_ear[1] = y, g_ear_known = true;
  if (!ctx) return g_listen_at(mixer, x, y, z);
  Al3d().suspend(ctx);  // the engine's height is never heard in between
  const uint64_t r = g_listen_at(mixer, x, y, z);
  PlaceEar();
  Al3d().resume(ctx);
  return r;
}

void Widen(uint64_t imp) {
  if (!g_view_w || !PlausiblePtr(imp) || At<int32_t>(imp, kImpRange) != EngineRange()) return;
  At<int32_t>(imp, kImpRange) = sound::HeardWithin(EngineRange(), g_view_w, g_view_h);
  ++g_stats.widened;
}
using PlayAtFn = int64_t(__fastcall*)(uint64_t self, int x, int y, int z, int loop);
PlayAtFn g_play_at = nullptr;
int64_t __fastcall PlayAtDetour(uint64_t imp, int x, int y, int z, int loop) {
  Widen(imp);
  return g_play_at(imp, x, y, z, loop);
}
#ifdef PSTF_LINUX_GAME
PlayAtFn g_sound_play_at = nullptr;
int64_t SoundPlayAtDetour(uint64_t snd, int x, int y, int z, int loop) {
  if (PlausiblePtr(snd)) Widen(At<uint64_t>(snd, kSoundImp));
  return g_sound_play_at(snd, x, y, z, loop);
}
#endif

// A sound with no place (dialogue, a creature's answers, rolls, buttons) is heard as it is, at its slider's full level: relative to
// the listener at its ear, no fall-off with distance, not turned into a direction (AL_SOFT_source_spatialize), no low-pass, no
// echo. What we change is undone when the source plays a placed sound again (UnFlatten). The engine's own settings are read
// first, for the log and the probe.
struct Flat {
  float rolloff;
};
std::map<uint32_t, Flat> g_flat;
struct FlatApi {
  void(__cdecl* set3f)(uint32_t, int, float, float, float) = nullptr;
  bool spatialize = false;
  bool ok = false;
};
const FlatApi& Flats() {
  static const FlatApi a = [] {
    FlatApi x;
    x.set3f = reinterpret_cast<decltype(x.set3f)>(plat::AlProc("alSource3f"));
    using HasFn = char(__cdecl*)(const char*);
    const auto has = reinterpret_cast<HasFn>(plat::AlProc("alIsExtensionPresent"));
    x.spatialize = has && has("AL_SOFT_source_spatialize");
    x.ok = x.set3f && AlApi().ok;
    return x;
  }();
  return a;
}

void Flatten(uint32_t source) {
  if (!Flats().ok) return;
  float rolloff = 1;
  AlApi().getf(source, kAlRolloff, &rolloff);
  if (!g_flat.count(source)) g_flat[source] = {rolloff};
  else if (rolloff != 0) g_flat[source].rolloff = rolloff;  // the engine set it again since
  AlApi().seti(source, kAlSourceRelative, 1);
  Flats().set3f(source, kAlPosition, 0, 0, 0);
  AlApi().setf(source, kAlRolloff, 0);
  if (Flats().spatialize) AlApi().seti(source, kAlSpatialize, 0);
  if (Ready()) {
    AlApi().seti(source, kAlDirectFilter, 0);
    Al3d().set3i(source, kAlAuxSend, 0, 0, 0);
  }
  g_wet.erase(source);
  ++g_dry.flattened;
}

// A placed sound on a source we flattened: a point of the map again, its distance fall-off and direction back (unless the engine set
// them again itself).
void UnFlatten(uint32_t source) {
  const auto it = g_flat.find(source);
  if (it == g_flat.end()) return;
  AlApi().seti(source, kAlSourceRelative, 0);
  float rolloff = 1;
  AlApi().getf(source, kAlRolloff, &rolloff);
  if (rolloff == 0) AlApi().setf(source, kAlRolloff, it->second.rolloff);
  if (Flats().spatialize) AlApi().seti(source, kAlSpatialize, kAlSpatializeAuto);
  g_flat.erase(it);
  ++g_dry.unflattened;
}

void StartedUnplaced(uint64_t imp, uint32_t source) {
  if (!source) return;
  ++g_dry.unplaced;
  float gain = 0, low = 0, high = 1;
  AlApi().getf(source, kAlGain, &gain);
  AlApi().getf(source, kAlMinGain, &low);
  AlApi().getf(source, kAlMaxGain, &high);
  const bool relative = AlGet(source, kAlSourceRelative) != 0;
  g_dry.not_relative += !relative;
  g_dry.low_gain += low > 0;
  g_dry.high_gain += high != 1;
  g_dry.last_gain = gain;
  if ((!relative || low > 0 || high != 1) && g_odd_logs > 0) {
    --g_odd_logs;
    char name[9] = {};
    std::copy_n(reinterpret_cast<const char*>(imp + kImpResRef), 8, name);
    Log("sound: %s plays with no place: gain %.3f, lowest gain %.3f, highest %.3f, %s%s", name, gain, low, high,
        relative ? "relative to the listener" : "at a point of the map", g_dry_on ? " (made flat)" : "");
  }
  const bool inherited = g_wet.count(source) != 0;
  g_dry.inherited += inherited;
  if (!g_dry_on) return;
  g_dry.near_back += RestoreNear(source);
  g_dry.made_dry += inherited;
  Flatten(source);
}

void Started(uint64_t imp) {
  const sound::VoiceStart how = sound::StartFor(At<int32_t>(imp, kImpPlaced) != 0, g_scale);
  const int range = At<int32_t>(imp, kImpRange);
  const Live l{At<uint32_t>(imp, kImpSource), At<uint32_t>(imp, kImpBuffer),
               range != EngineRange() && range != sound::HeardWithin(EngineRange(), g_view_w, g_view_h)};
  if (!l.source) return;
  sound::SoundStarted(g_live, l, !how.dry, StillPlays);
  if (how.dry) return StartedUnplaced(imp, l.source);
  UnFlatten(l.source);
  g_stats.height = sound::kEarHeight * g_scale;
  g_stats.near_distance = sound::kNearDistance * g_scale;
  ++g_stats.started;
  if (how.near) SetNear(l.source, sound::kNearDistance * g_scale);
  else if (g_dry_on) g_dry.near_back += RestoreNear(l.source);
  g_dry.placed_near = RefDistance(l.source);
  AlApi().getf(l.source, kAlRolloff, &g_dry.placed_rolloff);
  g_dry.placed_relative = AlGet(l.source, kAlSourceRelative) != 0;
  if (g_new_sound) g_new_sound({l.source, At<int32_t>(imp, 0x38), At<int32_t>(imp, 0x3C), l.own_range});  // place: win 140494F44
}

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

}  // namespace

ViewSize ReadView() {
  ViewSize v;
  const uint64_t area = VisibleAreaKey();
  int x = 0, y = 0;
  if (!area || !ViewCenter(&x, &y)) return v;  // checks the offsets below
  v.area = area;
  v.w = At<int32_t>(area, sym::kOffAreaRect + 8) - At<int32_t>(area, sym::kOffAreaRect);
  v.h = At<int32_t>(area, sym::kOffAreaRect + 12) - At<int32_t>(area, sym::kOffAreaRect + 4);
  char name[9] = {};
  std::copy_n(reinterpret_cast<const char*>(area + sym::kOffAreaRes), 8, name);
  v.name = name;
  return v;
}

bool InstallHearing() {
  if (!Al3d().ok || !InstallSameSoundCut()) return false;
  const sym::Symbol *play = Find(sym::kRvaImpPlayAt), *listen = Find(sym::kRvaMixerSetListen);
  if (!play || !listen || !CheckSymbol(*play) || !CheckSymbol(*listen)) return false;
#ifdef PSTF_LINUX_GAME
  const sym::Symbol* snd = Find(sym::kRvaSoundPlayAt);
  if (!snd || !CheckSymbol(*snd)) return false;
  g_sound_play_at = reinterpret_cast<PlayAtFn>(InlineHook(*snd, 0, reinterpret_cast<void*>(&SoundPlayAtDetour)));
  if (!g_sound_play_at) return false;
#endif
  g_play_at = reinterpret_cast<PlayAtFn>(InlineHook(*play, sym::kImpPlayAtCopy, reinterpret_cast<void*>(&PlayAtDetour)));
  g_listen_at = reinterpret_cast<ListenAtFn>(InlineHook(*listen, sym::kMixerSetListenCopy, reinterpret_cast<void*>(&ListenAtDetour)));
  SetSoundStart(&Started);
  return g_play_at && g_listen_at;
}

void SetHearing(float scale, int view_w, int view_h) {
  g_view_w = view_w, g_view_h = view_h;
  if (scale == g_scale) return;
  g_scale = scale;
  void* ctx = Al3d().context();
  if (!ctx) return;
  Al3d().suspend(ctx);
  PlaceEar();
  for (const Live& l : g_live)
    if (!SourcePlaysOurs({l.source, l.buffer})) continue;
    else if (scale != 1) SetNear(l.source, sound::kNearDistance * scale);
    else g_dry.near_back += RestoreNear(l.source);
  Al3d().resume(ctx);
}

std::vector<PlacedSound> PlayingSounds() {
  std::vector<PlacedSound> out;
  for (const Live& l : g_live) {
    g_dry.music_matched += AlApi().is_source(l.source) && AlGet(l.source, kAlSourceType) == kAlStreaming &&
                           AlGet(l.source, kAlBuffer) == static_cast<int>(l.buffer);
    if (!AlApi().is_source(l.source) || !SourcePlaysOurs({l.source, l.buffer}) || AlGet(l.source, kAlSourceState) != kAlPlaying) continue;
    float x = 0, y = 0, z = 0;
    Al3d().get3f(l.source, kAlPosition, &x, &y, &z);
    out.push_back({l.source, int(x), int(y), l.own_range});
  }
  return out;
}

void SetNewSound(void (*fn)(const PlacedSound&)) { g_new_sound = fn; }
bool FiltersReady() { return Ready(); }

void MuffleSound(uint32_t source, float gain, float treble) {
  if (!Ready()) return;
  g_dry.taken_for_placed += g_flat.count(source) != 0;
  g_dry.music_filtered += AlGet(source, kAlSourceType) == kAlStreaming;
  const bool open = gain >= 1 && treble >= 1;
  if (!open) {
    g_fx.filterf(g_fx.filter, kAlLowpassGain, gain);
    g_fx.filterf(g_fx.filter, kAlLowpassTreble, treble);
  }
  const int f = open ? 0 : static_cast<int>(g_fx.filter);  // the source takes a copy of the numbers
  AlApi().seti(source, kAlDirectFilter, f);
  Al3d().set3i(source, kAlAuxSend, static_cast<int>(g_fx.slot), 0, f);
  g_wet.insert(source);
}

void SetDryUnplaced(bool on) { g_dry_on = on; }
DryStats DryState() {
  DryStats s = g_dry;
  s.on = g_dry_on;
  return s;
}

std::string StreamSources() {
  std::string out;
  for (uint32_t s = 1; s <= 1024; ++s)
    if (AlApi().is_source(s) && AlGet(s, kAlSourceType) == kAlStreaming)
      out += std::to_string(s) + ":" + std::to_string(AlGet(s, kAlBuffer)) + " " + std::to_string(AlGet(s, kAlSourceState) - 0x1010) + " " +
             std::to_string(AlGet(s, kAlSourceRelative)) + ";";
  out += " |";
  for (const Live& l : g_live) out += " " + std::to_string(l.source) + ":" + std::to_string(l.buffer) + ";";
  return out;
}

void SetEcho(float gain, float decay, float treble) {
  g_echo[0] = gain, g_echo[1] = decay, g_echo[2] = treble;
  if (Ready()) ApplyEcho();
}

HearingStats Hearing() { return g_stats; }

}  // namespace pstf::engine
