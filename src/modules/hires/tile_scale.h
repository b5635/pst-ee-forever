// SPDX-License-Identifier: GPL-2.0-or-later
// Pure rules of HD area tiles (no engine access). Ported from InfinityEngine-Enhancer
// (src/iee/game/tile_upscale.cpp, scale_factor_from_tile_dimension):
//   Copyright (c) 2025 Gabriel. MIT License:
//   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
//   associated documentation files (the "Software"), to deal in the Software without restriction, including
//   without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
//   copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the
//   following conditions: The above copyright notice and this permission notice shall be included in all
//   copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY
//   KIND, EXPRESS OR IMPLIED.
#pragma once
#include <cstdint>

namespace pstf::hires {

constexpr uint32_t kTileDim = 64;  // the engine's world tile, screen and vanilla texture alike

// Scale of a TIS from its header's tile dimension: 64 -> 1, 128 -> 2, 256 -> 4, 512 -> 8; anything else
// (0, not a power-of-two multiple of 64, > 512) -> 0 = not ours to draw, the engine draws it.
inline int ScaleFromTileDim(uint32_t dim) {
  if (dim < kTileDim || dim > 8 * kTileDim || dim % kTileDim != 0) return 0;
  const uint32_t s = dim / kTileDim;
  return (s & (s - 1)) == 0 ? static_cast<int>(s) : 0;
}

// Texture span of one 64 px world tile in an HD page: the screen quad stays 64x64, the UVs widen.
// Engine TexCoords are int16, so a span must end inside 32767.
inline bool SpanFits(int32_t u, int32_t v, int scale) {
  const int32_t d = static_cast<int32_t>(kTileDim) * scale;
  return u >= 0 && v >= 0 && u + d <= 32767 && v + d <= 32767;
}

}  // namespace pstf::hires
