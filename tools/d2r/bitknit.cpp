// SPDX-License-Identifier: GPL-2.0-or-later
// BitKnit2 decoder (the compression of Granny 2 files' sections, type 4). bk_decode returns 0, or a code with *at = output position.
#include <cstdint>
#include <cstring>
#include <utility>
template <int N, int MinProb, int Shift> struct Model {
  uint16_t look[(0x8000 >> Shift) + 1], a[N + 1], f[N]; int left;
  void table() { int s = 0; for (int i = 0; i < (0x8000 >> Shift); ++i) { while ((i << Shift) >= a[s + 1]) ++s; look[i] = (uint16_t)s; } }
  void init() {
    const int eq = N - MinProb;
    for (int i = 0; i <= N; ++i) a[i] = (uint16_t)(i <= eq ? (0x8000 - MinProb) * i / eq : 0x8000 - N + i);
    for (auto& x : f) x = 1;
    left = 1024; table();
  }
  void seen(int s) {
    f[s] += 31;
    if (--left) return;
    left = 1024; f[s] += 0x8000 - N - 31 * 1024 + 1;
    int sum = 0;
    for (int i = 0; i < N; ++i) { sum += f[i]; f[i] = 1; a[i + 1] = (uint16_t)(a[i + 1] + ((sum - a[i + 1]) >> 1)); }
    table();
  }
};
struct Dec {
  const uint16_t *s, *e; uint32_t x = 0, y = 0; bool over = false;
  uint32_t w() { if (s >= e) { over = true; return 0; } return *s++; }
  void step() { if (x < 0x10000) x = x << 16 | w(); std::swap(x, y); }
  uint32_t bits(int n) { uint32_t v = x & ((1u << n) - 1); x >>= n; step(); return v; }
  template <class M> int sym(M& m, int shift) {
    uint32_t c = x & 0x7FFF; int s = m.look[c >> shift]; while (c >= m.a[s + 1]) ++s;
    x = (x >> 15) * (uint32_t)(m.a[s + 1] - m.a[s]) + c - m.a[s]; step(); m.seen(s); return s;
  }
};
extern "C" __declspec(dllexport) int bk_decode(const uint8_t* src, int n, uint8_t* out, int size, int* at) {
  static thread_local Model<300, 36, 6> lit[4]; static thread_local Model<40, 0, 9> lsb[4]; static thread_local Model<21, 0, 9> nbits;
  for (auto& m : lit) m.init(); for (auto& m : lsb) m.init(); nbits.init();
  uint32_t recent[8]; for (auto& r : recent) r = 1;
  uint32_t mask = 0xFAC688, last = 1; int p = 0;
  Dec d{(const uint16_t*)src, (const uint16_t*)src + n / 2};
  if (d.w() != 0x75B1) return 1;
  while (p < size) {
    *at = p; const int stop = (p & ~0xFFFF) + 0x10000 < size ? (p & ~0xFFFF) + 0x10000 : size;
    if (d.s >= d.e) return 2;
    if (!*d.s) { ++d.s; if ((const uint8_t*)d.s + (stop - p) > src + n) return 3; memcpy(out + p, d.s, stop - p); d.s += (stop - p + 1) / 2; p = stop; continue; }
    uint32_t v = d.w() << 16; v |= d.w(); const int k = v & 15; uint32_t a = v >> 4;
    if (a < 0x10000) a = a << 16 | d.w();
    d.x = a >> k; if (d.x < 0x10000) d.x = d.x << 16 | d.w();
    a = a << 16 | d.w(); d.y = 1u << (k + 16) | (a & ((1u << (k + 16)) - 1));
    if (!p) out[p++] = (uint8_t)d.bits(8);
    while (p < stop) {
      int m = p & 3, s = d.sym(lit[m], 6);
      if (s < 256) { if (last > (uint32_t)p) return *at = p, 4; out[p] = (uint8_t)(s + out[p - last]); ++p; continue; }
      if (s >= 288) { int b = s - 287; s = d.bits(b) + (1 << b) + 286; }
      int len = s - 254; uint32_t dist; s = d.sym(lsb[m], 9);
      if (s >= 8) {
        int nb = d.sym(nbits, 9); dist = d.bits(nb & 15); if (nb >= 16) dist = dist << 16 | d.w();
        dist = (32u << nb) + (dist << 5) + s - 39;
        recent[mask >> 21 & 7] = recent[mask >> 18 & 7]; recent[mask >> 18 & 7] = dist;
      } else {
        uint32_t i = mask >> (3 * s) & 7; dist = recent[i]; uint32_t keep = ~7u << (3 * s); mask = (mask & keep) | ((i + 8 * mask) & ~keep);
      }
      last = dist; if (dist > (uint32_t)p || p + len > size || d.over) return *at = p, 5;
      for (int i = 0; i < len; ++i, ++p) out[p] = out[p - dist];
    }
    if (d.x != 0x10000 || d.y != 0x10000) return *at = p, 6;
  }
  return 0;
}
