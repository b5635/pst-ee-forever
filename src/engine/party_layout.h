// SPDX-License-Identifier: GPL-2.0-or-later
// Big party: the CInfGame party arrays' new layout and the checks of the generated site table
// (src/engine/party_sites.h). Pure: shared by the DLL (in memory), pstf_verify (on-disk exe) and the
// unit tests.
//
// Engine layout (lin CInfGame::AddCharacterToParty 375A70 / win 1402D0A70): +0xA1E8 i32[6] fixed-order
// (portrait) slots, +0xA200 i32[6] party order, +0xA218 i16 count. CInfGame is allocated with
// operator new(0xD140) (CBaldurChitin::Init win 140141255); we allocate 0xD190 and keep both arrays,
// 9 entries each, at +0xD140 and +0xD164. The count stays at +0xA218.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#ifdef PSTF_LINUX_GAME
#include "engine/party_sites_linux.h"  // the native Linux Torment: same layout, other code
#else
#include "engine/party_sites.h"
#endif

namespace pstf::party {

using namespace pstf::sym::party;

// New offset of a field that addressed the old arrays (displacement or immediate), 0 if not one.
constexpr uint32_t MapOffset(uint32_t old_off) {
  if (old_off >= kOldFixed && old_off < kOldOrder) return kNewFixed + (old_off - kOldFixed);
  if (old_off >= kOldOrder && old_off < kCount) return kNewOrder + (old_off - kOldOrder);
  return 0;
}

// The bytes a site has after retargeting.
inline void SiteNewBytes(const Site& s, uint8_t out[15]) {
  std::memcpy(out, s.bytes, s.len);
  std::memcpy(out + s.field, &s.new_val, 4);
}

// Consistency of the generated tables: every site's field holds its old value, the new value is
// MapOffset(old) (sites a patch covers are dropped by the generator), sites and
// patches never overlap, patch lengths fit. Returns nullptr when fine, else what is wrong.
inline const char* CheckTables(uint32_t* bad_rva = nullptr) {
  auto fail = [&](uint32_t rva, const char* why) {
    if (bad_rva) *bad_rva = rva;
    return why;
  };
  for (const Site& s : kSites) {
    if (s.len == 0 || s.len > 15 || s.field + 4u > s.len) return fail(s.rva, "site field outside the instruction");
    uint32_t v;
    std::memcpy(&v, s.bytes + s.field, 4);
    if (v != s.old_val) return fail(s.rva, "site field != old value");
    if (MapOffset(s.old_val) != s.new_val) return fail(s.rva, "site new value != MapOffset(old)");
  }
  for (const Patch& p : kPatches) {
    if (!p.why) continue;  // empty-table placeholder
    if (p.len == 0 || p.len > sizeof p.old_bytes) return fail(p.rva, "patch length");
    if (std::memcmp(p.old_bytes, p.new_bytes, p.len) == 0) return fail(p.rva, "patch changes nothing");
    for (const Site& s : kSites)
      if (p.rva < s.rva + s.len && s.rva < p.rva + p.len) return fail(p.rva, "patch overlaps a site");
  }
  return nullptr;
}

// Applies every site and patch through `check(rva, expected, n)` then `write(rva, bytes, n)`.
// All-or-nothing: the first pass only checks. Returns the number of writes, or -1 (bad_rva set).
template <class Check, class Write>
int ApplyAll(Check check, Write write, uint32_t* bad_rva = nullptr) {
  for (const Site& s : kSites)
    if (!check(s.rva, s.bytes, s.len)) {
      if (bad_rva) *bad_rva = s.rva;
      return -1;
    }
  for (const Patch& p : kPatches)
    if (p.why && !check(p.rva, p.old_bytes, p.len)) {
      if (bad_rva) *bad_rva = p.rva;
      return -1;
    }
  int n = 0;
  for (const Site& s : kSites) {
    uint8_t b[15];
    SiteNewBytes(s, b);
    write(s.rva, b, s.len);
    ++n;
  }
  for (const Patch& p : kPatches)
    if (p.why) {
      write(p.rva, p.new_bytes, p.len);
      ++n;
    }
  return n;
}

// The bytes at [rva, rva+n) after the sites and patches (in place; `buf` holds the on-disk bytes).
// Lets other modules' manifest checks accept instructions the party layout retargeted.
inline void RewriteBytes(uint32_t rva, uint8_t* buf, size_t n) {
  for (const Site& s : kSites) {
    if (s.rva >= rva + n || rva >= s.rva + s.len) continue;
    uint8_t nb[15];
    SiteNewBytes(s, nb);
    for (uint32_t i = 0; i < s.len; ++i)
      if (s.rva + i >= rva && s.rva + i < rva + n) buf[s.rva + i - rva] = nb[i];
  }
  for (const Patch& p : kPatches) {
    if (!p.why || p.rva >= rva + n || rva >= p.rva + p.len) continue;
    for (uint32_t i = 0; i < p.len; ++i)
      if (p.rva + i >= rva && p.rva + i < rva + n) buf[p.rva + i - rva] = p.new_bytes[i];
  }
}

// CAIGroup::GetOffsets(group, formation, angle, party=1) (lin 5D92D0 / win 140125720) returns
// max(selected, 7) formation points (x, y pairs, already rotated), but area moves read point[slot] for
// every party/portrait slot. With fewer selected, points 7 and 8 extend the formation past points 6 and 5 on
// their side (6 + (6 - 4), 5 + (5 - 3): the tables alternate left/right); the engine then finds the nearest open
// square for it as for the others.
// `pts` holds room for 9 points; `have` = points the engine filled.
inline void ExtendFormation(int32_t* pts, int have) {
  for (int i = have; i < kMax; ++i) {
    const int last = i == 8 ? 5 : i - 1;
    for (int c = 0; c < 2; ++c)
      pts[2 * i + c] = i >= 3 ? 2 * pts[2 * last + c] - pts[2 * (last - 2) + c] : (i >= 1 ? pts[c] : 0);
  }
}

// 9-point formations ([party] formation8). The engine's tables have 7 points per formation; for a
// member past the 7th GetOffsets (lin 5D92D0 L401, win 140125720 `v25 < 7`) keeps where it stands
// now relative to the leader and GetFacings (lin 5D9B70, win 140125340 `v7 >= 7`) keeps its own
// facing: with 8 or 9 selected they walk to wherever they happened to be and face anywhere.
// kFormationPts[f][0..6] = the engine's tables (win .data, grid squares, unrotated; +y = behind the
// leader), [7] and [8] = ours, placed to finish the shape. kFormationFace[f][0..6] = the engine's facings
// (win .rdata, 16ths, 8 = the move direction), [7] and [8] = ours. Formation 0 (follow) = T points with no
// facing table (the engine's default case: 0); 12 (none) keeps everyone's own place (not ours).
inline constexpr int kFormations = 12, kTablePoints = 7;
inline constexpr int32_t kFormationPts[kFormations][kMax][2] = {
    {{0, 0}, {5, 0}, {-5, 0}, {0, 5}, {0, 10}, {0, 15}, {0, 20}, {0, 25}, {0, 30}},   // 0 follow (T, 14071E0B8)
    {{0, 0}, {5, 0}, {-5, 0}, {0, 5}, {0, 10}, {0, 15}, {0, 20}, {0, 25}, {0, 30}},   // 1 T (14071E0B8)
    {{0, 0}, {4, 2}, {-4, 2}, {4, 6}, {-4, 6}, {0, 8}, {4, 10}, {-4, 10}, {0, 12}},   // 2 gather (14071E080)
    {{0, 0}, {4, 0}, {-4, 0}, {8, 0}, {0, 4}, {4, 4}, {0, 8}, {4, 8}, {0, 12}},       // 3 4 and 2 (14071E1D0)
    {{0, 0}, {4, 0}, {-4, 0}, {0, 4}, {4, 4}, {-4, 4}, {0, 8}, {4, 8}, {-4, 8}},      // 4 3 by 2 (14071E128)
    {{0, 0}, {0, -4}, {4, -1}, {-4, -1}, {2, 4}, {-2, 4}, {0, 2}, {0, 6}, {0, 10}},   // 5 protect (14071E198)
    {{0, 0}, {4, 0}, {0, 4}, {4, 4}, {0, 8}, {4, 8}, {0, 12}, {4, 12}, {0, 16}},      // 6 2 by 3 (14071E160)
    {{0, 0}, {4, 0}, {-4, 0}, {8, 0}, {-8, 0}, {12, 0}, {-12, 0}, {16, 0}, {-16, 0}}, // 7 rank (14071E0F0)
    {{0, 0}, {4, 0}, {-1, 4}, {5, 4}, {-2, 8}, {6, 8}, {-3, 12}, {7, 12}, {-4, 16}},  // 8 V (14071E208)
    {{0, 0}, {2, 4}, {-2, 4}, {-4, 8}, {0, 8}, {4, 8}, {0, 12}, {4, 12}, {-4, 12}},   // 9 wedge (14071E240)
    {{0, 0}, {4, 2}, {0, 4}, {4, 6}, {0, 8}, {4, 10}, {0, 12}, {4, 14}, {0, 16}},     // 10 S (14071E2B0)
    {{0, 0}, {0, 4}, {0, 8}, {0, 12}, {0, 16}, {0, 20}, {0, 24}, {0, 28}, {0, 32}},   // 11 line (14071E278)
};
inline constexpr int16_t kFormationFace[kFormations][kMax] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0},         // 0 follow (default case)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 1 T (14061EFF0)
    {8, 10, 6, 14, 2, 0, 8, 8, 8},       // 2 gather (14061EFE0)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 3 4 and 2 (14061F040)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 4 3 by 2 (14061F010)
    {8, 8, 6, 10, 2, 14, 8, 0, 0},       // 5 protect (14061F030): the ring faces out, ours behind faces back
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 6 2 by 3 (14061F020)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 7 rank (14061F000)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 8 V (14061F050)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 9 wedge (14061F060)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 10 S (14061F080)
    {8, 8, 8, 8, 8, 8, 8, 8, 8},         // 11 line (14061F070)
};
// Where the engine keeps them, from the image base, per formation (points 8 bytes x 7, facings int16 x 7), for the live check.
#ifdef PSTF_LINUX_GAME
inline constexpr bool kFormationsFilledLate = true;  // by static constructors, after our install
// CAIGroup::FORMATION_*_OFFSETS and FORMATION_*_FACE
inline constexpr uint32_t kFormationPtsRva[kFormations] = {
    0xF18A60, 0xF18A60, 0xF18AA0, 0xF18920, 0xF189E0, 0xF18960, 0xF189A0, 0xF18A20, 0xF188E0, 0xF188A0, 0xF18820, 0xF18860};
inline constexpr uint32_t kFormationFaceRva[kFormations] = {
    0, 0xC07330, 0xC07340, 0xC072E0, 0xC07310, 0xC072F0, 0xC07300, 0xC07320, 0xC072D0, 0xC072C0, 0xC072A0, 0xC072B0};
#else
inline constexpr bool kFormationsFilledLate = false;
inline constexpr uint32_t kFormationPtsRva[kFormations] = {
    0x71E0B8, 0x71E0B8, 0x71E080, 0x71E1D0, 0x71E128, 0x71E198, 0x71E160, 0x71E0F0, 0x71E208, 0x71E240, 0x71E2B0, 0x71E278};
inline constexpr uint32_t kFormationFaceRva[kFormations] = {
    0, 0x61EFF0, 0x61EFE0, 0x61F040, 0x61F010, 0x61F030, 0x61F020, 0x61F000, 0x61F050, 0x61F060, 0x61F080, 0x61F070};
#endif

inline bool HasFormation8(int formation) { return formation >= 0 && formation < kFormations; }

// Point i (7 or 8), unrotated, x1000 as GetOffsets scales them before RotateOffsets.
inline void ExtraPoint(int formation, int i, int32_t* x, int32_t* y) {
  *x = 1000 * kFormationPts[formation][i][0];
  *y = 1000 * kFormationPts[formation][i][1];
}

// Facing i (7 or 8) as GetFacings computes the others: (int16)(table + 16 * angle / 360) % 16.
inline int16_t ExtraFacing(int formation, int i, int16_t angle) {
  const int16_t v = static_cast<int16_t>(kFormationFace[formation][i] + 16 * angle / 360);
  return static_cast<int16_t>(v % 16);
}

}  // namespace pstf::party
