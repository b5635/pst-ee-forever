// SPDX-License-Identifier: GPL-2.0-or-later
// The parts of platform.h that ask the SDL built into the game (keyboard, window), and a sound outside the engine
// through the OpenAL context the game has open.
#include "core/keys.h"
#include "core/log.h"
#include "core/wav.h"
#include "engine/symbols.h"
#include "platform/platform.h"

namespace pstf::plat {

bool KeyDown(int vk) {
  int n = 0;
  const uint8_t* down = reinterpret_cast<const uint8_t* (*)(int*)>(sym::kVaSdlKeyboardState)(&n);
  if (!down) return false;
  for (int code : ScanCodesOfVk(vk))
    if (code > 0 && code < n && down[code]) return true;
  return false;
}
bool OurWindowFocused() { return reinterpret_cast<void* (*)()>(sym::kVaSdlKeyboardFocus)() != nullptr; }

int GlWindowWidth() {
  void* const wnd = reinterpret_cast<void* (*)()>(sym::kVaSdlCurrentWindow)();
  int w = 0, h = 0;
  if (wnd) reinterpret_cast<void (*)(void*, int*, int*)>(sym::kVaSdlWindowSize)(wnd, &w, &h);
  return w;
}

namespace {
struct Al {
  void (*GenSources)(int, unsigned*);
  void (*GenBuffers)(int, unsigned*);
  void (*DeleteBuffers)(int, const unsigned*);
  void (*BufferData)(unsigned, int, const void*, int, int);
  void (*Sourcei)(unsigned, int, int);
  void (*SourcePlay)(unsigned);
  void (*SourceStop)(unsigned);
  int (*GetError)();
  bool ok = false;
};
const Al& Api() {
  static const Al al = [] {
    Al a;
    auto get = [](const char* name, auto* fn) {
      *fn = reinterpret_cast<std::remove_pointer_t<decltype(fn)>>(AlProc(name));
      return *fn != nullptr;
    };
    a.ok = get("alGenSources", &a.GenSources) && get("alGenBuffers", &a.GenBuffers) && get("alDeleteBuffers", &a.DeleteBuffers) &&
           get("alBufferData", &a.BufferData) && get("alSourcei", &a.Sourcei) && get("alSourcePlay", &a.SourcePlay) &&
           get("alSourceStop", &a.SourceStop) && get("alGetError", &a.GetError);
    return a;
  }();
  return al;
}
}  // namespace

bool PlayWav(const std::filesystem::path& path) {
  const std::vector<uint8_t> file = ReadWhole(path, 64u << 20);
  WavPcm w;
  const Al& al = Api();
  if (!al.ok || !ParseWav(file, &w)) return false;
  static unsigned source = 0, buffer = 0;  // one sound at a time, as PlaySound on Windows
  constexpr int kSourceRelative = 0x202, kBuffer = 0x1009, kMono8 = 0x1100;
  al.GetError();
  if (!source) {
    al.GenSources(1, &source);
    if (al.GetError() != 0) return source = 0, false;
    al.Sourcei(source, kSourceRelative, 1);  // heard as it is, wherever the engine's listener stands
  }
  al.SourceStop(source);
  al.Sourcei(source, kBuffer, 0);
  if (buffer) al.DeleteBuffers(1, &buffer);
  buffer = 0;
  al.GenBuffers(1, &buffer);
  al.BufferData(buffer, kMono8 + (w.bits == 16 ? 1 : 0) + (w.channels == 2 ? 2 : 0), w.data, static_cast<int>(w.size), w.rate);
  al.Sourcei(source, kBuffer, static_cast<int>(buffer));
  al.SourcePlay(source);
  return al.GetError() == 0;
}

}  // namespace pstf::plat
