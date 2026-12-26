// SPDX-License-Identifier: GPL-2.0-or-later
// Pictures without a system library (pure): baseline JPEG and 8-bit PNG, as our preview and UI files are. Windows reads
// the same files with WIC (core/media_reader.cpp); the Linux library uses these.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pstf {

struct Pixels {
  int w = 0, h = 0;
  std::vector<uint8_t> rgba;  // w*h*4, top row first
};

// Baseline (SOF0/SOF1) with one or three components, any 1x/2x sampling, restart markers. Alpha 255.
// False for anything else (progressive, 12-bit, CMYK) and for a broken file.
bool DecodeJpeg(const uint8_t* data, size_t n, Pixels* out);

// 8 bits a channel, gray, gray+alpha, RGB, RGBA or palette, not interlaced.
bool DecodePng(const uint8_t* data, size_t n, Pixels* out);

}  // namespace pstf
