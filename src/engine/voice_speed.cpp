// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/voice_speed.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "engine/dialog.h"
#include "engine/sound_internal.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"
#include "modules/voice/voice_speed_logic.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {

constexpr size_t kLargest = size_t{256} << 20;  // samples of one sound: over 20 minutes of the largest format
constexpr size_t kKeep = size_t{4} << 20;       // memory kept from one sound to the next

using BufferDataFn = void(__cdecl*)(uint32_t buffer, int format, const void* data, int size, int rate);
using ErrorFn = int(__cdecl*)();
using VoiceChannelFn = int(__fastcall*)(void* voice);

BufferDataFn g_buffer_data = nullptr;  // OpenAL's own
ErrorFn g_error = nullptr;
std::atomic<int> g_percent{voice::kSpeedNormal};
VoiceSpeedStats g_s;
int g_logs = 60;
uint32_t g_short_buffer = 0, g_short_ms = 0;  // the sound started last, when it was made shorter

// The last samples this thread gave OpenAL. A sound is uploaded and started by one thread; the music is fed by its own, and
// must not replace what the game thread has just uploaded. A plain pointer: no thread start or end code in our library.
struct Upload {
  uint32_t buffer = 0;
  int al_format = 0, rate = 0;
  std::vector<uint8_t> samples;
};
thread_local Upload* t_upload = nullptr;

void __cdecl BufferDataDetour(uint32_t buffer, int format, const void* data, int size, int rate) {
  g_buffer_data(buffer, format, data, size, rate);
  if (g_percent.load(std::memory_order_relaxed) == voice::kSpeedNormal) return;
  if (!t_upload) t_upload = new Upload;
  Upload& u = *t_upload;
  u.buffer = 0;
  if (!buffer || !data || size <= 0 || static_cast<size_t>(size) > kLargest || !voice::FormatOf(format, rate).Known()) return;
  const auto* p = static_cast<const uint8_t*>(data);
  u.samples.assign(p, p + size);
  u.buffer = buffer, u.al_format = format, u.rate = rate;
}

// CVoice::GetChannel asks the voice's CSound at +8 when it has one: a voice with only that filled in reads the sound's channel.
int ChannelOf(void* snd) {
  alignas(8) uint8_t voice[0x40] = {};
  *reinterpret_cast<void**>(voice + kVoiceSound) = snd;
  return reinterpret_cast<VoiceChannelFn>(Va(sym::kRvaVoiceGetChannel))(voice);
}

// Other samples for a buffer that a source which has not started yet holds: OpenAL refuses that while it holds it.
bool Refill(uint32_t source, uint32_t buffer, const Upload& u, const std::vector<uint8_t>& samples) {
  AlApi().seti(source, kAlBuffer, 0);
  g_error();  // an older error of the engine's is not ours
  g_buffer_data(buffer, u.al_format, samples.data(), static_cast<int>(samples.size()), u.rate);
  const bool ok = g_error() == 0;
  if (!ok) g_buffer_data(buffer, u.al_format, u.samples.data(), static_cast<int>(u.samples.size()), u.rate);
  AlApi().seti(source, kAlBuffer, static_cast<int>(buffer));
  return ok;
}

void Starting(void* snd, uint64_t imp) {
  g_short_buffer = 0;
  const int percent = g_percent.load(std::memory_order_relaxed);
  if (percent == voice::kSpeedNormal) return;
  const int channel = ChannelOf(snd);
  if (!voice::SpeedsUp(channel, DialogSpeaks())) return;
  const SoundHandle h{*reinterpret_cast<const uint32_t*>(imp + kImpSource), *reinterpret_cast<const uint32_t*>(imp + kImpBuffer)};
  if (*reinterpret_cast<const int*>(imp + sym::kOffSoundImpLooping) != 0 || !SourcePlaysOurs(h)) return;
  char name[9] = {};
  std::copy_n(reinterpret_cast<const char*>(imp + kImpResRef), 8, name);
  Upload* u = t_upload;
  if (!u || u->buffer != h.buffer) {
    ++g_s.unseen;
    if (g_logs > 0) --g_logs, Log("voice: speed: %s on channel %d plays as recorded: its samples were not seen (buffer %u, last seen %u)", name, channel, h.buffer, u ? u->buffer : 0);
    return;
  }
  const auto start = std::chrono::steady_clock::now();
  const voice::PcmFormat f = voice::FormatOf(u->al_format, u->rate);
  const std::vector<uint8_t> faster = voice::SpeedUp(u->samples.data(), u->samples.size(), f, percent);
  u->buffer = 0;  // used: these samples are never taken for another sound's
  if (!faster.empty()) {
    const bool ok = Refill(h.source, h.buffer, *u, faster);
    g_s.from_ms = f.Ms(u->samples.size()), g_s.to_ms = ok ? f.Ms(faster.size()) : g_s.from_ms;
    g_s.work_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    if (ok) ++g_s.sped, g_short_buffer = h.buffer, g_short_ms = g_s.to_ms;
    else ++g_s.failed;
    if (g_logs > 0) {
      --g_logs;
      Log("voice: speed: %s on channel %d: %u ms spoken in %u ms (%d %%, %.1f ms of work)%s", name, channel, g_s.from_ms, g_s.to_ms, percent,
          g_s.work_ms, ok ? "" : ", OpenAL refused it");
    }
  }
  if (u->samples.capacity() > kKeep) std::vector<uint8_t>().swap(u->samples);
}

}  // namespace

bool InstallVoiceSpeed() {
  if (g_s.installed) return true;
  // AddSound is checked by InstallSameSoundCut, which hooks it: the sound module has usually done so by now, and its bytes
  // are then our own jump, not the manifest's.
  static const bool known = CheckAll({sym::kRvaVoiceGetChannel});
  g_error = reinterpret_cast<ErrorFn>(plat::AlProc("alGetError"));
  plat::Import import;
  if (!known || !AlApi().ok || !g_error || !plat::FindOpenAlImport("alBufferData", &import)) {
    Log("voice: speed: %s; lines play as recorded", known ? "the game's alBufferData was not found" : "the sound functions differ from the manifest");
    return false;
  }
  g_buffer_data = reinterpret_cast<BufferDataFn>(import.function);
  if (!InstallSameSoundCut() || !WriteImport(import.slot, reinterpret_cast<const void*>(&BufferDataDetour))) {
    Log("voice: speed: the hooks did not go in; lines play as recorded");
    return false;
  }
  if (!WatchDialogDisplay()) Log("voice: speed: no hook on a dialogue's text: its first line may play as recorded");
  SetVoiceStart(&Starting);
  return g_s.installed = true;
}

void SetVoiceSpeed(int percent) { g_percent = voice::SpeedPercent(percent); }
int VoiceSpeed() { return g_s.installed ? g_percent.load() : voice::kSpeedNormal; }
VoiceSpeedStats VoiceSpeedState() { return g_s; }
uint32_t StartedMs(uint32_t buffer, uint32_t ms) { return buffer && buffer == g_short_buffer ? g_short_ms : ms; }

}  // namespace pstf::engine
