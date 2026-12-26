// SPDX-License-Identifier: GPL-2.0-or-later
// CSoundMixer::Initialize (lin 670DA0, win 1404961C0) opens the default device with no attributes and sets the listener's
// orientation; nothing else in the game touches either. OpenAL calls go through Torment.exe's import table (OpenAL32.dll,
// 26 functions) on Windows and to the linked libopenal.so.1 on Linux.
#include "engine/speakers.h"

#include <cstdint>

#include "core/log.h"
#include "core/patch.h"
#include "platform/platform.h"

namespace pstf::engine {
namespace {

constexpr int kAlOrientation = 0x100F, kAlVersion = 0xB002;
constexpr int kAlcFrequency = 0x1007, kAlcOutputMode = 0x19AC, kAlcHrtf = 0x1992, kAlcAllDevices = 0x1013;

struct Alc {
  void*(__cdecl* context)() = nullptr;
  void*(__cdecl* device)(void*) = nullptr;
  char(__cdecl* has)(void*, const char*) = nullptr;
  void*(__cdecl* proc)(void*, const char*) = nullptr;
  void(__cdecl* geti)(void*, int, int, int*) = nullptr;
  const char*(__cdecl* text)(void*, int) = nullptr;
  const char*(__cdecl* al_text)(int) = nullptr;
  void(__cdecl* get_listener)(int, float*) = nullptr;
  void(__cdecl* set_listener)(int, const float*) = nullptr;
  char(__cdecl* make_current)(void*) = nullptr;
  void(__cdecl* destroy)(void*) = nullptr;
  char(__cdecl* close)(void*) = nullptr;
  bool ok = false;
};

template <class F>
bool Get(F* out, const char* name) {
  *out = reinterpret_cast<F>(plat::AlProc(name));
  return *out != nullptr;
}

const Alc& Api() {
  static const Alc a = [] {
    Alc x;
    x.ok = Get(&x.context, "alcGetCurrentContext") && Get(&x.device, "alcGetContextsDevice") &&
           Get(&x.has, "alcIsExtensionPresent") && Get(&x.proc, "alcGetProcAddress") && Get(&x.geti, "alcGetIntegerv") &&
           Get(&x.text, "alcGetString") && Get(&x.al_text, "alGetString") && Get(&x.get_listener, "alGetListenerfv") &&
           Get(&x.set_listener, "alListenerfv") && Get(&x.make_current, "alcMakeContextCurrent") &&
           Get(&x.destroy, "alcDestroyContext") && Get(&x.close, "alcCloseDevice");
    return x;
  }();
  return a;
}

void* Device() {
  if (!Api().ok) return nullptr;
  void* ctx = Api().context();
  return ctx ? Api().device(ctx) : nullptr;
}

int DeviceInt(void* dev, int what) {
  int v = 0;
  Api().geti(dev, what, 1, &v);
  return v;
}

bool WriteImport(const plat::Import& i) {
  return WriteBytesAt(static_cast<uint32_t>(i.slot - sym::kImageBase), reinterpret_cast<const uint8_t*>(&i.function), sizeof i.function);
}

// The game quits with its device open: CChitin::ShutDown (lin 65C9F0, win 1404A5FD0) goes straight to exit(). Windows then
// kills OpenAL Soft's threads and unloads it, its clean-up calls abort(), and the game stands frozen for seconds while Windows
// writes an error report. So the device is closed first, with those threads still running.
void CloseDevice() {
  void* ctx = Api().ok ? Api().context() : nullptr;
  if (!ctx) return;
  void* dev = Api().device(ctx);
  Api().make_current(nullptr);
  Api().destroy(ctx);
  const bool closed = dev && Api().close(dev) != 0;
  Log("sound: the game quits: sound device %s", closed ? "closed" : "NOT closed");
}

}  // namespace

bool UseOpenAlSoft(const std::wstring& library, std::string* why) {
  std::vector<plat::Import> imports;
  if (!plat::LoadOpenAl(library, &imports, why)) return false;
  for (const plat::Import& i : imports)
    if (!WriteImport(i)) {
      *why = "the import table cannot be written";
      return false;
    }
  plat::Import quit;
  if (!imports.empty() && (!plat::BeforeExit(&CloseDevice, &quit) || !WriteImport(quit)))
    Log("sound: no hook on the game's exit: closing the game may take seconds");
  return true;
}

SpeakerState ReadSpeakers() {
  SpeakerState s;
  void* dev = Device();
  if (!dev) return s;
  s.device = true;
  s.has_mode = Api().has(dev, "ALC_SOFT_output_mode") != 0;
  if (s.has_mode) s.mode = DeviceInt(dev, kAlcOutputMode);
  if (Api().has(dev, "ALC_SOFT_HRTF")) s.hrtf = DeviceInt(dev, kAlcHrtf);
  s.frequency = DeviceInt(dev, kAlcFrequency);
  if (const char* v = Api().al_text(kAlVersion)) s.version = v;
  if (const char* n = Api().text(dev, kAlcAllDevices)) s.name = n;
  return s;
}

bool ResetSpeakers(const std::vector<int>& attributes) {
  void* dev = Device();
  if (!dev || !Api().has(dev, "ALC_SOFT_HRTF")) return false;  // the extension alcResetDeviceSOFT comes with
  using ResetFn = char(__cdecl*)(void*, const int*);
  const auto reset = reinterpret_cast<ResetFn>(Api().proc(dev, "alcResetDeviceSOFT"));
  return reset && reset(dev, attributes.data()) != 0;
}

bool ReadListener(std::array<float, 6>* at_up) {
  if (!Device()) return false;
  Api().get_listener(kAlOrientation, at_up->data());
  return true;
}

void SetListener(const std::array<float, 6>& at_up) {
  if (Device()) Api().set_listener(kAlOrientation, at_up.data());
}

}  // namespace pstf::engine
