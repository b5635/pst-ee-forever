// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/sound.h"

#include <windows.h>

#include <cctype>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/combat.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/sound/listen_logic.h"
#include "modules/sound/sound_logic.h"

namespace pstf::engine {
namespace {

// STR_RES layout: CString m_szText at +0x00, CSound m_cSound at +0x08.
//   lin CTlkTable::Fetch 673C70: "v6 = (char*)a3 + 8" passed to CSound::SetResRef.
//   win CGameTrigger::OnActionButton 1402196D3/1402196E7: CSound at rbp-258h, STR_RES at rbp-260h.
constexpr size_t kStrResSound = 0x08;
// MFC-style CString: data pointer; length is the int at data-8.
//   win 140219701..140219705: "mov rax,[STR_RES]; cmp [rax-8], esi; jz (skip display)".
constexpr ptrdiff_t kCStringLength = -8;
// CSound -> CSoundImp* at +0x18 (every win CSound wrapper starts "mov reg,[rcx+18h]");
// CSoundImp CResRef at +0x10 (win Play body 140494C44 "lea rcx,[rdi+10h]; call CResRef::GetResRef").
constexpr size_t kSoundImp = 0x18;
constexpr size_t kImpResRef = 0x10;
// CSoundImp OpenAL source id at +0x68, set by Play: win CSoundImp::Stop 140495AE0 "mov ecx,[rbx+68h]; ... call
// cs:__imp_alSourceStop" (lin 66B490 L19 `alSourceStop()` with this+26 dwords as the test).
constexpr size_t kImpSource = 0x68;
constexpr size_t kImpBuffer = 0x6C;  // win CSoundImp::ExclusivePlay 140494765 "lea rdx,[rdi+6Ch]; call alGenBuffers"

using SetChannelFn = int(__fastcall*)(void* snd, int channel, void* area);
using SetResRefFn = void*(__fastcall*)(void* snd, const char* resref, int, int);
using SetFireForgetFn = int(__fastcall*)(void* snd, int on);
using PlayFn = int(__fastcall*)(void* snd, int replay);
using PlayAtFn = int(__fastcall*)(void* snd, int x, int y, int z, int replay);
using GetPlayTimeFn = uint32_t(__fastcall*)(void* snd);

// SNDCHANN.2DA row 0: NARRATIO, VOLUME 100, 3D_SOUND 0 (sym::kChannelNarration).
using ClearChannelFn = void(__fastcall*)(void* mixer, int channel);
using VoiceChannelFn = int(__fastcall*)(void* voice);
using SoundCtorFn = void*(__fastcall*)(void* snd);
using SoundDtorFn = void(__fastcall*)(void* snd);
using CStringDtorFn = void(__fastcall*)(void* str);

bool Checked(std::initializer_list<uint32_t> rvas) {
  for (uint32_t rva : rvas)
    for (const auto& s : sym::kAll)
      if (s.rva == rva && !CheckSymbol(s)) return false;
  return true;
}

void* Mixer() {
  void* m = *reinterpret_cast<void* const*>(sym::kVaSoundMixer);
  return PlausiblePtr(reinterpret_cast<uint64_t>(m)) ? m : nullptr;
}

uint8_t* Sound(StrRes* r) { return reinterpret_cast<uint8_t*>(r) + kStrResSound; }

// OpenAL (Torment.exe imports OpenAL32.dll): source state, buffer, offset.
constexpr int kAlBuffer = 0x1009, kAlSourceState = 0x1010, kAlPlaying = 0x1012, kAlSecOffset = 0x1024,
              kAlLooping = 0x1007, kAlGain = 0x100A;
struct Al {
  void(__cdecl* geti)(uint32_t, int, int*) = nullptr;
  void(__cdecl* getf)(uint32_t, int, float*) = nullptr;
  void(__cdecl* setf)(uint32_t, int, float) = nullptr;
  void(__cdecl* seti)(uint32_t, int, int) = nullptr;
  void(__cdecl* stop)(uint32_t) = nullptr;
  char(__cdecl* is_source)(uint32_t) = nullptr;  // asks without leaving an AL error on a deleted id
  bool ok = false;
};
const Al& AlApi() {
  static const Al al = [] {
    Al a;
    HMODULE m = GetModuleHandleA("OpenAL32.dll");
    if (!m) return a;
    a.geti = reinterpret_cast<decltype(a.geti)>(GetProcAddress(m, "alGetSourcei"));
    a.getf = reinterpret_cast<decltype(a.getf)>(GetProcAddress(m, "alGetSourcef"));
    a.setf = reinterpret_cast<decltype(a.setf)>(GetProcAddress(m, "alSourcef"));
    a.seti = reinterpret_cast<decltype(a.seti)>(GetProcAddress(m, "alSourcei"));
    a.stop = reinterpret_cast<decltype(a.stop)>(GetProcAddress(m, "alSourceStop"));
    a.is_source = reinterpret_cast<decltype(a.is_source)>(GetProcAddress(m, "alIsSource"));
    a.ok = a.geti && a.getf && a.setf && a.seti && a.stop && a.is_source;
    return a;
  }();
  return al;
}
int AlGet(uint32_t source, int what) {
  int v = 0;
  if (AlApi().ok && source) AlApi().geti(source, what, &v);
  return v;
}
// Our source still plays our buffer (the mixer reuses sources: the buffer tells ours apart).
bool Ours(const SoundHandle& h) { return h.source && h.buffer && AlGet(h.source, kAlBuffer) == static_cast<int>(h.buffer); }

}  // namespace

bool SoundApiAvailable() {
  static constexpr uint32_t kNeeded[] = {sym::kRvaSetChannel, sym::kRvaSetFireForget, sym::kRvaPlay,
                                         sym::kRvaGetPlayTime};
  for (uint32_t rva : kNeeded) {
    for (const auto& s : sym::kAll)
      if (s.rva == rva && !CheckSymbol(s)) return false;
  }
  return true;
}

uint32_t TextLength(const StrRes* r) {
  const char* text = *reinterpret_cast<char* const*>(r);
  if (!text) return 0;
  int len;
  std::memcpy(&len, text + kCStringLength, sizeof len);
  return len > 0 ? static_cast<uint32_t>(len) : 0;
}

bool HasSound(const StrRes* r) {
  auto* snd = reinterpret_cast<const uint8_t*>(r) + kStrResSound;
  auto* imp = *reinterpret_cast<const uint8_t* const*>(snd + kSoundImp);
  return imp && imp[kImpResRef] != 0;
}

uint32_t PlayTimeMs(StrRes* r) {
  return reinterpret_cast<GetPlayTimeFn>(Va(sym::kRvaGetPlayTime))(Sound(r));
}

bool PlayNarration(StrRes* r) {
  void* snd = Sound(r);
  reinterpret_cast<SetChannelFn>(Va(sym::kRvaSetChannel))(snd, sym::kChannelNarration, nullptr);
  reinterpret_cast<SetFireForgetFn>(Va(sym::kRvaSetFireForget))(snd, 1);
  return reinterpret_cast<PlayFn>(Va(sym::kRvaPlay))(snd, 0) != 0;
}

bool PlayFileAvailable() {
  static const bool ok = SoundApiAvailable() && Checked({sym::kRvaSoundCtor, sym::kRvaSoundDtor, sym::kRvaSoundSetResRef});
  return ok;
}

bool SetTextSound(StrRes* r, const char* resref) {
  if (!r || !PlayFileAvailable()) return false;
  alignas(8) char name[8] = {};
  for (size_t i = 0; i < sizeof name && resref[i]; ++i) name[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(resref[i])));
  reinterpret_cast<SetResRefFn>(Va(sym::kRvaSoundSetResRef))(reinterpret_cast<uint8_t*>(r) + 8, name, 0, 1);
  return true;
}

uint32_t PlayNarrationFile(const char* resref) { return PlaySoundFile(resref, sym::kChannelNarration); }

uint32_t PlaySoundFile(const char* resref, int channel) { return PlaySoundFileHandle(resref, channel, nullptr); }

uint32_t PlaySoundFileHandle(const char* resref, int channel, SoundHandle* out) {
  return PlaySoundFileAt(resref, channel, 0, nullptr, out);
}

bool PlayAtAvailable() {
  static const bool ok = PlayFileAvailable() && Checked({sym::kRvaSoundPlayAt});
  return ok;
}

uint32_t PlaySoundFileAt(const char* resref, int channel, uint64_t area, const int* xyz, SoundHandle* out) {
  if (out) *out = {};
  if (!PlayFileAvailable() || (xyz && !PlayAtAvailable())) return 0;
  // CResRef: 8 bytes, upper case, zero padded (compared as one qword: lin SetResRef 669960 L14)
  alignas(8) char name[8] = {};
  for (size_t i = 0; i < sizeof name && resref[i]; ++i) name[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(resref[i])));
  alignas(16) uint8_t snd[0x100] = {};
  reinterpret_cast<SoundCtorFn>(Va(sym::kRvaSoundCtor))(snd);
  reinterpret_cast<SetResRefFn>(Va(sym::kRvaSoundSetResRef))(snd, name, 1, 1);
  uint32_t ms = 0;
  const uint8_t* imp = *reinterpret_cast<const uint8_t* const*>(snd + kSoundImp);
  if (imp && imp[kImpResRef] != 0) {  // SetResRef leaves it empty when there is no such WAV
    reinterpret_cast<SetChannelFn>(Va(sym::kRvaSetChannel))(snd, channel, reinterpret_cast<void*>(area));
    reinterpret_cast<SetFireForgetFn>(Va(sym::kRvaSetFireForget))(snd, 1);
    ms = reinterpret_cast<GetPlayTimeFn>(Va(sym::kRvaGetPlayTime))(snd);
    // at a point in the area: CSound::Play(x, y, z, 0), as ApplyCastingEffect plays the casting sound (win 1403FB94C)
    const int played = xyz ? reinterpret_cast<PlayAtFn>(Va(sym::kRvaSoundPlayAt))(snd, xyz[0], xyz[1], xyz[2], 0)
                           : reinterpret_cast<PlayFn>(Va(sym::kRvaPlay))(snd, 0);
    if (!played) ms = 0;
    // the voice the mixer just started: its source, and the buffer it plays (a source is reused once it ends)
    const uint8_t* now_imp = *reinterpret_cast<const uint8_t* const*>(snd + kSoundImp);
    if (ms && out && now_imp) {
      out->source = *reinterpret_cast<const uint32_t*>(now_imp + kImpSource);
      out->buffer = out->source ? static_cast<uint32_t>(AlGet(out->source, kAlBuffer)) : 0;
    }
  }
  reinterpret_cast<SoundDtorFn>(Va(sym::kRvaSoundDtor))(snd);
  return ms;
}

bool SoundOwned(const SoundHandle& h) { return Ours(h); }

bool SoundAudible(const SoundHandle& h) { return Ours(h) && AlGet(h.source, kAlSourceState) == kAlPlaying; }

void StopSound(const SoundHandle& h) {
  if (Ours(h) && AlGet(h.source, kAlSourceState) == kAlPlaying) AlApi().stop(h.source);  // the mixer frees the voice
}

bool SeekSound(const SoundHandle& h, uint32_t ms) {
  if (!SoundAudible(h)) return false;
  AlApi().setf(h.source, kAlSecOffset, ms / 1000.0f);
  return true;
}

bool LoopSound(const SoundHandle& h) {
  if (!SoundAudible(h)) return false;
  AlApi().seti(h.source, kAlLooping, 1);
  return true;
}
float SoundGain(const SoundHandle& h) {
  if (!Ours(h)) return -1.0f;
  float g = 0;
  AlApi().getf(h.source, kAlGain, &g);
  return g;
}
void SetSoundGain(const SoundHandle& h, float gain) {
  if (Ours(h)) AlApi().setf(h.source, kAlGain, gain);
}

int SoundOffsetMs(const SoundHandle& h) {
  if (!SoundAudible(h)) return -1;
  float sec = 0;
  AlApi().getf(h.source, kAlSecOffset, &sec);
  return static_cast<int>(sec * 1000.0f + 0.5f);
}

bool SetStartVoices(const uint8_t* mov_edx) {
  if (!Checked({sym::kRvaStartVoices, sym::kRvaRestartVoices})) return false;
  bool ok = true;
  for (const auto& s : sym::kAll)
    if (s.rva == sym::kRvaStartVoices || s.rva == sym::kRvaRestartVoices) ok = PatchCode(s, mov_edx, 5) && ok;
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
  HMODULE al = GetModuleHandleA("OpenAL32.dll");  // Torment.exe imports it
  if (!al) return -1;
  const auto gen = reinterpret_cast<GenFn>(GetProcAddress(al, "alGenSources"));
  const auto del = reinterpret_cast<DeleteFn>(GetProcAddress(al, "alDeleteSources"));
  const auto err = reinterpret_cast<ErrorFn>(GetProcAddress(al, "alGetError"));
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

bool ClearChannelAvailable() {
  static const bool ok = Checked({sym::kRvaClearChannel, sym::kRvaPlayMixerLoad});
  return ok;
}

bool ClearChannel(int channel) {
  if (!ClearChannelAvailable()) return false;
  void* m = Mixer();
  if (!m) return false;
  reinterpret_cast<ClearChannelFn>(Va(sym::kRvaClearChannel))(m, channel);
  return true;
}

int VoicesOn(int channel) {
  static const bool ok = Checked({sym::kRvaVoiceGetChannel, sym::kRvaPlayMixerLoad});
  void* m = Mixer();
  if (!ok || !m) return -1;
  const uint64_t imp = *reinterpret_cast<const uint64_t*>(m);
  if (!PlausiblePtr(imp)) return -1;
  auto get = reinterpret_cast<VoiceChannelFn>(Va(sym::kRvaVoiceGetChannel));
  int n = 0, guard = 0;
  // CPtrList node: next +0, prev +8, data +0x10 (win 140496000..140496007).
  for (uint64_t node = *reinterpret_cast<const uint64_t*>(imp + sym::kOffMixerVoiceHead);
       node && guard < 4096; node = *reinterpret_cast<const uint64_t*>(node), ++guard) {
    if (!PlausiblePtr(node)) return -1;
    void* v = *reinterpret_cast<void* const*>(node + 0x10);
    if (v && get(v) == channel) ++n;
  }
  return n;
}

// --- one copy of each sound ---------------------------------------------------------------------------------------
namespace {

using AddSoundFn = void(__fastcall*)(void* mixer, void* snd);
AddSoundFn g_add_sound = nullptr;
SameSoundStats g_same;
int g_same_logs = 40;

sound::SoundLedger g_ledger;

bool StillOurs(const sound::Voice& v) { return AlApi().is_source(v.source) && Ours({v.source, v.buffer}); }

void __fastcall AddSoundDetour(void* mixer, void* snd) {
  const uint64_t s = reinterpret_cast<uint64_t>(snd);
  const uint64_t imp = PlausiblePtr(s) ? *reinterpret_cast<const uint64_t*>(s + kSoundImp) : 0;
  if (PlausiblePtr(imp)) {
    sound::Voice v;
    std::memcpy(v.sound.res.data(), reinterpret_cast<const void*>(imp + kImpResRef), v.sound.res.size());
    v.sound.looping = *reinterpret_cast<const int*>(imp + sym::kOffSoundImpLooping) != 0;
    v.source = *reinterpret_cast<const uint32_t*>(imp + kImpSource);
    v.buffer = *reinterpret_cast<const uint32_t*>(imp + kImpBuffer);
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

int CopiesPlaying(const char* resref) {
  if (!g_same.installed) return -1;
  const sound::PlayingSound want = sound::NamedSound(resref);
  int n = 0;
  for (const sound::Voice& v : g_ledger.voices())
    if (sound::SameFile(want, v.sound) && StillOurs(v) && AlGet(v.source, kAlSourceState) == kAlPlaying) ++n;
  return n;
}

bool WithFetchedStrref(uint32_t strref, TlkFetchFn fetch) {
  static const bool ok = Checked({sym::kRvaPchNilLoad, sym::kRvaSoundCtor, sym::kRvaSoundDtor,
                                  sym::kRvaCStringDtor, sym::kRvaTlkFetch});
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  if (!ok || !fetch || !PlausiblePtr(chitin)) return false;
  alignas(16) uint8_t res[0x100] = {};  // CString +0, CSound +8 (the engine's frame gives it 8+)
  std::memcpy(res, reinterpret_cast<const void*>(sym::kVaPchNil), 8);
  reinterpret_cast<SoundCtorFn>(Va(sym::kRvaSoundCtor))(res + kStrResSound);
  fetch(reinterpret_cast<void*>(chitin + sym::kOffChitinTlk), strref, reinterpret_cast<StrRes*>(res), 0);
  reinterpret_cast<SoundDtorFn>(Va(sym::kRvaSoundDtor))(res + kStrResSound);
  reinterpret_cast<CStringDtorFn>(Va(sym::kRvaCStringDtor))(res);
  return true;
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
    VirtualFree(reinterpret_cast<void*>(g_gp_block), 0, MEM_RELEASE);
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
  const size_t bytes = size_t(w) * size_t(h) * 2, page = 4096, pages = (bytes + page - 1) / page + 1;
  void* block = VirtualAlloc(nullptr, pages * page, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
  if (!block) return 0;
  DWORD old = 0;
  VirtualProtect(static_cast<uint8_t*>(block) + (pages - 1) * page, page, PAGE_NOACCESS, &old);
  const uint64_t buf = reinterpret_cast<uint64_t>(block) + (pages - 1) * page - bytes;
  std::memcpy(reinterpret_cast<void*>(buf), reinterpret_cast<void*>(tiles), bytes);
  *reinterpret_cast<uint64_t*>(area + sym::kOffAreaVisMap) = buf;
  g_gp_area = area, g_gp_orig = tiles, g_gp_block = reinterpret_cast<uint64_t>(block), g_gp_buf = buf, g_gp_bytes = bytes;
  return static_cast<int>(bytes);
}

}  // namespace pstf::engine
