// SPDX-License-Identifier: GPL-2.0-or-later
// HD creature sprites (.HDS, written by tools/hires/sprites.py build). Pure logic.
//
// Little endian. Header (32 bytes): char[4] "HDS1", u16 version, u8 scale, u8 margin (x1 px on every side of
// a frame), u16 frame count, u16 cycle count, u32 offsets of the frame table, the cycle table and the lookup,
// u32 lookup length, u32 CRC-32 of the source BAM file. Frame table (16 bytes, BAM frame-entry order): u16 w,
// u16 h, i16 cx, i16 cy (the BAM's, x1), u32 offset, u32 size of a zstd or zlib stream (0 = no HD version).
// Cycles: u16 count, u16 first lookup index. Lookup: u16 frame entries.
// A stream unpacks to the BC3 image ((w + 2 margin) * scale by (h + 2 margin) * scale, straight alpha), then
// (w + 2 margin) * (h + 2 margin) RGBA8 texels: the same image, premultiplied, boxed down to x1 and blurred
// (gaussian, 1.2 px, 5 taps), which the shader compares with the engine's own draw blurred the same way.
// Version 2 = a creature the engine recolours by blocks of its palette (townies, thugs, zombies): the x1 texels
// are the BAM's in the guide palette the art was made from, not blurred, alpha = its block (0 = colours of its own,
// 1..7, kNoRegion = not the body), and TexW * TexH bytes follow with the block of every HD texel.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pstf::hires {

struct HdsFrame {
  uint16_t w = 0, h = 0;  // BAM frame, x1
  int16_t cx = 0, cy = 0;
  uint32_t offset = 0, size = 0;
};

constexpr uint8_t kNoRegion = 255;

struct HdsFile {
  int scale = 0, margin = 0;
  bool regions = false;  // version 2
  std::vector<HdsFrame> frames;
  std::vector<uint16_t> cycle_count, cycle_first, lookup;

  int FrameIndex(int cycle, int frame) const;  // BAM frame entry, -1 = out of range
  // HD image size in texels and the byte counts of the two parts of a frame's stream.
  int TexW(const HdsFrame& f) const { return (f.w + 2 * margin) * scale; }
  int TexH(const HdsFrame& f) const { return (f.h + 2 * margin) * scale; }
  size_t Bc3Bytes(const HdsFrame& f) const { return size_t((TexW(f) + 3) / 4) * size_t((TexH(f) + 3) / 4) * 16; }
  size_t LowBytes(const HdsFrame& f) const { return size_t(f.w + 2 * margin) * size_t(f.h + 2 * margin) * 4; }
  size_t RegionBytes(const HdsFrame& f) const { return regions ? size_t(TexW(f)) * size_t(TexH(f)) : 0; }
};

constexpr size_t kHdsHeader = 32;
// Bytes from the file's start that hold the header and every table; 0 = not an HDS header. `n` >= kHdsHeader.
size_t HdsTablesSize(const uint8_t* head, size_t n);
// Parses the header and tables (`b` = the first HdsTablesSize bytes); frames must lie inside file_size.
bool ParseHds(const std::vector<uint8_t>& b, uint64_t file_size, HdsFile* out);

// Where a frame's HD image lies in draw space (x1 px): the BAM's frame rect around the feet (mirrored draws
// flip it), grown by the margin.
struct HdRect {
  float x0, y0, x1, y1;
};
inline HdRect PlaceHd(const HdsFrame& f, int margin, int anchor_x, int anchor_y, bool mirror) {
  const int left = mirror ? anchor_x - (f.w - f.cx) : anchor_x - f.cx, top = anchor_y - f.cy;
  return {float(left - margin), float(top - margin), float(left + f.w + margin), float(top + f.h + margin)};
}

// A creature drawn as two pictures at the same feet (BG2/IWD bodies: the weapon is its own BAM) becomes one: the smallest
// frame that holds both. Mirrored or not, PlaceHd puts it where the two would lie.
inline HdsFrame JoinFrames(const HdsFrame& a, const HdsFrame& b) {
  HdsFrame j;
  const int cx = a.cx > b.cx ? a.cx : b.cx, cy = a.cy > b.cy ? a.cy : b.cy;
  const int r = a.w - a.cx > b.w - b.cx ? a.w - a.cx : b.w - b.cx, d = a.h - a.cy > b.h - b.cy ? a.h - a.cy : b.h - b.cy;
  j.cx = int16_t(cx);
  j.cy = int16_t(cy);
  j.w = uint16_t(cx + r);
  j.h = uint16_t(cy + d);
  return j;
}
// BG2's placeholder animations (a weapon BAM for an attack without one) are 6x6 px of nothing; sprites.py makes no HD
// file for them.
inline bool PlaceholderFrame(int w, int h) { return w <= 8 && h <= 8; }

}  // namespace pstf::hires
