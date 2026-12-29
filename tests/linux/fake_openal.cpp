// SPDX-License-Identifier: GPL-2.0-or-later
// A stand-in for libopenal.so.1 (CI has none): sources and buffers as plain records, with OpenAL's rule that a buffer a source
// holds takes no other samples. A library of its own, so the test program calls it through its import slots as the game does.
#include <cstdint>
#include <map>
#include <vector>

namespace {
struct Buffer {
  int format = 0, rate = 0;
  std::vector<uint8_t> samples;
};
struct Source {
  uint32_t buffer = 0;
  int state = 0x1011;  // AL_INITIAL
};
std::map<uint32_t, Buffer> g_buffers;
std::map<uint32_t, Source> g_sources;
uint32_t g_next = 1;
int g_error = 0;
}  // namespace

extern "C" {
void alGenBuffers(int, uint32_t* id) { g_buffers[*id = g_next++]; }
void alGenSources(int, uint32_t* id) { g_sources[*id = g_next++]; }
void alBufferData(uint32_t buffer, int format, const void* data, int size, int rate) {
  for (const auto& [id, s] : g_sources)
    if (s.buffer == buffer) {
      g_error = 0xA004;  // AL_INVALID_OPERATION
      return;
    }
  const auto* p = static_cast<const uint8_t*>(data);
  g_buffers[buffer] = {format, rate, {p, p + size}};
}
void alSourcei(uint32_t source, int what, int v) {
  if (what == 0x1009) g_sources[source].buffer = static_cast<uint32_t>(v);
}
void alSourcef(uint32_t, int, float) {}
void alGetSourcei(uint32_t source, int what, int* v) {
  *v = what == 0x1009 ? static_cast<int>(g_sources[source].buffer) : what == 0x1010 ? g_sources[source].state : 0x1028;  // AL_STATIC
}
void alGetSourcef(uint32_t, int, float* v) { *v = 1; }
void alSourcePlay(uint32_t source) { g_sources[source].state = 0x1012; }
void alSourceStop(uint32_t source) { g_sources[source].state = 0x1014; }
char alIsSource(uint32_t source) { return g_sources.count(source) != 0; }
int alGetError() {
  const int e = g_error;
  g_error = 0;
  return e;
}
int FakeBufferBytes(uint32_t buffer) { return static_cast<int>(g_buffers[buffer].samples.size()); }
}
