// SPDX-License-Identifier: GPL-2.0-or-later
#include "mini_test.h"
#include "modules/hires/sprite_file.h"
#include "modules/hires/tile_scale.h"

#include <cstring>

using namespace pstf::hires;

TEST_CASE("hires: scale from the TIS header's tile dimension") {
  CHECK(ScaleFromTileDim(64) == 1);
  CHECK(ScaleFromTileDim(128) == 2);
  CHECK(ScaleFromTileDim(256) == 4);
  CHECK(ScaleFromTileDim(512) == 8);
  CHECK(ScaleFromTileDim(0) == 0);      // BIF tileset: no header field
  CHECK(ScaleFromTileDim(192) == 0);    // 3x: not a power of two
  CHECK(ScaleFromTileDim(1024) == 0);   // past x8
  CHECK(ScaleFromTileDim(100) == 0);
}

TEST_CASE("hires: an HD tile's texel span stays inside int16 TexCoords") {
  CHECK(SpanFits(0, 0, 4));
  CHECK(SpanFits(4096 - 256, 4096 - 256, 4));
  CHECK(SpanFits(32767 - 256, 0, 4));
  CHECK(!SpanFits(32767 - 255, 0, 4));
  CHECK(!SpanFits(-1, 0, 4));
}

namespace {
// One 2x3 frame (centre 1,2) with a 10-byte stream, one cycle that shows it twice.
std::vector<uint8_t> SmallHds() {
  std::vector<uint8_t> b(32 + 16 + 4 + 4 + 10, 0);
  auto u16 = [&](size_t o, int v) { const uint16_t x = uint16_t(v); std::memcpy(&b[o], &x, 2); };
  auto u32 = [&](size_t o, uint32_t v) { std::memcpy(&b[o], &v, 4); };
  std::memcpy(b.data(), "HDS1", 4);
  u16(4, 1);
  b[6] = 4;
  b[7] = 1;
  u16(8, 1);
  u16(10, 1);
  u32(12, 32);
  u32(16, 48);
  u32(20, 52);
  u32(24, 2);
  u16(32, 2);
  u16(34, 3);
  u16(36, 1);
  u16(38, 2);
  u32(40, 56);
  u32(44, 10);
  u16(48, 2);
  return b;
}
}  // namespace

TEST_CASE("hires: .HDS tables") {
  const auto b = SmallHds();
  CHECK(HdsTablesSize(b.data(), 32) == 56);
  HdsFile f;
  CHECK(ParseHds(b, b.size(), &f));
  CHECK(f.scale == 4 && f.margin == 1 && f.frames.size() == 1);
  CHECK(f.TexW(f.frames[0]) == 16 && f.TexH(f.frames[0]) == 20);
  CHECK(f.Bc3Bytes(f.frames[0]) == 4 * 5 * 16);
  CHECK(f.LowBytes(f.frames[0]) == 4 * 5 * 4);
  CHECK(f.FrameIndex(0, 1) == 0);
  CHECK(f.FrameIndex(0, 2) == -1);
  CHECK(f.FrameIndex(1, 0) == -1);
  CHECK(!ParseHds(b, b.size() - 1, &f));  // the stream ends past the file
  CHECK(!f.regions && f.RegionBytes(f.frames[0]) == 0);
  auto bad = b;
  bad[4] = 2;  // version 2: the palette block of every HD texel follows
  CHECK(ParseHds(bad, bad.size(), &f));
  CHECK(f.regions && f.RegionBytes(f.frames[0]) == 16 * 20);
  bad[4] = 3;
  CHECK(HdsTablesSize(bad.data(), bad.size()) == 0);
  bad = b;
  bad[0] = 'X';
  CHECK(HdsTablesSize(bad.data(), bad.size()) == 0);
  CHECK(!ParseHds(std::vector<uint8_t>(b.begin(), b.begin() + 40), b.size(), &f));
}

TEST_CASE("hires: an HD sprite covers the BAM frame's rect plus its margin, mirrored round the feet") {
  HdsFrame f;
  f.w = 50;
  f.h = 90;
  f.cx = 20;
  f.cy = 80;
  const HdRect r = PlaceHd(f, 1, 100, 200, false), m = PlaceHd(f, 1, 100, 200, true);
  CHECK(r.x0 == 79 && r.x1 == 131 && r.y0 == 119 && r.y1 == 211);
  CHECK(m.x0 == 69 && m.x1 == 121 && m.y0 == 119 && m.y1 == 211);
}
