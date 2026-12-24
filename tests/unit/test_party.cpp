// SPDX-License-Identifier: GPL-2.0-or-later
// Big party: the moved-array mapping and the generated site/patch tables (engine/party_layout.h).
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "engine/party_layout.h"
#include "engine/symbols.h"
#include "mini_test.h"

using namespace pstf;
using namespace pstf::sym::party;

TEST_CASE("party: offsets map into the new 9-slot arrays") {
  CHECK(party::MapOffset(0xA1E8) == 0xD140);  // fixed[0]
  CHECK(party::MapOffset(0xA1FC) == 0xD154);  // fixed[5]
  CHECK(party::MapOffset(0xA200) == 0xD164);  // order[0] == end of the new fixed array
  CHECK(party::MapOffset(0xA214) == 0xD178);  // order[5]
  CHECK(party::MapOffset(0xA218) == 0);       // the count stays
  CHECK(party::MapOffset(0xA1E4) == 0);
  CHECK(kNewOrder - kNewFixed == 4 * kMax);
  CHECK(kNewOrder + 4 * kMax <= kNewSize && kNewSize == 0xD190 && kMax == 9);
  CHECK(kNewFixed == kOldSize);  // the arrays live past the old end of CInfGame
}

TEST_CASE("party: generated tables are consistent") {
  uint32_t bad = 0;
  const char* why = party::CheckTables(&bad);
  CHECK(why == nullptr);
  CHECK(std::size(kSites) > 400);  // tools/party_refs.py: 480 instructions, minus the superseded ones
}

TEST_CASE("party: key patches are in the table") {
  std::map<uint32_t, const Patch*> by;
  for (const Patch& p : kPatches) by[p.rva] = &p;
  // operator new(sizeof CInfGame) 0xD140 -> 0xD190 (win 140141255).
  const Patch* alloc = by[0x141255];
  CHECK(alloc && alloc->len == 5 && alloc->new_bytes[1] == 0x90 && alloc->new_bytes[2] == 0xD1);
  // AddCharacterToParty: count >= 6 -> >= 9 (win 1402D0AC2 cmp word [rbx+A218h], 6).
  const Patch* full = by[0x2D0AC2];
  CHECK(full && full->old_bytes[full->len - 1] == 6 && full->new_bytes[full->len - 1] == 9);
  // MAX_CHARACTERS (rdata 14062E211) 6 -> 9.
  const Patch* maxc = by[0x62E211];
  CHECK(maxc && maxc->len == 1 && maxc->old_bytes[0] == 6 && maxc->new_bytes[0] == 9);
  // RemoveCharacterFromParty: order[count-1] uses the order array (D160), not fixed[5] (D154).
  const Patch* rem = by[0x2EB7DB];
  uint32_t disp = 0;
  CHECK(rem && rem->len == 8);
  if (rem) std::memcpy(&disp, rem->new_bytes + 4, 4);
  CHECK(disp == kNewOrder - 4);
  // The superseded instruction is not also retargeted.
  bool site = false;
  for (const Site& s : kSites) site |= s.rva == 0x2EB7DB;
  CHECK(!site);
}

// CScreenInventory keeps a ground-pile cache per portrait: pile i32[6] at +0x6F0, cached flag i32[6] at
// +0x708 (lin FetchGroundPile 3F60B0: this+444+n / this+450+n; win 140331F30). Portraits 6/7 read past it
// (crash in GetUseButtonMode on member 7's inventory). The object grows 0x7D8 -> 0x820 and both arrays move
// to its end, 9 slots each: pile +0x7D8, flag +0x7FC (0x24 apart, the flush loop's [rsi-24h]).
TEST_CASE("party: inventory ground-pile cache has 9 slots") {
  std::map<uint32_t, const Patch*> by;
  for (const Patch& p : kPatches) by[p.rva] = &p;
  auto u32 = [](const uint8_t* b) { uint32_t v; std::memcpy(&v, b, 4); return v; };
  const Patch* alloc = by[0x141025];
  CHECK(alloc && u32(alloc->old_bytes + 1) == 0x7D8 && u32(alloc->new_bytes + 1) == 0x820);
  const Patch* del = by[0x330916];
  CHECK(del && u32(del->new_bytes + 1) == 0x820);
  // FetchGroundPile: flag reads/writes -> +0x7FC, pile -> +0x7D8 (disp32 at byte 3).
  for (uint32_t r : {0x331FACu, 0x332065u}) CHECK(by[r] && u32(by[r]->new_bytes + 3) == 0x7FC);
  for (uint32_t r : {0x331FECu, 0x33205Au, 0x332070u}) CHECK(by[r] && u32(by[r]->new_bytes + 3) == 0x7D8);
  // CancelEngine's flush: start at the new flags, 9 iterations, pile = flag - 0x24.
  CHECK(by[0x331052] && u32(by[0x331052]->new_bytes + 3) == 0x7FC);
  CHECK(by[0x331059] && by[0x331059]->new_bytes[2] == 9);
  CHECK(by[0x331069] && by[0x331069]->new_bytes[2] == 0xDC);
  CHECK(by[0x331089] && by[0x331089]->new_bytes[2] == 0xDC);
  // EngineActivated / ResetGroundPile clear all 9 flags (from +0x7FC to +0x81F).
  for (uint32_t r : {0x331DECu, 0x336950u}) {
    const Patch* p = by[r];
    CHECK(p != nullptr);
    if (!p) continue;
    int stores = 0;  // two 16-byte movups and a dword: 36 bytes
    for (size_t i = 0; i + 1 < p->len; ++i) stores += p->new_bytes[i] == 0x0F && p->new_bytes[i + 1] == 0x11;
    CHECK(stores == 2);
    bool from = false;
    for (size_t i = 0; i + 4 <= p->len; ++i) from |= u32(p->new_bytes + i) == 0x7FC;
    CHECK(from);
  }
}

// CScreenMap keeps one area-map marker per party member: 12-byte entries (pos qword, id) at +0x918, i32
// count +0x960, dirty mask +0x964 (lin SetMap 4012C0 / RenderAreaMap 400DF0 / TimerAsynchronousUpdate
// 401DE0; win 14033C6E0 / 14033C260 / 14033CAE0). The engine addresses entry i as (i + 0xC2) * 12, so
// the new 9-entry array sits at 12 * 0xCB = +0x984 and the object grows 0x980 -> 0x9F0.
TEST_CASE("party: area map has 9 party markers") {
  std::map<uint32_t, const Patch*> by;
  for (const Patch& p : kPatches) by[p.rva] = &p;
  auto u32 = [](const uint8_t* b) { uint32_t v; std::memcpy(&v, b, 4); return v; };
  CHECK(12u * 0xCB == 0x984u && 0x984u + 9 * 12 <= 0x9F0u);
  CHECK(by[0x14108E] && u32(by[0x14108E]->old_bytes + 1) == 0x980 && u32(by[0x14108E]->new_bytes + 1) == 0x9F0);
  CHECK(by[0x33AB52] && u32(by[0x33AB52]->new_bytes + 1) == 0x9F0);
  for (uint32_t r : {0x33C960u, 0x33CCADu}) CHECK(by[r] && by[r]->old_bytes[2] == 0xC2 && by[r]->new_bytes[2] == 0xCB);
  CHECK(by[0x33C5B0] && by[0x33C5B0]->new_bytes[3] == 0xCB);
  for (uint32_t r : {0x33C97Du, 0x33C59Cu}) CHECK(by[r] && u32(by[r]->new_bytes + 3) == 0x984 + 8);
  CHECK(by[0x33C992] && by[0x33C992]->new_bytes[3] == 9);
  // tick % 6 -> tick % 9 in r8d, same length: rcx (CInfGame) is read right after.
  const Patch* mod = by[0x33CC45];
  CHECK(mod && mod->len == 21 && mod->new_bytes[4] == 0x41 && mod->new_bytes[5] == 0xB8 && mod->new_bytes[6] == 9);
}

TEST_CASE("party: ApplyAll is all-or-nothing") {
  // Memory with every site and patch at its on-disk bytes, except one: nothing is written.
  std::map<uint32_t, std::vector<uint8_t>> mem;
  for (const Site& s : kSites) mem[s.rva].assign(s.bytes, s.bytes + s.len);
  for (const Patch& p : kPatches)
    if (p.why) mem[p.rva].assign(p.old_bytes, p.old_bytes + p.len);
  mem[kSites[3].rva][0] ^= 0xFF;
  int writes = 0;
  auto check = [&](uint32_t rva, const uint8_t* b, size_t n) {
    auto& m = mem[rva];
    return m.size() == n && std::memcmp(m.data(), b, n) == 0;
  };
  auto write = [&](uint32_t, const uint8_t*, size_t) { ++writes; };
  uint32_t bad = 0;
  CHECK(party::ApplyAll(check, write, &bad) == -1);
  CHECK(writes == 0);
  CHECK(bad == kSites[3].rva);
  mem[kSites[3].rva][0] ^= 0xFF;
  const int n = party::ApplyAll(check, write, &bad);
  CHECK(n == writes);
  CHECK(n > 400);
}

TEST_CASE("party: formation points 7 and 8 extend the engine's 7 points") {
  // 7 rotated points as CAIGroup::GetOffsets leaves them (x1000 grid units), room for 9.
  int32_t pts[18] = {0, 0, 1000, 2000, -1000, 2000, 2000, 4000, -2000, 4000, 3000, 6000, -3000, 6000, 77, 77};
  party::ExtendFormation(pts, 7);
  CHECK(pts[14] == -3000 + (-3000 + 2000));  // 6 + (6 - 4), same side
  CHECK(pts[15] == 6000 + (6000 - 4000));
  CHECK(pts[16] == 3000 + (3000 - 2000) && pts[17] == 6000 + (6000 - 4000));  // 5 + (5 - 3), the other side
  CHECK(pts[12] == -3000);  // the engine's points stay
  int32_t one[18] = {5, 7};
  party::ExtendFormation(one, 1);
  CHECK(one[2] == 5 && one[3] == 7);  // a lone point: the next ones stack on it (open square search)
  CHECK(one[14] == 5 && one[15] == 7);
  // the size patch: operator new(8 * n) -> 16 * n in GetOffsets (win 14012577F)
  bool found = false;
  for (const Patch& p : kPatches)
    if (p.rva == 0x12577F) found = p.len == 5 && p.old_bytes[1] == 0x08 && p.new_bytes[1] == 0x10;
  CHECK(found);
}

TEST_CASE("party: manifest bytes after the layout (other modules' checks)") {
  // tbc selection lock: OnPortraitLClick.select (win 1402EA411) holds mov edx,[rbx+rbp*4+0A200h],
  // a retargeted site: after the layout it reads +0xD164, the rest of the symbol is unchanged.
  uint8_t b[sizeof pstf::sym::kPortraitSelectBytes];
  std::memcpy(b, pstf::sym::kPortraitSelectBytes, sizeof b);
  party::RewriteBytes(pstf::sym::kRvaPortraitSelect, b, sizeof b);
  const uint8_t want[] = {0xE8, 0xAA, 0x19, 0x01, 0x00, 0x8B, 0x94, 0xAB, 0x64, 0xD1, 0x00, 0x00,
                          0x41, 0xB0, 0x01, 0x48, 0x8B, 0xCB, 0xE8, 0x08, 0x7E, 0x00, 0x00};
  CHECK(std::memcmp(b, want, sizeof b) == 0);
  // a window starting inside the site: only the overlapping bytes change
  uint8_t tail[3] = {0xA2, 0x00, 0x00};
  party::RewriteBytes(pstf::sym::kRvaPortraitSelect + 9, tail, 3);
  CHECK(tail[0] == 0xD1 && tail[1] == 0x00 && tail[2] == 0x00);
  // a patch: GetOffsets' allocation size
  uint8_t mov[5] = {0xB8, 0x08, 0x00, 0x00, 0x00};
  party::RewriteBytes(0x12577F, mov, 5);
  CHECK(mov[1] == 0x10);
}

TEST_CASE("party: 9-point formations (formation8)") {
  // Our points, exact (party_layout.h); 0..6 are the engine's tables (win 14071E080.., checked
  // against live memory at install and in party8_formation.lua).
  const int32_t want[party::kFormations][2][2] = {
      {{0, 25}, {0, 30}}, {{0, 25}, {0, 30}}, {{-4, 10}, {0, 12}}, {{4, 8}, {0, 12}},   {{4, 8}, {-4, 8}},   {{0, 6}, {0, 10}},
      {{4, 12}, {0, 16}}, {{16, 0}, {-16, 0}}, {{7, 12}, {-4, 16}}, {{4, 12}, {-4, 12}}, {{4, 14}, {0, 16}}, {{0, 28}, {0, 32}}};
  auto dist = [](int f, int a, int b) {
    const auto& p = party::kFormationPts[f];
    return std::max(std::abs(p[a][0] - p[b][0]), std::abs(p[a][1] - p[b][1]));
  };
  auto nearest = [&](int f, int i, int n) {
    int d = 1 << 30;
    for (int j = 0; j < n; ++j)
      if (j != i) d = std::min(d, dist(f, i, j));
    return d;
  };
  for (int f = 0; f < party::kFormations; ++f) {
    int widest = 0;
    for (int i = 0; i < 7; ++i) widest = std::max(widest, nearest(f, i, 7));
    for (int k = 7; k < 9; ++k) {
      int32_t x = 0, y = 0;
      party::ExtraPoint(f, k, &x, &y);
      CHECK(x == 1000 * want[f][k - 7][0] && y == 1000 * want[f][k - 7][1]);
      // A place of its own: at least 2 grid squares (Chebyshev) from each other point, and no farther
      // from its nearest neighbour than the widest nearest-neighbour gap of the engine's 7 (the shape
      // stays as tight as the engine's).
      CHECK(nearest(f, k, 9) >= 2 && nearest(f, k, 9) <= widest);
    }
  }
  // Facings: the table value + 16 * angle / 360, mod 16 (GetFacings' own rule).
  CHECK(party::ExtraFacing(1, 7, 0) == 8);
  CHECK(party::ExtraFacing(1, 7, 90) == 12);   // 8 + 4
  CHECK(party::ExtraFacing(1, 8, 270) == 4);   // (8 + 12) % 16
  CHECK(party::ExtraFacing(5, 8, 0) == 0);     // protect: ours behind faces back
  CHECK(party::ExtraFacing(5, 7, 180) == 8);
  CHECK(party::ExtraFacing(0, 8, 45) == 2);    // follow: the engine's default 0 + 2
  CHECK(party::HasFormation8(0) && party::HasFormation8(11) && !party::HasFormation8(12) &&
        !party::HasFormation8(-1));
  // Table VAs: distinct, 56 bytes apart (7 points x 8) / 16 bytes apart (facings), follow = T.
  CHECK(party::kFormationPtsVa[0] == party::kFormationPtsVa[1] && party::kFormationFaceVa[0] == 0);
  for (int f = 1; f < party::kFormations; ++f) {
    CHECK((party::kFormationPtsVa[f] - 0x14071E080) % 56 == 0);
    CHECK((party::kFormationFaceVa[f] - 0x14061EFE0) % 16 == 0);
  }
}
