// SPDX-License-Identifier: GPL-2.0-or-later
#include "mini_test.h"
#include "modules/hires/effect_motion.h"
#include "modules/hires/frame_reader.h"
#include "modules/hires/sprite_file.h"
#include "modules/hires/tile_scale.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <cstdio>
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

TEST_CASE("hires: frames read ahead come out whole, once, and a bad one is left to the game thread") {
  // Two zlib streams of one stored block each ("HD!" and "x4"), the second with its size asked for wrong.
  const uint8_t file[] = {0x78, 0x01, 1, 3, 0, 0xFC, 0xFF, 'H', 'D', '!', 0x01, 0x84, 0x00, 0xAE,
                          0x78, 0x01, 1, 2, 0, 0xFD, 0xFF, 'x', '4', 0x01, 0x26, 0x00, 0xAD};
  const wchar_t* path = L"pstf_test_reader.bin";
  FILE* f = _wfopen(path, L"wb");
  CHECK(f != nullptr);
  if (!f) return;
  fwrite(file, 1, sizeof file, f);
  fclose(f);
  static pstf::hires::FrameReader r;  // its thread is never joined
  std::vector<uint8_t> out;
  CHECK(!r.Take("A/0", &out));  // never asked for
  r.Ask("A/0", path, 0, 14, 3);
  r.Ask("A/0", path, 0, 14, 3);  // twice is once
  r.Ask("A/1", path, 14, 13, 5);
  r.Settle();
  CHECK(r.ready_bytes() == 3);
  CHECK(r.Take("A/0", &out));
  CHECK(out == (std::vector<uint8_t>{'H', 'D', '!'}));
  CHECK(!r.Take("A/0", &out));
  CHECK(!r.Take("A/1", &out));
  CHECK(r.ready_bytes() == 0);
  r.Ask("A/2", path, 0, 14, 3);
  while (!r.Take("A/2", &out, true)) std::this_thread::yield();  // looked for before it is read: still handed over
  CHECK(out.size() == 3);
  _wremove(path);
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

TEST_CASE("hires: a body and its weapon become one frame that covers both, mirrored too") {
  HdsFrame body, sword;
  body.w = 50, body.h = 90, body.cx = 20, body.cy = 80;
  sword.w = 40, sword.h = 12, sword.cx = 35, sword.cy = 60;
  const HdsFrame j = JoinFrames(body, sword);
  CHECK(j.cx == 35 && j.cy == 80 && j.w == 65 && j.h == 90);  // left by the sword, the rest by the body
  for (bool mirror : {false, true}) {
    const HdRect u = PlaceHd(j, 1, 100, 200, mirror), a = PlaceHd(body, 1, 100, 200, mirror), b = PlaceHd(sword, 1, 100, 200, mirror);
    CHECK(u.x0 == (a.x0 < b.x0 ? a.x0 : b.x0) && u.x1 == (a.x1 > b.x1 ? a.x1 : b.x1));
    CHECK(u.y0 == (a.y0 < b.y0 ? a.y0 : b.y0) && u.y1 == (a.y1 > b.y1 ? a.y1 : b.y1));
  }
  CHECK(PlaceholderFrame(6, 6) && !PlaceholderFrame(12, 6));  // MYU1AA4: BG2's empty weapon for an attack without one
}

TEST_CASE("hires: an effect glides from its last picture to the new one, one step late") {
  EffectClock c;
  CHECK(c.Step(0, 10, 0.5f, 1).from == -1);  // the first picture: nothing to come from
  CHECK(c.Step(0, 11, 0.5f, 2).from == -1);
  auto p = c.Step(1, 12, 0.0f, 3);  // 2 ticks a picture
  CHECK(p.from == 0 && p.to == 1 && p.t == 0.0f);
  p = c.Step(1, 12, 0.5f, 4);
  CHECK(p.from == 0 && p.t == 0.25f);
  p = c.Step(1, 13, 0.5f, 5);
  CHECK(p.from == 0 && p.t == 0.75f);
  CHECK(c.Step(1, 14, 0.0f, 6).from == -1);  // there
  CHECK(c.Step(2, 40, 0.0f, 7).from == -1);  // it stood: a pause, not a slow motion
  CHECK(c.Step(3, 41, 0.0f, 8).from == 2);
  CHECK(c.Step(4, 41, 0.0f, 8).from == -1);  // two pictures of one cell in one frame: no motion of its own
  CHECK(c.Step(5, 42, 0.0f, 9).from == -1);
}

TEST_CASE("hires: an effect the engine steps after 1, 3, 1, 3 ticks moves evenly") {
  EffectClock c;
  int frame = 0, left = 3;
  bool longer = false;
  double last = 0, lo = 9, hi = 0;
  for (uint64_t i = 0; i < 4 * 80; ++i) {
    const uint64_t tick = 100 + i / 4;
    if (i % 4 == 0 && left-- == 0) {
      ++frame;
      longer = !longer;
      left = longer ? 2 : 0;  // the new picture stands 3 or 1 ticks
    }
    c.Step(frame, tick, float(i % 4) / 4, i);
    if (i >= 4 * 24) {  // it has seen a few steps
      lo = std::min(lo, c.shown() - last);
      hi = std::max(hi, c.shown() - last);
    }
    last = c.shown();
  }
  CHECK(lo > 0.125 * 0.7 && hi < 0.125 * 1.4);  // half a picture a tick, four draws a tick
  CHECK(c.delay() < 4);
}

TEST_CASE("hires: .HDM motion table") {
  std::vector<uint8_t> b(16 + 2 * 24 + 5, 0);
  std::memcpy(b.data(), "HDM1", 4);
  b[4] = 1;
  b[6] = 2;
  MotionPair p[2];
  p[0].a = 3, p[0].b = 4, p[0].w = p[0].h = 8, p[0].offset = 64, p[0].size = 5;
  p[1] = p[0], p[1].a = 4, p[1].b = 0;
  std::memcpy(&b[16], p, 48);
  CHECK(HdmTableSize(b.data(), b.size()) == 64);
  std::vector<MotionPair> m;
  CHECK(ParseHdm(b, b.size(), &m));
  CHECK(FindPair(m, 3, 4) == 0 && FindPair(m, 4, 0) == 1 && FindPair(m, 4, 5) == -1 && FindPair(m, 0, 3) == -1);
  CHECK(!ParseHdm(b, b.size() - 1, &m));  // a stream ends past the file
  std::swap(b[16], b[40]);
  CHECK(!ParseHdm(b, b.size(), &m));  // not sorted
  b[0] = 'X';
  CHECK(HdmTableSize(b.data(), b.size()) == 0);
}

#include "modules/hires/preload_logic.h"

TEST_CASE("hires preload: creature codes from RESDATA.INI") {
  const std::string ini =
      "[2]\t// Annah\nhitsound=ana141b\nhitframe=0\nattack1=dat1ann\nwalk=dwlkann\nwalkscale=5\nbestiary=4\n\n"
      "[49]\t// Nameless One with Dagger\r\nAt1Sound=swi_01a\r\nwalk=dwlknod\r\nstand=dstdnof\r\nstance=DSTCNOD\r\n"
      "[50] // fists\nwalk=dwlknof\n";
  const auto m = pstf::hires::ParseAnimCodes(ini);
  CHECK(m.size() == 3);
  CHECK(m.at(2) == std::vector<std::string>{"ANN"});
  CHECK((m.at(49) == std::vector<std::string>{"NOD", "NOF"}));
  CHECK(m.at(50) == std::vector<std::string>{"NOF"});
  CHECK(pstf::hires::AnimCode("DWLKHLMB") == "HLM");
  CHECK(pstf::hires::AnimCode("spwi107").empty());
}

TEST_CASE("hires preload: cache size, auto from the PC or the ini's number") {
  using pstf::hires::ChooseCacheMb;
  using pstf::hires::MemFacts;
  // This PC: 32 GB, ~14 GB free, RTX 4060 Ti 16 GB: the old 6 GB.
  CHECK(ChooseCacheMb(0, MemFacts{14000, 32600, 15800, false}).mb == 6144);
  // The Nexus report: 16 GB, integrated graphics, ~9.5 GB free: (9500-4096)*2/5 = 2161 -> 2048.
  auto igpu = ChooseCacheMb(0, MemFacts{9500, 16000, 0, true});
  CHECK(igpu.mb == 2048);
  CHECK(igpu.automatic);
  CHECK(std::string(igpu.why) == "free RAM (integrated graphics)");
  // Integrated graphics ignores the GPU number (its "budget" is the same RAM).
  CHECK(ChooseCacheMb(0, MemFacts{9500, 16000, 8000, true}).mb == 2048);
  // 16 GB with an 8 GB card, 10 GB free: (10000-4096)*2/3 = 3936 -> 3840.
  CHECK(ChooseCacheMb(0, MemFacts{10000, 16000, 8192, false}).mb == 3840);
  // Plenty of RAM, a 4 GB card: 4096-1536 = 2560.
  auto card = ChooseCacheMb(0, MemFacts{20000, 32000, 4096, false});
  CHECK(card.mb == 2560);
  CHECK(std::string(card.why) == "the graphics card's memory");
  // Little free RAM: never below 256; RAM unknown: 1 GB.
  CHECK(ChooseCacheMb(0, MemFacts{3000, 8000, 0, true}).mb == 256);
  CHECK(ChooseCacheMb(0, MemFacts{}).mb == 1024);
  // A number in the ini is the player's: used as set, also above what auto would pick.
  auto own = ChooseCacheMb(6000, MemFacts{9500, 16000, 0, true});
  CHECK(own.mb == 6000);
  CHECK(!own.automatic);
  CHECK(ChooseCacheMb(1000, MemFacts{}).mb == 1000);
}

TEST_CASE("hires preload: uploads take what the frame before left over") {
  using namespace pstf::hires;
  CHECK(PumpBudgetMs(-1.0, false, false) == 2.0);  // no pacing: as always
  CHECK(PumpBudgetMs(6.0, false, false) == 2.0);
  CHECK(std::abs(PumpBudgetMs(2.0, false, false) - 1.2) < 1e-9);
  CHECK(std::abs(PumpBudgetMs(2.0, true, false) - 0.6) < 1e-9);  // the world ran too
  CHECK(PumpBudgetMs(0.0, true, false) == 0.4);
  CHECK(PumpBudgetMs(0.0, true, true) == 1.0);  // creatures on the map wait for it
  UploadPace p;  // 1 ms per MB until it knows better
  CHECK(p.MaxBytes(2.0, false) == 2u << 20);
  CHECK(p.MaxBytes(0.0, false) == 0);
  CHECK(p.MaxBytes(0.5, true) == SIZE_MAX);
  for (int i = 0; i < 200; ++i) p.Took(1u << 20, 4.0);
  CHECK(p.MaxBytes(2.0, false) < (600u << 10));
  const double was = p.rate();
  p.Took(1000, 50.0);  // too small to tell
  CHECK(p.rate() == was);
}

TEST_CASE("hires preload: the GL renderer's DXGI adapter") {
  using pstf::hires::MatchAdapter;
  const std::vector<std::string> names = {"NVIDIA GeForce GTX 1660 SUPER", "NVIDIA GeForce RTX 4060 Ti", "Microsoft Basic Render Driver"};
  CHECK(MatchAdapter("NVIDIA GeForce RTX 4060 Ti/PCIe/SSE2", names) == 1);
  CHECK(MatchAdapter("NVIDIA GeForce GTX 1660 SUPER/PCIe/SSE2", names) == 0);
  CHECK(MatchAdapter("intel(r) uhd graphics 620", {"Intel(R) UHD Graphics 620 "}) == 0);
  CHECK(MatchAdapter("AMD Radeon(TM) Graphics", names) == -1);
  CHECK(MatchAdapter("", names) == -1);
}

#include "modules/hires/preloader.h"

TEST_CASE("hires preload: a whole .HDS file comes out as its tables and every frame, urgent ones first") {
  // SmallHds's 2x3 frame at x4 with margin 1 unpacks to 400 bytes (BC3 320 + low 80): one stored zlib block.
  std::vector<uint8_t> b = SmallHds();
  b.resize(56);
  std::vector<uint8_t> data(400);
  for (size_t i = 0; i < data.size(); ++i) data[i] = uint8_t(i * 7);
  uint32_t a = 1, s2 = 0;
  for (uint8_t v : data) a = (a + v) % 65521, s2 = (s2 + a) % 65521;
  const uint32_t adler = (s2 << 16) | a;
  const uint8_t head[] = {0x78, 0x01, 1, 0x90, 0x01, 0x6F, 0xFE};
  b.insert(b.end(), head, head + 7);
  b.insert(b.end(), data.begin(), data.end());
  for (int k = 3; k >= 0; --k) b.push_back(uint8_t(adler >> (8 * k)));
  const uint32_t stream = uint32_t(7 + 400 + 4);
  std::memcpy(&b[44], &stream, 4);
  const wchar_t* path = L"pstf_test_preload.hds";
  FILE* f = _wfopen(path, L"wb");
  CHECK(f != nullptr);
  if (!f) return;
  fwrite(b.data(), 1, b.size(), f);
  fclose(f);
  Preloader p;
  CHECK(p.Ask({"DWLKTSTB", path, PreloadSet::kEffect, false}));
  CHECK(!p.Ask({"DWLKTSTB", path, PreloadSet::kEffect, false}));  // once
  CHECK(p.Ask({"DWLKTSTB", path, PreloadSet::kCreature, true}));  // another set: its own
  p.Start(1);
  p.Settle();
  PreloadItem it;
  CHECK(p.Pop(&it) && it.urgent && it.index == -1 && it.file.frames.size() == 1);
  CHECK(p.Pop(&it) && it.urgent && it.index == 0 && it.raw == data);
  CHECK(p.Pop(&it) && !it.urgent && it.index == -1);
  p.DropLowPriority();
  CHECK(!p.Pop(&it));
  const auto st = p.stats();
  CHECK(st.files_asked == 2 && st.files_done == 2 && st.failed == 0 && st.dropped == 0 && st.ready_bytes == 0 && st.busy == 0);
  CHECK(p.Ask({"DSTDTSTB", path, PreloadSet::kEffect, false}));  // queued, never started: a full cache drops it
  Preloader q;
  CHECK(q.Ask({"DSTDTSTB", path, PreloadSet::kEffect, false}));
  q.DropLowPriority();
  CHECK(q.stats().dropped == 1 && q.stats().queued == 0);
  _wremove(path);
}

#include "modules/hires/page_preload.h"

TEST_CASE("hires pages: how many warm pages are held") {
  CHECK(pstf::hires::WarmHoldBytes(0) == 128ull << 20);
  CHECK(pstf::hires::WarmHoldBytes(9600) == 300ull << 20);
  CHECK(pstf::hires::WarmHoldBytes(60000) == 384ull << 20);
}

TEST_CASE("hires: page names of a tileset (TIS v2: first letter + last four)") {
  CHECK(pstf::hires::PagePrefix("AR0208") == "A0208");  // pages A020800.PVRZ ..
  CHECK(pstf::hires::PagePrefix("AR0100") == "A0100");
  CHECK(pstf::hires::PagePrefix("AR02") == "");
  CHECK(pstf::hires::PagePrefix("ARXY08") == "");
}

#include <windows.h>

#include <mutex>
#include <vector>

namespace {
// A zlib stream of one stored deflate block (no compression) with its Adler-32: what the engine hands CUtil::Uncompress.
std::vector<uint8_t> StoredZlib(const std::vector<uint8_t>& raw) {
  std::vector<uint8_t> z = {0x78, 0x01, 0x01};
  const uint16_t len = static_cast<uint16_t>(raw.size()), nlen = static_cast<uint16_t>(~len);
  z.push_back(uint8_t(len)), z.push_back(uint8_t(len >> 8)), z.push_back(uint8_t(nlen)), z.push_back(uint8_t(nlen >> 8));
  z.insert(z.end(), raw.begin(), raw.end());
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) a = (a + c) % 65521, b = (b + a) % 65521;
  const uint32_t ad = (b << 16) | a;
  for (int s = 24; s >= 0; s -= 8) z.push_back(uint8_t(ad >> s));
  return z;
}
}  // namespace

TEST_CASE("hires: pages inflated ahead are handed to the engine once, matched by their own bytes") {
  using pstf::hires::PageKey;
  using pstf::hires::PageReadAhead;
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring dir = std::wstring(tmp) + L"pstf_pages_test\\";
  CreateDirectoryW(dir.c_str(), nullptr);
  std::vector<uint8_t> raw0(3000), raw1(3000);
  for (size_t i = 0; i < raw0.size(); ++i) raw0[i] = uint8_t(i * 7), raw1[i] = uint8_t(i * 7 + (i == 2999));
  const std::vector<uint8_t> z0 = StoredZlib(raw0), z1 = StoredZlib(raw1);
  CHECK(z0.size() == z1.size() && PageKey(z0.data(), z0.size()) != PageKey(z1.data(), z1.size()));
  CHECK(PageKey(z0.data(), 31) == 0);
  auto write = [&](const wchar_t* name, const std::vector<uint8_t>& z, uint32_t size) {
    FILE* f = _wfopen((dir + name).c_str(), L"wb");
    fwrite(&size, 4, 1, f);
    fwrite(z.data(), 1, z.size(), f);
    fclose(f);
  };
  write(L"A020800.PVRZ", z0, 3000);
  write(L"A020801.PVRZ", z1, 3000);
  std::mutex files;
  PageReadAhead& r = *new PageReadAhead;  // never destroyed: its threads are detached, as in the game
  r.Start(dir, &files);
  r.Ask("AR0208");
  for (int i = 0; i < 200 && (r.stats().busy || r.stats().areas == 0); ++i) Sleep(10);
  PageReadAhead::Stats st = r.stats();
  CHECK(st.files == 2 && st.total == 2 && st.decoded == 2 && st.skipped == 0 && st.held == 6000);
  std::vector<uint8_t> out(4000, 0xEE);
  uint32_t got = 0;
  CHECK(!r.Take(z0.data(), static_cast<uint32_t>(z0.size()), out.data(), 2999, &got));  // engine's buffer too small
  CHECK(r.Take(z0.data(), static_cast<uint32_t>(z0.size()), out.data(), 4000, &got));
  CHECK(got == 3000 && std::memcmp(out.data(), raw0.data(), 3000) == 0 && out[3000] == 0xEE);
  CHECK(!r.Take(z0.data(), static_cast<uint32_t>(z0.size()), out.data(), 4000, &got));  // let go once taken
  std::vector<uint8_t> other = z1;
  other[other.size() / 2] ^= 1;  // same length, start and checksum, another stream: never handed out
  CHECK(!r.Take(other.data(), static_cast<uint32_t>(other.size()), out.data(), 4000, &got));
  st = r.stats();
  CHECK(st.served == 1 && st.held == 3000 && st.engine_inflates == 0);
  r.Ask("AR0100");  // another area: the held page is let go
  CHECK(r.stats().held == 0);
  CHECK(!r.Take(z1.data(), static_cast<uint32_t>(z1.size()), out.data(), 4000, &got));
  // Back in AR0208: the page the engine took is on the GPU (not decoded again), the other one, never taken, is.
  for (int i = 0; i < 200 && r.stats().busy; ++i) Sleep(10);
  const int areas = r.stats().areas;
  r.Ask("AR0208");
  for (int i = 0; i < 200 && r.stats().areas == areas; ++i) Sleep(10);
  st = r.stats();
  CHECK(st.files == 2 && st.decoded == 1 && st.skipped == 1 && st.held == 3000);
  r.Missed(z1.data(), static_cast<uint32_t>(z1.size()));  // the engine inflated it itself after all: let go
  st = r.stats();
  CHECK(st.held == 0 && st.engine_inflates == 1);
  _wremove((dir + L"A020800.PVRZ").c_str());
  _wremove((dir + L"A020801.PVRZ").c_str());
  RemoveDirectoryW(dir.c_str());
}

TEST_CASE("hires: an engine miss moves the pages after it up; no page after it leaves every job whole") {
  struct Job {
    std::string name;
    bool warm;
    std::vector<uint8_t> file;
  };
  const std::vector<uint8_t> f(20, 7);
  std::deque<Job> q = {{"A020101", false, f}, {"", true, f}, {"A020140", false, f}, {"A020139", false, f}, {"A020230", false, f}};
  auto whole = [&](std::initializer_list<const char*> names) {
    size_t i = 0;
    for (const char* n : names)
      if (i >= q.size() || q[i].name != n || q[i++].file != f) return false;
    return i == q.size();
  };
  CHECK(pstf::hires::MoveLaterPagesUp(q, "A020147") == 0);  // the area's last page: the crash of 2026-12-22
  CHECK(whole({"A020101", "", "A020140", "A020139", "A020230"}));
  CHECK(pstf::hires::MoveLaterPagesUp(q, "A020126") == 2);
  CHECK(whole({"A020139", "A020140", "A020101", "", "A020230"}));
}

TEST_CASE("hires: warm list: this session's game pages first, no area pages, no repeats, capped") {
  using pstf::hires::IsAreaPage;
  using pstf::hires::MergeWarmList;
  CHECK(IsAreaPage("A020800") && IsAreaPage("a040048") && !IsAreaPage("MOS0312") && !IsAreaPage("A0208") &&
        !IsAreaPage("AR02080"));
  const auto m = MergeWarmList({"MOS0431", "A040048", "MOS0312"}, {"MOS0312", "MOS9648", "MOS0001"}, 4);
  CHECK(m.size() == 4 && m[0] == "MOS0431" && m[1] == "MOS0312" && m[2] == "MOS9648" && m[3] == "MOS0001");
  CHECK(MergeWarmList({"MOS1", "MOS2", "MOS3"}, {}, 2).size() == 2);
}

TEST_CASE("hires: warm pages come from the game's override, outlive an area change, are handed out once") {
  using pstf::hires::PageReadAhead;
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  const std::wstring game = std::wstring(tmp) + L"pstf_warm_test";
  CreateDirectoryW(game.c_str(), nullptr);
  CreateDirectoryW((game + L"\\override").c_str(), nullptr);
  std::vector<uint8_t> raw(2000);
  for (size_t i = 0; i < raw.size(); ++i) raw[i] = uint8_t(i * 13);
  const std::vector<uint8_t> z = StoredZlib(raw);
  FILE* f = _wfopen((game + L"\\override\\MOS0312.PVRZ").c_str(), L"wb");
  const uint32_t size = 2000;
  fwrite(&size, 4, 1, f);
  fwrite(z.data(), 1, z.size(), f);
  fclose(f);
  std::mutex files;
  PageReadAhead& r = *new PageReadAhead;  // never destroyed: its threads are detached, as in the game
  r.Start(game + L"\\", &files);
  r.Warm({"MOS0312", "MOS9999"}, game);  // the second one is nowhere: skipped
  for (int i = 0; i < 300 && (r.stats().warm_read < 1 || r.stats().warm_decoded < 1); ++i) Sleep(10);
  PageReadAhead::Stats st = r.stats();
  CHECK(st.warm_listed == 2 && st.warm_read == 1 && st.warm_decoded == 1 && st.warm_held == 2000);
  r.Ask("AR0208");  // a new area keeps warm pages
  CHECK(r.stats().warm_held == 2000);
  std::vector<uint8_t> out(2000);
  uint32_t got = 0;
  CHECK(r.Take(z.data(), static_cast<uint32_t>(z.size()), out.data(), 2000, &got));
  CHECK(got == 2000 && out == raw && r.stats().warm_served == 1 && r.stats().warm_held == 0);
  CHECK(!r.Take(z.data(), static_cast<uint32_t>(z.size()), out.data(), 2000, &got));
  // A picture that shows soon: its pages, also with no room left in the hold.
  std::vector<uint8_t> mos(24 + 3 * 28);
  std::memcpy(mos.data(), "MOS V2  ", 8);
  const uint32_t head[] = {3, 24}, page = 312, other = 12345;
  std::memcpy(mos.data() + 16, head, 8);
  std::memcpy(mos.data() + 24, &page, 4);
  std::memcpy(mos.data() + 24 + 28, &page, 4);
  std::memcpy(mos.data() + 24 + 56, &other, 4);
  CHECK((pstf::hires::MosPages(mos) == std::vector<std::string>{"MOS0312", "MOS12345"}));
  CHECK(pstf::hires::MosPages(std::vector<uint8_t>(mos.begin(), mos.begin() + 60)).size() == 1);  // cut off
  CHECK(pstf::hires::MosPages(raw).empty());
  f = _wfopen((game + L"\\override\\PICTURE.MOS").c_str(), L"wb");
  fwrite(mos.data(), 1, mos.size(), f);
  fclose(f);
  PageReadAhead& p = *new PageReadAhead;
  p.SetWarmHold(0);
  p.Start(game + L"\\", &files);
  p.Warm({}, game);
  p.WarmPicture("PICTURE");
  for (int i = 0; i < 300 && p.stats().warm_decoded < 1; ++i) Sleep(10);
  CHECK(p.stats().warm_decoded == 1 && p.stats().warm_held == 2000);
  _wremove((game + L"\\override\\PICTURE.MOS").c_str());
  // With the game's own inflater nothing is inflated before the engine runs (its heap is not there yet).
  static std::atomic<int> calls{0};
  PageReadAhead& e = *new PageReadAhead;
  e.SetInflater([](uint8_t* dst, uint32_t* n, const uint8_t*, uint32_t) -> int64_t {
    ++calls;
    std::memset(dst, 1, *n);
    return 0;
  });
  e.Start(game + L"\\", &files);
  e.Warm({"MOS0312"}, game);
  for (int i = 0; i < 300 && e.stats().warm_read < 1; ++i) Sleep(10);
  Sleep(50);
  CHECK(e.stats().warm_read == 1 && calls == 0);
  e.EngineReady();
  for (int i = 0; i < 300 && e.stats().warm_decoded < 1; ++i) Sleep(10);
  CHECK(calls == 1 && e.stats().warm_decoded == 1);
  _wremove((game + L"\\override\\MOS0312.PVRZ").c_str());
  RemoveDirectoryW((game + L"\\override").c_str());
  RemoveDirectoryW(game.c_str());
}
