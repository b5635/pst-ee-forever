// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/sound_ahead.h"

#include <cstring>
#include <deque>
#include <mutex>
#include <vector>

#include "core/bg_loads.h"
#include "core/log.h"
#include "core/ogg_info.h"
#include "core/patch.h"
#include "core/perf.h"
#include "engine/hires_tiles.h"
#include "engine/symbols.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {

using CopyWaveFn = uint64_t(__fastcall*)(const uint8_t* res, uint8_t* pcm);  // CResWave::CopyWaveData(uchar*)
CopyWaveFn g_copy = nullptr;
bool g_tried = false;

struct Held {
  uint64_t mark = 0;
  std::vector<uint8_t> pcm;
};
constexpr size_t kMaxHeld = 4, kMaxPcm = size_t(48) << 20;  // of all held; a longer line is left to the engine
std::mutex g_m;
std::deque<Held> g_held;  // oldest first
SoundAheadStats g_stats;

BackgroundLoads& Jobs() {
  static BackgroundLoads* b = new BackgroundLoads(1);  // never destroyed: its thread lives as long as the game
  return *b;
}

template <class T>
T& At(uint8_t* p, uint32_t off) {
  return *reinterpret_cast<T*>(p + off);
}
template <class T>
T Of(const uint8_t* p, uint32_t off) {
  return *reinterpret_cast<const T*>(p + off);
}

// The engine wants the samples of a sound it has loaded.
uint64_t __fastcall CopyWaveDetour(const uint8_t* res, uint8_t* pcm) {
  const uint8_t* file = Of<const uint8_t*>(res, sym::kOffWaveData);
  if (pcm && file && Of<uint32_t>(res, sym::kOffWaveOgg)) {
    const uint64_t mark = FileMark(file, Of<uint32_t>(res, sym::kOffWaveFileSize));
    std::lock_guard<std::mutex> l(g_m);
    for (auto it = g_held.begin(); it != g_held.end(); ++it) {
      if (it->mark != mark || !mark || it->pcm.size() != Of<uint32_t>(res, sym::kOffWavePcmSize)) continue;
      std::memcpy(pcm, it->pcm.data(), it->pcm.size());
      ++g_stats.served;  // kept: a reading held by a dialogue starts again from the file
      return 1;
    }
    ++g_stats.missed;
  }
  perf::Scope timed("(engine sound decode)");
  return g_copy(res, pcm);
}

// On the thread. The engine's function reads these five fields of the resource and nothing else (win 14047D620, lin 64DDD0);
// it allocates from the game's C runtime heap, which is up: the game thread asked.
void Decode(const std::wstring& path) {
  std::vector<uint8_t> file;
  {
    std::lock_guard<std::mutex> turn(EngineFileMutex());  // the engine opens files exclusively
    file = plat::ReadWhole(plat::Local(path), size_t(16) << 20);
  }
  OggInfo info;
  if (!ReadOggInfo(file.data(), file.size(), &info) || info.PcmBytes() > kMaxPcm) return;
  Held h;
  h.mark = FileMark(file.data(), file.size());
  h.pcm.resize(size_t(info.PcmBytes()));
  alignas(16) uint8_t res[0x100] = {};
  At<const uint8_t*>(res, sym::kOffWaveData) = file.data();
  At<uint32_t>(res, sym::kOffWaveFileSize) = uint32_t(file.size());
  At<uint32_t>(res, sym::kOffWaveOgg) = 1;
  At<uint32_t>(res, sym::kOffWavePcmSize) = uint32_t(h.pcm.size());
  if (!h.mark || !g_copy(res, h.pcm.data())) return;
  std::lock_guard<std::mutex> l(g_m);
  ++g_stats.decoded;
  g_held.push_back(std::move(h));
  size_t bytes = 0;
  for (const Held& one : g_held) bytes += one.pcm.size();
  while (g_held.size() > 1 && (g_held.size() > kMaxHeld || bytes > kMaxPcm)) {
    bytes -= g_held.front().pcm.size();
    g_held.pop_front();
  }
}

bool Install() {
  if (g_tried) return g_copy != nullptr;
  g_tried = true;
  const sym::Symbol *call = nullptr, *body = nullptr;
  for (const auto& s : sym::kAll) {
    if (s.rva == sym::kRvaCopyWaveCall) call = &s;
    if (s.rva == sym::kRvaCopyWaveData) body = &s;
  }
  if (!call || !body || !CheckSymbol(*call) || !CheckSymbol(*body) || !InstallFileTurns()) {
    Log("sound: the engine's sound decoding differs from the manifest: voices are decoded as they start");
    return false;
  }
  g_copy = reinterpret_cast<CopyWaveFn>(Va(sym::kRvaCopyWaveData));
  if (!RedirectCall(*call, reinterpret_cast<void*>(&CopyWaveDetour))) g_copy = nullptr;
  return g_copy != nullptr;
}

}  // namespace

void DecodeSoundAhead(const std::wstring& path) {
  if (!Install()) return;
  Jobs().Ask(std::string(path.begin(), path.end()), [path](std::vector<uint8_t>*, uint64_t*) {
    Decode(path);
    return false;  // held here, not there: the same line may be asked for again
  });
}

SoundAheadStats SoundAheadState() {
  std::lock_guard<std::mutex> l(g_m);
  return g_stats;
}

}  // namespace pstf::engine
