// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/jpeg.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "core/inflate.h"

namespace pstf {
namespace {

constexpr uint8_t kZigZag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                 41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr int64_t kMaxPixels = 64 << 20;

struct Huff {
  bool set = false;
  uint8_t fast_len[512] = {}, fast_sym[512] = {};  // codes of 9 bits and less
  int32_t max_code[18] = {}, offset[17] = {};
  uint8_t sym[256] = {};
  int count = 0;

  bool Build(const uint8_t* counts, const uint8_t* symbols, int n) {
    std::memset(fast_len, 0, sizeof fast_len);
    std::memcpy(sym, symbols, static_cast<size_t>(n));
    count = n;
    int code = 0, k = 0;
    for (int len = 1; len <= 16; ++len) {
      offset[len] = k - code;
      for (int i = 0; i < counts[len - 1]; ++i, ++k, ++code) {
        if (code >= (1 << len)) return false;
        if (len > 9) continue;
        const int first = code << (9 - len), num = 1 << (9 - len);
        std::memset(fast_len + first, len, static_cast<size_t>(num));
        std::memset(fast_sym + first, sym[k], static_cast<size_t>(num));
      }
      max_code[len] = code;  // one past the last code of this length
      code <<= 1;
    }
    return set = true;
  }
};

struct Bits {
  const uint8_t *p, *end;
  uint32_t acc = 0;
  int n = 0;
  int past = 0;  // bytes made up after the data ended

  void Fill() {
    while (n <= 24) {
      uint32_t b = 0;
      if (p < end && !(p[0] == 0xFF && (p + 1 >= end || p[1] != 0))) {
        b = *p;
        p += b == 0xFF ? 2 : 1;
      } else {
        ++past;
      }
      acc |= b << (24 - n);
      n += 8;
    }
  }
  int Peek(int k) {
    if (n < k) Fill();
    return static_cast<int>(acc >> (32 - k));
  }
  void Drop(int k) { acc <<= k, n -= k; }
  int Get(int k) {
    if (!k) return 0;
    const int v = Peek(k);
    Drop(k);
    return v;
  }
  int Signed(int k) {  // JPEG's "extend"
    const int v = Get(k);
    return k && v < (1 << (k - 1)) ? v - (1 << k) + 1 : v;
  }
  int Symbol(const Huff& h) {
    const int look = Peek(16), f = look >> 7;
    if (h.fast_len[f]) {
      Drop(h.fast_len[f]);
      return h.fast_sym[f];
    }
    for (int len = 10; len <= 16; ++len) {
      const int code = look >> (16 - len);
      if (code < h.max_code[len]) {
        const int at = code + h.offset[len];
        Drop(len);
        return at >= 0 && at < h.count ? h.sym[at] : -1;
      }
    }
    return -1;
  }
};

struct Component {
  int id = 0, h = 1, v = 1, tq = 0, dc = 0, ac = 0, pred = 0;
  int stride = 0, rows = 0;
  std::vector<uint8_t> px;
};

// One 8-point inverse DCT over v[0], v[step], ..
void Idct8(float* v, int step) {
  constexpr float c1 = 0.98078528f, c2 = 0.92387953f, c3 = 0.83146961f, c4 = 0.70710678f, c5 = 0.55557023f, c6 = 0.38268343f,
                  c7 = 0.19509032f;
  const float a0 = v[0], a1 = v[step], a2 = v[2 * step], a3 = v[3 * step], a4 = v[4 * step], a5 = v[5 * step], a6 = v[6 * step],
              a7 = v[7 * step];
  const float s = (a0 + a4) * c4, d = (a0 - a4) * c4, e = a2 * c2 + a6 * c6, f = a2 * c6 - a6 * c2;
  const float e0 = s + e, e3 = s - e, e1 = d + f, e2 = d - f;
  const float o0 = a1 * c1 + a3 * c3 + a5 * c5 + a7 * c7, o1 = a1 * c3 - a3 * c7 - a5 * c1 - a7 * c5;
  const float o2 = a1 * c5 - a3 * c1 + a5 * c7 + a7 * c3, o3 = a1 * c7 - a3 * c5 + a5 * c3 - a7 * c1;
  v[0] = (e0 + o0) * 0.5f, v[7 * step] = (e0 - o0) * 0.5f;
  v[step] = (e1 + o1) * 0.5f, v[6 * step] = (e1 - o1) * 0.5f;
  v[2 * step] = (e2 + o2) * 0.5f, v[5 * step] = (e2 - o2) * 0.5f;
  v[3 * step] = (e3 + o3) * 0.5f, v[4 * step] = (e3 - o3) * 0.5f;
}

uint8_t Clamp(float x) { return static_cast<uint8_t>(x <= 0 ? 0 : x >= 255 ? 255 : x + 0.5f); }

bool DecodeBlock(Bits* b, Component* c, const Huff& dc, const Huff& ac, const uint16_t* q, uint8_t* to) {
  float v[64] = {};
  const int t = b->Symbol(dc);
  if (t < 0 || t > 15) return false;
  c->pred += b->Signed(t);
  v[0] = static_cast<float>(c->pred * q[0]);
  bool flat = true;
  for (int k = 1; k < 64;) {
    const int rs = b->Symbol(ac);
    if (rs < 0) return false;
    const int run = rs >> 4, size = rs & 15;
    if (!size) {
      if (run != 15) break;
      k += 16;
      continue;
    }
    k += run;
    if (k > 63) return false;
    v[kZigZag[k]] = static_cast<float>(b->Signed(size) * q[k]);
    flat = false;
    ++k;
  }
  if (flat) {
    const uint8_t p = Clamp(v[0] / 8 + 128);
    for (int y = 0; y < 8; ++y) std::memset(to + y * c->stride, p, 8);
    return true;
  }
  for (int x = 0; x < 8; ++x) Idct8(v + x, 8);
  for (int y = 0; y < 8; ++y) {
    Idct8(v + y * 8, 1);
    for (int x = 0; x < 8; ++x) to[y * c->stride + x] = Clamp(v[y * 8 + x] + 128);
  }
  return true;
}

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

}  // namespace

bool DecodeJpeg(const uint8_t* d, size_t n, Pixels* out) {
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return false;
  uint16_t q[4][64] = {};
  std::vector<Huff> tables(8);
  Huff* const huff[2] = {&tables[0], &tables[4]};
  std::vector<Component> comps;
  int w = 0, h = 0, hmax = 1, vmax = 1, restart = 0;
  size_t at = 2;
  while (at + 4 <= n) {
    if (d[at] != 0xFF) return false;
    const uint8_t m = d[at + 1];
    if (m == 0xFF) {
      ++at;
      continue;
    }
    if (m == 0xD9) return false;
    const size_t len = size_t(d[at + 2]) << 8 | d[at + 3];
    if (len < 2 || at + 2 + len > n) return false;
    const uint8_t *p = d + at + 4, *end = d + at + 2 + len;
    at += 2 + len;
    if (m == 0xDB) {
      while (p < end) {
        const int wide = *p >> 4, id = *p & 15;
        if (id > 3 || end - p < 1 + 64 * (wide ? 2 : 1)) return false;
        ++p;
        for (int i = 0; i < 64; ++i, p += wide ? 2 : 1) q[id][i] = wide ? static_cast<uint16_t>(p[0] << 8 | p[1]) : *p;
      }
    } else if (m == 0xC4) {
      while (p < end) {
        const int kind = *p >> 4, id = *p & 15;
        if (kind > 1 || id > 3 || end - p < 17) return false;
        int num = 0;
        for (int i = 1; i <= 16; ++i) num += p[i];
        if (num > 256 || end - p < 17 + num || !huff[kind][id].Build(p + 1, p + 17, num)) return false;
        p += 17 + num;
      }
    } else if (m == 0xDD) {
      if (end - p < 2) return false;
      restart = p[0] << 8 | p[1];
    } else if (m == 0xC0 || m == 0xC1) {
      if (end - p < 6 || p[0] != 8 || !comps.empty()) return false;
      h = p[1] << 8 | p[2], w = p[3] << 8 | p[4];
      const int num = p[5];
      if (!w || !h || int64_t(w) * h > kMaxPixels || (num != 1 && num != 3) || end - p < 6 + 3 * num) return false;
      for (int i = 0; i < num; ++i) {
        Component c;
        c.id = p[6 + 3 * i], c.h = p[7 + 3 * i] >> 4, c.v = p[7 + 3 * i] & 15, c.tq = p[8 + 3 * i];
        if (c.h < 1 || c.h > 2 || c.v < 1 || c.v > 2 || c.tq > 3) return false;
        if (num == 1) c.h = c.v = 1;
        hmax = std::max(hmax, c.h), vmax = std::max(vmax, c.v);
        comps.push_back(c);
      }
    } else if (m >= 0xC2 && m <= 0xCF && m != 0xC8 && m != 0xCC) {
      return false;  // progressive, lossless, arithmetic
    } else if (m == 0xDA) {
      if (comps.empty() || end - p < 1 + 2 * p[0] || p[0] != comps.size()) return false;
      for (size_t i = 0; i < comps.size(); ++i) {
        if (p[1 + 2 * i] != comps[i].id) return false;
        comps[i].dc = p[2 + 2 * i] >> 4, comps[i].ac = p[2 + 2 * i] & 15;
        if (comps[i].dc > 3 || comps[i].ac > 3 || !huff[0][comps[i].dc].set || !huff[1][comps[i].ac].set) return false;
      }
      break;
    }
    if (at + 4 > n) return false;
  }
  if (comps.empty()) return false;  // `at` is at the scan's first byte now

  const int mw = (w + 8 * hmax - 1) / (8 * hmax), mh = (h + 8 * vmax - 1) / (8 * vmax);
  for (Component& c : comps) {
    c.stride = mw * c.h * 8, c.rows = mh * c.v * 8;
    c.px.assign(size_t(c.stride) * c.rows, 0);
  }
  Bits b{d + at, d + n};
  int left = restart;
  for (int my = 0; my < mh; ++my)
    for (int mx = 0; mx < mw; ++mx) {
      if (restart && !left) {
        while (b.p + 1 < b.end && !(b.p[0] == 0xFF && b.p[1] >= 0xD0 && b.p[1] <= 0xD7)) ++b.p;
        if (b.p + 1 >= b.end) return false;
        b = Bits{b.p + 2, b.end};
        for (Component& c : comps) c.pred = 0;
        left = restart;
      }
      --left;
      for (Component& c : comps)
        for (int y = 0; y < c.v; ++y)
          for (int x = 0; x < c.h; ++x)
            if (!DecodeBlock(&b, &c, huff[0][c.dc], huff[1][c.ac], q[c.tq],
                             &c.px[size_t(my * c.v + y) * 8 * c.stride + size_t(mx * c.h + x) * 8]))
              return false;
      if (b.past > 8) return false;  // the file ends too early
    }

  out->w = w, out->h = h;
  out->rgba.resize(size_t(w) * h * 4);
  std::vector<uint8_t> row[3];
  for (int y = 0; y < h; ++y) {
    const uint8_t* src[3] = {};
    for (size_t i = 0; i < comps.size(); ++i) {
      const Component& c = comps[i];
      const uint8_t* line = &c.px[size_t(y * c.v / vmax) * c.stride];
      if (c.h == hmax && c.v == vmax) {
        src[i] = line;
        continue;
      }
      // Chroma between its samples (their centres lie between the luma ones), as other decoders draw it.
      const int cw = (w * c.h + hmax - 1) / hmax, ch = (h * c.v + vmax - 1) / vmax;
      const float fy = std::clamp((y + 0.5f) * c.v / vmax - 0.5f, 0.0f, float(ch - 1));
      const int y0 = int(fy), y1 = std::min(y0 + 1, ch - 1), wy = int((fy - y0) * 16 + 0.5f);
      const uint8_t *l0 = &c.px[size_t(y0) * c.stride], *l1 = &c.px[size_t(y1) * c.stride];
      row[i].resize(size_t(w));
      for (int x = 0; x < w; ++x) {
        int x0 = x, x1 = x, wx = 0;
        if (c.h != hmax) {
          const int t = std::clamp(x * 2 - 1, 0, (cw - 1) * 4);  // quarter samples
          x0 = t >> 2, x1 = std::min(x0 + 1, cw - 1), wx = (t & 3) * 4;
        }
        const int top = l0[x0] * (16 - wx) + l0[x1] * wx, bottom = l1[x0] * (16 - wx) + l1[x1] * wx;
        row[i][size_t(x)] = static_cast<uint8_t>((top * (16 - wy) + bottom * wy + 128) >> 8);
      }
      src[i] = row[i].data();
    }
    uint8_t* o = &out->rgba[size_t(y) * w * 4];
    for (int x = 0; x < w; ++x, o += 4) {
      o[3] = 255;
      const float l = src[0][x];
      if (comps.size() == 1) {
        o[0] = o[1] = o[2] = src[0][x];
        continue;
      }
      const float cb = float(src[1][x]) - 128, cr = float(src[2][x]) - 128;
      o[0] = Clamp(l + 1.402f * cr), o[1] = Clamp(l - 0.344136f * cb - 0.714136f * cr), o[2] = Clamp(l + 1.772f * cb);
    }
  }
  return true;
}

bool DecodePng(const uint8_t* d, size_t n, Pixels* out) {
  static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
  if (n < 33 || std::memcmp(d, kSig, 8) != 0) return false;
  int w = 0, h = 0, type = -1;
  std::vector<uint8_t> z, palette, alpha;
  for (size_t at = 8; at + 12 <= n;) {
    const uint32_t len = Be32(d + at);
    const uint8_t *tag = d + at + 4, *p = d + at + 8;
    if (len > n - at - 12) return false;
    if (std::memcmp(tag, "IHDR", 4) == 0) {
      if (len < 13) return false;
      w = int(Be32(p)), h = int(Be32(p + 4)), type = p[9];
      if (w <= 0 || h <= 0 || int64_t(w) * h > kMaxPixels || p[8] != 8 || p[12] != 0) return false;
    } else if (std::memcmp(tag, "PLTE", 4) == 0) {
      palette.assign(p, p + len);
    } else if (std::memcmp(tag, "tRNS", 4) == 0) {
      alpha.assign(p, p + len);
    } else if (std::memcmp(tag, "IDAT", 4) == 0) {
      z.insert(z.end(), p, p + len);
    } else if (std::memcmp(tag, "IEND", 4) == 0) {
      break;
    }
    at += 12 + size_t(len);
  }
  const int ch = type == 0 || type == 3 ? 1 : type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 0;
  if (!ch || z.empty() || (type == 3 && palette.size() < 3)) return false;
  const size_t stride = size_t(w) * ch;
  std::vector<uint8_t> raw;
  if (!ZlibInflate(z.data(), z.size(), &raw, (stride + 1) * size_t(h)) || raw.size() < (stride + 1) * size_t(h)) return false;
  out->w = w, out->h = h;
  out->rgba.resize(size_t(w) * h * 4);
  const std::vector<uint8_t> none(stride, 0);
  const uint8_t* up = none.data();
  for (int y = 0; y < h; ++y) {
    uint8_t* row = &raw[size_t(y) * (stride + 1)];
    const int filter = *row++;
    if (filter > 4) return false;
    for (size_t i = 0; i < stride; ++i) {
      const int a = i >= size_t(ch) ? row[i - ch] : 0, b = up[i], c = i >= size_t(ch) ? up[i - ch] : 0;
      int add = 0;
      if (filter == 1) add = a;
      if (filter == 2) add = b;
      if (filter == 3) add = (a + b) / 2;
      if (filter == 4) {
        const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
        add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      row[i] = static_cast<uint8_t>(row[i] + add);
    }
    up = row;
    uint8_t* o = &out->rgba[size_t(y) * w * 4];
    for (int x = 0; x < w; ++x, o += 4, row += ch) {
      if (type == 3) {
        const size_t k = row[0];
        if (k * 3 + 2 >= palette.size()) return false;
        std::memcpy(o, &palette[k * 3], 3);
        o[3] = k < alpha.size() ? alpha[k] : 255;
      } else {
        o[0] = row[0], o[1] = row[ch > 2 ? 1 : 0], o[2] = row[ch > 2 ? 2 : 0];
        o[3] = ch == 2 ? row[1] : ch == 4 ? row[3] : 255;
      }
    }
  }
  return true;
}

}  // namespace pstf
