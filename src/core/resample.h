// SPDX-License-Identifier: GPL-2.0-or-later
// Picture resampling for the options window's clips: each new video frame is scaled once, here, to the exact size it
// is shown at, so GDI+ only copies it (its own scaling of ten clips a frame took most of the window's thread).
// Shrinking = area average (every source pixel counts by how much of it a target pixel covers); growing = bilinear.
// Pixels are 0xAARRGGBB; the output is opaque.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace pstf {

// Per target pixel along one axis: the source pixels it takes and their weights (sum 65536).
struct ResampleTaps {
  std::vector<int> first, count;
  std::vector<int> src;      // flattened source indices
  std::vector<uint32_t> w;   // flattened weights, 16.16
};

inline ResampleTaps MakeTaps(int src_n, int dst_n) {
  ResampleTaps t;
  t.first.resize(dst_n);
  t.count.resize(dst_n);
  const double r = static_cast<double>(src_n) / dst_n;
  for (int i = 0; i < dst_n; ++i) {
    std::vector<std::pair<int, double>> taps;
    if (r >= 1.0) {  // area: the span [i*r, (i+1)*r)
      const double a = i * r, b = (i + 1) * r;
      for (int s = static_cast<int>(a); s < src_n && s < b; ++s) {
        const double cover = std::min<double>(s + 1, b) - std::max<double>(s, a);
        if (cover > 1e-9) taps.push_back({s, cover});
      }
    } else {  // bilinear between the two nearest pixel centres
      const double c = (i + 0.5) * r - 0.5;
      const int s0 = static_cast<int>(c < 0 ? -1 : c);
      const double f = c - s0;
      const int a = std::clamp(s0, 0, src_n - 1), b = std::clamp(s0 + 1, 0, src_n - 1);
      taps.push_back({a, 1.0 - f});
      taps.push_back({b, f});
    }
    double sum = 0;
    for (auto& p : taps) sum += p.second;
    t.first[i] = static_cast<int>(t.src.size());
    t.count[i] = static_cast<int>(taps.size());
    uint32_t given = 0;
    for (size_t k = 0; k < taps.size(); ++k) {
      uint32_t w = k + 1 == taps.size() ? 65536u - given : static_cast<uint32_t>(taps[k].second / sum * 65536.0 + 0.5);
      w = std::min(w, 65536u - given);
      given += w;
      t.src.push_back(taps[k].first);
      t.w.push_back(w);
    }
  }
  return t;
}

// Tables and scratch for one source/target size pair: a clip keeps one, so each frame only does the arithmetic.
struct Resampler {
  int sw = 0, sh = 0, dw = 0, dh = 0;
  ResampleTaps tx, ty;
  std::vector<uint32_t> mid;  // horizontal pass, 8.8 per channel kept for the second
};

// src: sw x sh pixels, row stride src_stride (in pixels). dst: dw x dh, row stride dst_stride.
inline void Resample(Resampler& rs, const uint32_t* src, int sw, int sh, int src_stride, uint32_t* dst, int dw, int dh,
                     int dst_stride) {
  if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
  if (rs.sw != sw || rs.dw != dw) rs.tx = MakeTaps(sw, dw);
  if (rs.sh != sh || rs.dh != dh) rs.ty = MakeTaps(sh, dh);
  rs.sw = sw, rs.sh = sh, rs.dw = dw, rs.dh = dh;
  const ResampleTaps &tx = rs.tx, &ty = rs.ty;
  std::vector<uint32_t>& mid = rs.mid;
  mid.resize(static_cast<size_t>(dw) * sh * 3);
  for (int y = 0; y < sh; ++y) {
    const uint32_t* row = src + static_cast<size_t>(y) * src_stride;
    uint32_t* m = &mid[static_cast<size_t>(y) * dw * 3];
    for (int x = 0; x < dw; ++x) {
      uint64_t r = 0, g = 0, b = 0;
      for (int k = 0; k < tx.count[x]; ++k) {
        const uint32_t p = row[tx.src[tx.first[x] + k]], w = tx.w[tx.first[x] + k];
        r += static_cast<uint64_t>((p >> 16) & 0xFF) * w;
        g += static_cast<uint64_t>((p >> 8) & 0xFF) * w;
        b += static_cast<uint64_t>(p & 0xFF) * w;
      }
      m[x * 3] = static_cast<uint32_t>(r >> 8);
      m[x * 3 + 1] = static_cast<uint32_t>(g >> 8);
      m[x * 3 + 2] = static_cast<uint32_t>(b >> 8);
    }
  }
  for (int y = 0; y < dh; ++y) {
    uint32_t* out = dst + static_cast<size_t>(y) * dst_stride;
    for (int x = 0; x < dw; ++x) {
      uint64_t r = 0, g = 0, b = 0;
      for (int k = 0; k < ty.count[y]; ++k) {
        const uint32_t* m = &mid[(static_cast<size_t>(ty.src[ty.first[y] + k]) * dw + x) * 3];
        const uint32_t w = ty.w[ty.first[y] + k];
        r += static_cast<uint64_t>(m[0]) * w;
        g += static_cast<uint64_t>(m[1]) * w;
        b += static_cast<uint64_t>(m[2]) * w;
      }
      auto ch = [](uint64_t v) { return static_cast<uint32_t>(std::min<uint64_t>(255, (v + (1u << 23)) >> 24)); };
      out[x] = 0xFF000000u | (ch(r) << 16) | (ch(g) << 8) | ch(b);
    }
  }
}

inline void Resample(const uint32_t* src, int sw, int sh, int src_stride, uint32_t* dst, int dw, int dh, int dst_stride) {
  Resampler rs;
  Resample(rs, src, sw, sh, src_stride, dst, dw, dh, dst_stride);
}

}  // namespace pstf
