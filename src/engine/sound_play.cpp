// SPDX-License-Identifier: GPL-2.0-or-later
// Playing and cutting voices through the engine's CSound and mixer (sound.h). No system calls: shared by the Windows
// and the Linux library.
#include <cctype>
#include <cstring>

#include "core/patch.h"
#include "engine/sound_internal.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {

// STR_RES layout: CString m_szText at +0x00, CSound m_cSound at +0x08.
//   lin CTlkTable::Fetch 673C70: "v6 = (char*)a3 + 8" passed to CSound::SetResRef.
//   win CGameTrigger::OnActionButton 1402196D3/1402196E7: CSound at rbp-258h, STR_RES at rbp-260h.
constexpr size_t kStrResSound = 0x08;
// MFC-style CString: data pointer; length is the int at data-8.
//   win 140219701..140219705: "mov rax,[STR_RES]; cmp [rax-8], esi; jz (skip display)".
constexpr ptrdiff_t kCStringLength = -8;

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

constexpr bool Listed(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return true;
  return false;
}
// CheckAll refuses what the manifest does not list: a name both tables have but only one of them lists fails here.
static_assert(Listed(sym::kRvaSetChannel) && Listed(sym::kRvaSetFireForget) && Listed(sym::kRvaPlay) &&
              Listed(sym::kRvaGetPlayTime) && Listed(sym::kRvaSoundCtor) && Listed(sym::kRvaSoundDtor) &&
              Listed(sym::kRvaSoundSetResRef) && Listed(sym::kRvaSoundPlayAt) && Listed(sym::kRvaClearChannel) &&
              Listed(sym::kRvaPlayMixerLoad) && Listed(sym::kRvaVoiceGetChannel) && Listed(sym::kRvaPchNilLoad) &&
              Listed(sym::kRvaCStringDtor) && Listed(sym::kRvaTlkFetch));

uint8_t* Sound(StrRes* r) { return reinterpret_cast<uint8_t*>(r) + kStrResSound; }

}  // namespace

void* Mixer() {
  void* m = *reinterpret_cast<void* const*>(sym::kVaSoundMixer);
  return PlausiblePtr(reinterpret_cast<uint64_t>(m)) ? m : nullptr;
}

const Al& AlApi() {
  static const Al al = [] {
    Al a;
    a.geti = reinterpret_cast<decltype(a.geti)>(plat::AlProc("alGetSourcei"));
    a.getf = reinterpret_cast<decltype(a.getf)>(plat::AlProc("alGetSourcef"));
    a.setf = reinterpret_cast<decltype(a.setf)>(plat::AlProc("alSourcef"));
    a.seti = reinterpret_cast<decltype(a.seti)>(plat::AlProc("alSourcei"));
    a.stop = reinterpret_cast<decltype(a.stop)>(plat::AlProc("alSourceStop"));
    a.is_source = reinterpret_cast<decltype(a.is_source)>(plat::AlProc("alIsSource"));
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
// Music and movies (streaming sources) are never ours: they start past the mixer and can get the source and buffer numbers of a
// finished sound. Up to 0.6.2 battle music after a quiet stretch was taken for a sound behind a wall: dull, with an echo.
bool SourcePlaysOurs(const SoundHandle& h) {
  return h.source && h.buffer && AlGet(h.source, kAlBuffer) == static_cast<int>(h.buffer) && AlGet(h.source, kAlSourceType) != kAlStreaming;
}

bool SoundApiAvailable() {
  return CheckAll({sym::kRvaSetChannel, sym::kRvaSetFireForget, sym::kRvaPlay, sym::kRvaGetPlayTime});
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
  static const bool ok = SoundApiAvailable() && CheckAll({sym::kRvaSoundCtor, sym::kRvaSoundDtor, sym::kRvaSoundSetResRef});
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
  static const bool ok = PlayFileAvailable() && CheckAll({sym::kRvaSoundPlayAt});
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
    if (ms && now_imp) ms = StartedMs(*reinterpret_cast<const uint32_t*>(now_imp + kImpBuffer), ms);
    if (ms && out && now_imp) {
      out->source = *reinterpret_cast<const uint32_t*>(now_imp + kImpSource);
      out->buffer = out->source ? static_cast<uint32_t>(AlGet(out->source, kAlBuffer)) : 0;
    }
  }
  reinterpret_cast<SoundDtorFn>(Va(sym::kRvaSoundDtor))(snd);
  return ms;
}

bool SoundOwned(const SoundHandle& h) { return SourcePlaysOurs(h); }

bool SoundAudible(const SoundHandle& h) { return SourcePlaysOurs(h) && AlGet(h.source, kAlSourceState) == kAlPlaying; }

void StopSound(const SoundHandle& h) {
  if (SourcePlaysOurs(h) && AlGet(h.source, kAlSourceState) == kAlPlaying) AlApi().stop(h.source);  // the mixer frees the voice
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
  if (!SourcePlaysOurs(h)) return -1.0f;
  float g = 0;
  AlApi().getf(h.source, kAlGain, &g);
  return g;
}
void SetSoundGain(const SoundHandle& h, float gain) {
  if (SourcePlaysOurs(h)) AlApi().setf(h.source, kAlGain, gain);
}

int SoundOffsetMs(const SoundHandle& h) {
  if (!SoundAudible(h)) return -1;
  float sec = 0;
  AlApi().getf(h.source, kAlSecOffset, &sec);
  return static_cast<int>(sec * 1000.0f + 0.5f);
}

bool ClearChannelAvailable() {
  static const bool ok = CheckAll({sym::kRvaClearChannel, sym::kRvaPlayMixerLoad});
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
  static const bool ok = CheckAll({sym::kRvaVoiceGetChannel, sym::kRvaPlayMixerLoad});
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

bool ListVoices(std::vector<MixerVoice>* out) {
  out->clear();
  static const bool ok = CheckAll({sym::kRvaVoiceGetChannel, sym::kRvaPlayMixerLoad});
  void* m = Mixer();
  if (!ok || !m) return false;
  const uint64_t imp = *reinterpret_cast<const uint64_t*>(m);
  if (!PlausiblePtr(imp)) return false;
  auto get = reinterpret_cast<VoiceChannelFn>(Va(sym::kRvaVoiceGetChannel));
  int guard = 0;
  for (uint64_t node = *reinterpret_cast<const uint64_t*>(imp + sym::kOffMixerVoiceHead);
       node && guard < 4096; node = *reinterpret_cast<const uint64_t*>(node), ++guard) {
    if (!PlausiblePtr(node)) return false;
    void* v = *reinterpret_cast<void* const*>(node + 0x10);
    if (!v) continue;
    MixerVoice mv;
    mv.channel = get(v);
    // Its source only while its CSound owns it, and only when that source still plays the CSoundImp's own buffer.
    const uint64_t snd = *reinterpret_cast<const uint64_t*>(reinterpret_cast<uint64_t>(v) + kVoiceSound);
    const uint64_t simp = PlausiblePtr(snd) ? *reinterpret_cast<const uint64_t*>(snd + kSoundImp) : 0;
    if (PlausiblePtr(simp)) {
      const SoundHandle h{*reinterpret_cast<const uint32_t*>(simp + kImpSource), *reinterpret_cast<const uint32_t*>(simp + kImpBuffer)};
      if (h.source && AlApi().ok && AlApi().is_source(h.source) && SourcePlaysOurs(h)) {
        mv.source = h.source;
        mv.playing = AlGet(h.source, kAlSourceState) == kAlPlaying;
      }
    }
    out->push_back(mv);
  }
  return true;
}

bool SourceStreams(uint32_t source) {
  return source && AlApi().ok && AlApi().is_source(source) && AlGet(source, kAlSourceType) == kAlStreaming &&
         AlGet(source, kAlSourceState) == kAlPlaying;
}

void StreamingSources(uint32_t highest, std::vector<uint32_t>* out) {
  out->clear();
  // OpenAL Soft numbers its sources from 1 and gives a freed number to the next one, so the game's stay low.
  for (uint32_t s = 1; AlApi().ok && s <= highest; ++s)
    if (SourceStreams(s)) out->push_back(s);
}

float SourceGain(uint32_t source) {
  if (!source || !AlApi().ok || !AlApi().is_source(source)) return -1.0f;
  float g = 0;
  AlApi().getf(source, kAlGain, &g);
  return g;
}

void SetSourceGain(uint32_t source, float gain) {
  if (source && AlApi().ok && AlApi().is_source(source)) AlApi().setf(source, kAlGain, gain);
}

bool WithFetchedStrref(uint32_t strref, TlkFetchFn fetch) {
  static const bool ok = CheckAll({sym::kRvaPchNilLoad, sym::kRvaSoundCtor, sym::kRvaSoundDtor,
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

}  // namespace pstf::engine
