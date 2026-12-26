// SPDX-License-Identifier: GPL-2.0-or-later
// Big party (up to nine): engine adapter. See engine/party_layout.h for the layout and evidence.
#include "engine/party.h"

#include <cstdio>
#include <cstring>
#include <iterator>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/patch.h"
#include "core/patch_math.h"
#include "engine/net_link.h"
#include "engine/party_layout.h"
#include "engine/party_net.h"
#include "engine/sprite_ptr.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "modules/party/party_rules.h"

namespace pstf::engine {
namespace {

// --- Player series in dialogue actions + save guard -------------------------------------------------

using ParseFn = uint64_t(__fastcall*)(void*, uint64_t*);
using MarshalFn = uint64_t(__fastcall*)(uint8_t*, void*, void*, uint64_t);
ParseFn g_parse = nullptr;
MarshalFn g_marshal = nullptr;
bool g_series = true;
int g_series_texts = 0, g_series_lines = 0, g_guard_fixes = 0;

uint8_t* GamePtr() {
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  return chitin ? *reinterpret_cast<uint8_t* const*>(chitin + sym::kOffChitinGame) : nullptr;
}

// CAIScriptFile::ParseResponseString(file, CString* text) called by CGameDialogReply::Pick with a copy of the
// reply's action text: a FullHeal(Player1)..FullHeal(Player6) series gets members 7 to 9 (portrait slots
// 6 to 8, as Player6 = slot 5) by script name before the engine parses it.
uint64_t __fastcall PickParse(void* file, uint64_t* text) {
  uint8_t* game = GamePtr();
  const char* t = text ? *reinterpret_cast<const char* const*>(text) : nullptr;
  if (g_series && game && t && *t) {
    std::vector<std::string> extra;
    std::string who;
    for (int slot = 6; slot < sym::party::kMax; ++slot) {
      const int32_t id = *reinterpret_cast<const int32_t*>(game + sym::party::kNewFixed + 4 * slot);
      extra.push_back(id == -1 ? std::string() : ScriptName(id));
      if (id != -1) who += (who.empty() ? "" : ", ") + (extra.back().empty() ? std::string("(no script name)") : extra.back());
    }
    int added = 0;
    const std::string in(t);
    const std::string out = party::ExtendPlayerSeries(in, extra, &added);
    if (added) {
      reinterpret_cast<void(__fastcall*)(void*, const char*)>(Va(sym::kRvaCStringAssign))(text, out.c_str());
      ++g_series_texts;
      g_series_lines += added;
      const size_t p = party::detail::FindPlayer(in, 6);
      const size_t a = in.rfind('\n', p) == std::string::npos ? 0 : in.rfind('\n', p) + 1;
      const size_t e = in.find_first_of("\r\n", p);
      Log("party: dialogue action %s also runs for members 7-9 (%s): %d lines added",
          in.substr(a, (e == std::string::npos ? in.size() : e) - a).c_str(), who.c_str(), added);
    }
  }
  return g_parse(file, text);
}

// CInfGame::Marshal(this, uchar** data, int* size, uchar): the save guard first.
uint64_t __fastcall GameMarshal(uint8_t* game, void* data, void* size, uint64_t flag) {
  if (game) {
    auto* fixed = reinterpret_cast<int32_t*>(game + sym::party::kNewFixed);
    auto* order = reinterpret_cast<int32_t*>(game + sym::party::kNewOrder);
    auto* count = reinterpret_cast<int16_t*>(game + sym::party::kCount);
    int32_t f[sym::party::kMax], o[sym::party::kMax];
    for (int i = 0; i < sym::party::kMax; ++i) f[i] = fixed[i], o[i] = order[i];
    int16_t c = *count;
    if (party::SanitizeParty(f, o, &c, sym::party::kMax)) {
      char b[256];
      int n = std::snprintf(b, sizeof b, "count %d -> %d, order", *count, c);
      for (int i = 0; i < sym::party::kMax && n < 200; ++i) n += std::snprintf(b + n, sizeof b - n, " %d", order[i]);
      n += std::snprintf(b + n, sizeof b - n, " ->");
      for (int i = 0; i < sym::party::kMax && n < 240; ++i) n += std::snprintf(b + n, sizeof b - n, " %d", o[i]);
      Log("party: save guard: the join order disagreed with the portrait slots, fixed before saving (%s)", b);
      for (int i = 0; i < sym::party::kMax; ++i) fixed[i] = f[i], order[i] = o[i];
      *count = c;
      ++g_guard_fixes;
    }
  }
  return g_marshal(game, data, size, flag);
}

PartyLayout g_layout{sym::party::kOldFixed, sym::party::kOldOrder, sym::party::kCount, 6, 6};

const sym::Symbol* Find(uint32_t rva) {
  for (const auto& s : sym::kAll)
    if (s.rva == rva) return &s;
  return nullptr;
}

void ClearNewSlots(uint8_t* game, int from) {
  for (int i = from; i < sym::party::kMax; ++i) {
    *reinterpret_cast<int32_t*>(game + sym::party::kNewFixed + 4 * i) = -1;
    *reinterpret_cast<int32_t*>(game + sym::party::kNewOrder + 4 * i) = -1;
  }
}

// CInfGame::CInfGame(this) -> this. The ctor fills the old arrays (win 1402CF4F9 loop) and, through the
// retargeted lea, part of the new ones; every new slot starts at -1 here.
using CtorFn = uint8_t*(__fastcall*)(uint8_t*);
CtorFn g_ctor = nullptr;
uint8_t* __fastcall GameCtor(uint8_t* self) {
  uint8_t* r = g_ctor(self);
  if (self) ClearNewSlots(self, 0), ClearNewSettings(self);
  return r;
}

// CInfGame::DestroyGame(this, uchar, uchar): its stores clear a few slots only (Windows: fixed 0..5; Linux: some of both arrays).
using DestroyFn = uint64_t(__fastcall*)(uint8_t*, uint64_t, uint64_t);
DestroyFn g_destroy = nullptr;
uint64_t __fastcall DestroyGame(uint8_t* self, uint64_t a, uint64_t b) {
  const uint64_t r = g_destroy(self, a, b);
  if (self) ClearNewSlots(self, sym::party::kClearedByDestroy);
  return r;
}

// CMultiplayerSettings::GetCharacterControlledByPlayer(this, slot): outside a session one player controls everyone,
// slots 6..8 = slot 0.
using CtrlFn = int64_t(__fastcall*)(uint8_t*, int32_t);
CtrlFn g_ctrl = nullptr;
int64_t __fastcall GetControlled(uint8_t* self, int32_t slot) { return g_ctrl(self, slot >= 6 && !NetConnected() ? 0 : slot); }

#ifdef PSTF_LINUX_GAME
// CInfGame::Marshal (lin 365550) with its two loops over the party, which GCC wrote out six times each, once more with the progress bar.
// tools/party_patches_linux.tsv calls us in their place. The records live here: the engine's own six on its stack stay unused.
struct SavedMember {
  uint32_t word0;
  uint32_t data_at;    // +4: where the member's data starts in the save
  uint32_t data_size;  // +8
  uint8_t rest[0x160 - 12];
  uint8_t* data;  // +0x160, operator new[]
};
static_assert(sizeof(SavedMember) == 0x168);
SavedMember g_saved[sym::party::kMax];

void SaveTick(uint8_t* game, bool progress, int step) {
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaChitin);
  reinterpret_cast<void (*)(uint64_t)>(Va(sym::party::kRvaUpdateMusic))(*reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinMixer));
  if (progress) reinterpret_cast<void (*)(uint8_t*, int)>(Va(sym::party::kRvaSaveProgress))(game, step);
}

// Asks each member for its record. `total` grows by its data; `last` = the last portrait slot in the area on screen. -> how many.
int MarshalAsk(uint8_t* game, uint32_t* total, bool progress, int step, uint16_t* last) {
  std::memset(g_saved, 0, sizeof g_saved);
  *last = 0;
  const auto* fixed = reinterpret_cast<const int32_t*>(game + sym::party::kNewFixed);
  int n = 0;
  for (int slot = 0; slot < sym::party::kMax; ++slot) {
    if (fixed[slot] == -1) continue;
    SaveTick(game, progress, step);
    const uint64_t sprite = LookupSprite(fixed[slot]);
    if (!sprite) continue;
    reinterpret_cast<void (*)(uint64_t, SavedMember*, int)>(Va(sym::party::kRvaSpriteMarshal))(sprite, &g_saved[n], 0);
    *total += g_saved[n++].data_size;
    const uint8_t shown = game[sym::kOffGameVisibleIdx];
    const uint64_t area = *reinterpret_cast<const uint64_t*>(game + sym::kOffGameAreas + 8 * shown);
    if (*reinterpret_cast<const uint64_t*>(sprite + sym::kOffSpriteArea) == area) *last = static_cast<uint16_t>(slot);
  }
  return n;
}

// Writes the records at `records` into the save and each member's data from `at` on. -> where the data ends.
uint32_t MarshalWrite(uint8_t* game, uint8_t** save, uint32_t records, uint32_t at, bool progress, int step) {
  const auto* fixed = reinterpret_cast<const int32_t*>(game + sym::party::kNewFixed);
  int n = 0;
  for (int slot = 0; slot < sym::party::kMax; ++slot) {
    if (fixed[slot] == -1) continue;
    SaveTick(game, progress, step);
    SavedMember& m = g_saved[n];
    if (m.data_size) {
      std::memcpy(*save + at, m.data, m.data_size);
      if (m.data) reinterpret_cast<void (*)(void*)>(Va(sym::party::kRvaDeleteArray))(m.data);
      m.data = nullptr;
      m.data_at = at;
      at += m.data_size;
    }
    std::memcpy(*save + records + 0x160 * n++, &m, 0x160);
  }
  return at;
}

// A patch's bytes with the addresses of our functions in place of the marks.
void WritePartyCode(uint32_t rva, const uint8_t* b, size_t len) {
  const uint64_t ours[] = {0, reinterpret_cast<uint64_t>(&MarshalAsk), reinterpret_cast<uint64_t>(&MarshalWrite)};
  std::vector<uint8_t> code(b, b + len);
  for (size_t i = 0; i + 8 <= len; ++i) {
    uint64_t v;
    std::memcpy(&v, b + i, 8);
    if (v > sym::party::kHookMark && v - sym::party::kHookMark < std::size(ours)) std::memcpy(&code[i], &ours[v - sym::party::kHookMark], 8);
  }
  WriteBytesAt(rva, code.data(), len);
}
#else
// memset(entry5, 0, 0x160) in CInfGame::Marshal: entries 6..8 (0x168 apart) get zeroed with it.
void* __fastcall MarshalMemset(uint8_t* entry5, int value, size_t n) {
  std::memset(entry5, value, n);
  std::memset(entry5 + 0x168, 0, (sym::party::kMax - 6) * 0x168);
  return entry5;
}
void WritePartyCode(uint32_t rva, const uint8_t* b, size_t len) { WriteBytesAt(rva, b, len); }
#endif

// CAIGroup::GetOffsets(this, formation, angle, party): for party moves (party != 0) it allocates
// max(this+0x20 selected count, 7) points; the size patch doubles the buffer. Points 7 and 8 (members
// 8 and 9): with [party] formation8 our table points, rotated by the engine's RotateOffsets with the same angle
// (formations 0..11); else, for a party move with fewer selected, the row goes on (ExtendFormation).
using OffsetsFn = int32_t*(__fastcall*)(uint8_t*, int16_t, int16_t, uint8_t);
using FacingsFn = int16_t*(__fastcall*)(uint8_t*, int16_t, int16_t);
using RotateFn = void(__fastcall*)(int32_t*, int16_t, int16_t);
OffsetsFn g_offsets = nullptr;
void CheckFormationsOnce();
FacingsFn g_facings = nullptr;
RotateFn g_rotate = nullptr;
bool g_formation8 = true;
int g_form8_points = 0, g_form8_faces = 0;  // probe counters (PSTF_Formation)

int32_t* __fastcall GetOffsets(uint8_t* group, int16_t formation, int16_t angle, uint8_t party) {
  CheckFormationsOnce();
  int32_t* pts = g_offsets(group, formation, angle, party);
  if (pts && group) {
    const int32_t selected = *reinterpret_cast<const int32_t*>(group + 0x20);
    const int floor = party ? 7 : 1;
    const int have = selected > floor ? (selected > 255 ? 255 : selected) : floor;  // the engine's v8 (u8)
    if (g_formation8 && g_rotate && party::HasFormation8(formation)) {
      // Room: a party move's buffer is doubled (>= 14 points), a plain move's holds `have`.
      for (int i = party::kTablePoints; i < sym::party::kMax && (party || i < have); ++i) {
        party::ExtraPoint(formation, i, &pts[2 * i], &pts[2 * i + 1]);
        g_rotate(&pts[2 * i], 1, angle);
        ++g_form8_points;
      }
    } else if (party && have < sym::party::kMax) {
      party::ExtendFormation(pts, have);
    }
  }
  return pts;
}

// CAIGroup::GetFacings(this, formation, angle): int16[selected]; the 8th and 9th get our table facing.
int16_t* __fastcall GetFacings(uint8_t* group, int16_t formation, int16_t angle) {
  CheckFormationsOnce();
  int16_t* f = g_facings(group, formation, angle);
  if (f && group && g_formation8 && g_rotate && party::HasFormation8(formation)) {
    const int32_t selected = *reinterpret_cast<const int32_t*>(group + 0x20);
    for (int i = party::kTablePoints; i < sym::party::kMax && i < selected; ++i) {
      f[i] = party::ExtraFacing(formation, i, angle);
      ++g_form8_faces;
    }
  }
  return f;
}

uint64_t GameOrZero() {
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  return chitin ? *reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinGame) : 0;
}

// The engine's own formation tables equal our copy (party_layout.h); false = formation8 stays off.
bool FormationTablesMatch(int* bad) {
  for (int f = 0; f < party::kFormations; ++f) {
    const auto* p = reinterpret_cast<const int32_t*>(Va(party::kFormationPtsRva[f]));
    for (int i = 0; i < 7; ++i)
      if (p[2 * i] != party::kFormationPts[f][i][0] || p[2 * i + 1] != party::kFormationPts[f][i][1]) {
        *bad = f;
        return false;
      }
    if (!party::kFormationFaceRva[f]) continue;
    const auto* q = reinterpret_cast<const int16_t*>(Va(party::kFormationFaceRva[f]));
    for (int i = 0; i < 7; ++i)
      if (q[i] != party::kFormationFace[f][i]) {
        *bad = 100 + f;
        return false;
      }
  }
  return true;
}

// The Linux game fills its point tables in static constructors, which run after our install: they are compared at the first use.
void CheckFormationsOnce() {
#ifdef PSTF_LINUX_GAME
  static bool done = false;
  if (done || !g_rotate) return;
  done = true;
  int bad = -1;
  if (FormationTablesMatch(&bad)) return;
  Log("party: formation8: engine formation table %d differs from ours; members 8 and 9 keep the engine's rule", bad);
  g_rotate = nullptr;
#endif
}

}  // namespace

const PartyLayout& Party() { return g_layout; }

void SetPartyLimit(int n) {
  n = n < 6 ? 6 : n > g_layout.max ? g_layout.max : n;
  if (g_layout.max <= 6 || n == g_layout.limit) return;
  const uint8_t b = static_cast<uint8_t>(n);
  if (!WriteBytesAt(sym::kRvaPartyFullByte, &b, 1)) return;
  g_layout.limit = n;
  Log("party: the party is full at %d members", n);
}

std::string PartyDump() {
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  const uint64_t game = chitin ? *reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinGame) : 0;
  if (!game) return "";
  const auto* g = reinterpret_cast<const uint8_t*>(game);
  const PartyLayout& L = g_layout;
  char b[64];
  std::snprintf(b, sizeof b, "max=%d count=%d order=", L.limit, *reinterpret_cast<const int16_t*>(g + L.count_off));
  std::string out = b;
  for (int pass = 0; pass < 2; ++pass) {
    const uint32_t off = pass == 0 ? L.order_off : L.fixed_off;
    if (pass) out += " fixed=";
    for (int i = 0; i < L.max; ++i) {
      std::snprintf(b, sizeof b, "%s%d", i ? "," : "", *reinterpret_cast<const int32_t*>(g + off + 4 * i));
      out += b;
    }
  }
  return out;
}

bool OwnNameAvailable() {
  static const bool ok = [] {
    for (uint32_t r : {sym::kRvaOwnName, sym::kRvaLargePortrait, sym::kRvaNameRef, sym::kRvaCStringAssign}) {
      const sym::Symbol* s = Find(r);
      if (!s || !CheckSymbol(*s)) return false;
    }
    return true;
  }();
  return ok;
}

bool SetOwnName(int32_t id, const std::string& name) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  if (!PlausiblePtr(p) || *reinterpret_cast<const int32_t*>(p + sym::kOffSpriteNameRef) != -1) return false;
  reinterpret_cast<void(__fastcall*)(void*, const char*)>(Va(sym::kRvaCStringAssign))(
      reinterpret_cast<void*>(p + sym::kOffSpriteOwnName), name.c_str());
  return true;
}

std::string OwnName(int32_t id) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  if (!PlausiblePtr(p)) return "";
  const char* t = *reinterpret_cast<const char* const*>(p + sym::kOffSpriteOwnName);
  return reinterpret_cast<uint64_t>(t) > 0x10000 ? t : "";  // CString text: behind a 12-byte head, so not 8-aligned
}

std::string LargePortrait(int32_t id) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  std::string s;
  if (!PlausiblePtr(p)) return s;
  const char* c = reinterpret_cast<const char*>(p + sym::kOffSpriteLargePortrait);
  for (int i = 0; i < 8 && c[i]; ++i) s += c[i];
  return s;
}

// The bottom bar's face, looked up again as the sprite's constructor does: else it stays the old one until the sprite is made anew
// (a load, or on a guest's PC the next area), and two PCs show different faces.
bool ReloadFace(uint64_t p, const std::string& large) {
  static const bool ok = [] {
    const sym::Symbol* s = Find(sym::kRvaFindRes);
    return s && CheckSymbol(*s);
  }();
  if (!ok) return false;
  alignas(8) char ref[8] = {};
  std::memcpy(ref, large.data(), (std::min)(large.size(), sizeof ref));
  const uint64_t res = reinterpret_cast<uint64_t(__fastcall*)(const void*, int, bool)>(Va(sym::kRvaFindRes))(ref, 0x3E8, false);
  if (!PlausiblePtr(res)) return false;
  const uint64_t cell = p + sym::kOffSpriteFaceCell;
  *reinterpret_cast<uint64_t*>(cell + sym::kOffCellRes) = res;
  std::memcpy(reinterpret_cast<void*>(cell + sym::kOffCellResRef), ref, sizeof ref);
  *reinterpret_cast<uint16_t*>(cell + sym::kOffCellSeq) = 0;
  *reinterpret_cast<uint16_t*>(cell + sym::kOffCellFrame) = 0;
  *reinterpret_cast<uint64_t*>(cell + sym::kOffCellCurFrame) = 0;  // the next draw looks its frame up again
  return true;
}

std::string BarFace(int32_t id) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  std::string s;
  if (!PlausiblePtr(p)) return s;
  const char* c = reinterpret_cast<const char*>(p + sym::kOffSpriteFaceCell + sym::kOffCellResRef);
  for (int i = 0; i < 8 && c[i]; ++i) s += c[i];
  return s;
}

bool SetPortraits(int32_t id, const std::string& small, const std::string& large) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  if (!PlausiblePtr(p) || small.size() > 8 || large.size() > 8) return false;
  for (const auto& [off, res] : {std::pair<uint32_t, const std::string*>{sym::kOffSpriteSmallPortrait, &small}, {sym::kOffSpriteLargePortrait, &large}}) {
    char* c = reinterpret_cast<char*>(p + off);
    for (size_t i = 0; i < 8; ++i) c[i] = i < res->size() ? (*res)[i] : 0;
  }
  if (!ReloadFace(p, large)) Log("party: %X: the bottom bar's face %s was not found, the old one stays", static_cast<unsigned>(id), large.c_str());
  return true;
}

bool SetGender(int32_t id, uint8_t gender) {
  const uint64_t p = OwnNameAvailable() ? LookupSprite(id) : 0;
  if (!PlausiblePtr(p)) return false;
  *reinterpret_cast<uint8_t*>(p + sym::kOffSpriteSex) = gender;
  *reinterpret_cast<uint8_t*>(p + sym::kOffSpriteGender) = gender;
  return true;
}

namespace {
PaperDollFn g_doll = nullptr;

// In place of the virtual call: the animation's current cell, or one of ours that only holds a BAM name.
uint64_t __fastcall PaperDollCell(uint64_t anim) {
  alignas(8) static uint8_t cell[0x120];
  std::string code;
  for (int32_t id : PartyIds()) {
    const uint64_t p = LookupSprite(id);
    if (PlausiblePtr(p) && *reinterpret_cast<const uint64_t*>(p + sym::kOffSpriteAnim) == anim) code = g_doll(id);
  }
  using CellFn = uint64_t(__fastcall*)(uint64_t);
  const uint64_t own = (*reinterpret_cast<CellFn*>(*reinterpret_cast<const uint64_t*>(anim) + sym::kVtblAnimCurrentCell))(anim);
  if (own && code.empty()) return own;
  char name[8] = {'X', 'X', 'X', 'X'};  // the engine drops the first four letters
  for (size_t i = 0; i < 3 && i < code.size(); ++i) name[4 + i] = code[i];
  std::memcpy(cell + sym::kOffCellResRef, name, sizeof name);
  return reinterpret_cast<uint64_t>(cell);
}
}  // namespace

bool InstallPaperDolls(PaperDollFn pick) {
  const sym::Symbol* s = Find(sym::kRvaPaperDollCell);
  if (!s || !CheckSymbol(*s)) return false;
#ifdef PSTF_LINUX_GAME
  // mov rax,[rax+2E8h]; cmp rax,rdx; jne OTHER: the compiler put the PST characters' getter in line. OTHER does `call rax`
  // with the animation in rdi, so we load our function and always go there.
  uint8_t to_other[16] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xE9, 0, 0, 0, 0, 0x90};
  const uint64_t ours = reinterpret_cast<uint64_t>(&PaperDollCell);
  int32_t jne = 0;
  std::memcpy(to_other + 2, &ours, 8);
  std::memcpy(&jne, Va(sym::kRvaPaperDollCell) + 12, 4);
  ++jne;  // from the end of the 16-byte jne to the end of a jump one byte before it
  std::memcpy(to_other + 11, &jne, 4);
  g_doll = pick;
  return PatchCode(*s, to_other, sizeof to_other);
#endif
  uint8_t* stub = AllocCode(12);  // mov rax, PaperDollCell; jmp rax
  if (!stub) return false;
  uint8_t code[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
  const uint64_t fn = reinterpret_cast<uint64_t>(&PaperDollCell);
  std::memcpy(code + 2, &fn, 8);
  std::memcpy(stub, code, sizeof code);
  const int64_t rel = reinterpret_cast<int64_t>(stub) - reinterpret_cast<int64_t>(Va(sym::kRvaPaperDollCell) + 5);
  if (rel < INT32_MIN || rel > INT32_MAX) return false;
  uint8_t insn[6] = {0xE8, 0, 0, 0, 0, 0x90};
  const int32_t r32 = static_cast<int32_t>(rel);
  std::memcpy(insn + 1, &r32, 4);
  g_doll = pick;
  return PatchCode(*s, insn, sizeof insn);
}

std::string PartyNames() {
  std::string out;
  for (int32_t id : PartyIds()) {
    const uint64_t p = LookupSprite(id);
    if (!out.empty()) out += ",";
    if (!p) {
      out += "?";
      continue;
    }
    const char* c = reinterpret_cast<const char*>(p + sym::kOffObjScriptName);  // char[32], inline
    for (int i = 0; i < 32 && c[i]; ++i) out += c[i];
  }
  return out;
}

std::string ScriptName(int32_t id) {
  std::string out;
  const uint64_t p = LookupSprite(id);
  if (!p) return out;
  const char* c = reinterpret_cast<const char*>(p + sym::kOffObjScriptName);
  for (int i = 0; i < 32 && c[i]; ++i) out += c[i];
  return out;
}

int EvalTrigger(int32_t who, uint16_t id, int32_t param1, const char* object_name, const char* string1) {
  static const bool ok = [] {
    for (uint32_t r : {sym::kRvaTriggerCtor, sym::kRvaEvalTrigger, sym::kRvaCStringAssign}) {
      const sym::Symbol* s = Find(r);
      if (!s || !CheckSymbol(*s)) return false;
    }
    return true;
  }();
  const uint64_t sprite = ok ? LookupSprite(who) : 0;
  if (!sprite) return -1;
  // The engine's CAITrigger is 0x40 bytes; the buffer is larger and 16-aligned. Its strings are
  // engine-allocated and leak with the buffer (probe only, a few bytes per call).
  alignas(16) static uint8_t trig[0x100];
  std::memset(trig, 0, sizeof trig);
  reinterpret_cast<void(__fastcall*)(void*, int16_t, int32_t)>(Va(sym::kRvaTriggerCtor))(trig, static_cast<int16_t>(id), param1);
  if (object_name && *object_name)
    reinterpret_cast<void(__fastcall*)(void*, const char*)>(Va(sym::kRvaCStringAssign))(trig + 8, object_name);
  if (string1 && *string1)
    reinterpret_cast<void(__fastcall*)(void*, const char*)>(Va(sym::kRvaCStringAssign))(trig + 0x30, string1);
  return reinterpret_cast<int(__fastcall*)(uint64_t, const void*)>(Va(sym::kRvaEvalTrigger))(sprite, trig) & 0xFF;
}

int CanSaveGame(uint32_t* reason) {
  const sym::Symbol* s = Find(sym::kRvaCanSaveGame);
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  const uint64_t game = chitin ? *reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinGame) : 0;
  if (!s || !game || !CheckSymbol(*s)) return -1;
  *reason = 0xFFFFFFFFu;
  return reinterpret_cast<uint8_t(__fastcall*)(uint64_t, uint32_t*, uint8_t, uint8_t, uint8_t)>(Va(s->rva))(
      game, reason, 0, 0, 1);
}

std::string FormationPoints(int formation, int angle) {
  const uint64_t game = GameOrZero();
  if (!game || !g_offsets) return "";
  // CInfGame +0xA290 = the selection CAIGroup (lin 41616; win LeaveAreaName 14041AB35 lea rcx,[r13+0A290h]).
  auto* group = reinterpret_cast<uint8_t*>(game + 0xA290);
  const int32_t selected = *reinterpret_cast<const int32_t*>(group + 0x20);
  // Through the hooked entries, as the engine calls them. The buffers leak (probe only).
  auto fn = reinterpret_cast<OffsetsFn>(Va(sym::kRvaGetOffsets));
  const int32_t* pts = fn(group, static_cast<int16_t>(formation), static_cast<int16_t>(angle), 1);
  if (!pts) return "";
  char b[64];
  std::snprintf(b, sizeof b, "selected=%d f8=%d pts=", selected, g_rotate ? 1 : 0);
  std::string out = b;
  for (int i = 0; i < sym::party::kMax; ++i) {
    std::snprintf(b, sizeof b, "%s%d,%d", i ? ";" : "", pts[2 * i], pts[2 * i + 1]);
    out += b;
  }
  // The engine's own rotation of each table point (RotateOffsets): equal to pts[0..6] = the table and
  // the angle are the engine's; equal at 7 = our point went through the same rotation.
  if (g_rotate && party::HasFormation8(formation)) {
    out += " rot=";
    for (int i = 0; i < sym::party::kMax; ++i) {
      int32_t q[2] = {1000 * party::kFormationPts[formation][i][0], 1000 * party::kFormationPts[formation][i][1]};
      g_rotate(q, 1, static_cast<int16_t>(angle));
      std::snprintf(b, sizeof b, "%s%d,%d", i ? ";" : "", q[0], q[1]);
      out += b;
    }
  }
  // Facings for a move of the whole selection (GetFacings allocates one per selected member).
  if (selected >= 1 && selected <= 16) {
    auto ff = reinterpret_cast<FacingsFn>(Va(sym::kRvaGetFacings));
    const int16_t* f = ff(group, static_cast<int16_t>(formation), static_cast<int16_t>(angle));
    if (f) {
      out += " face=";
      for (int i = 0; i < selected; ++i) {
        std::snprintf(b, sizeof b, "%s%d", i ? "," : "", f[i]);
        out += b;
      }
      if (party::HasFormation8(formation)) {
        out += " want=";
        for (int i = 0; i < sym::party::kMax; ++i) {
          const int16_t v = static_cast<int16_t>(party::kFormationFace[formation][i] + 16 * angle / 360);
          std::snprintf(b, sizeof b, "%s%d", i ? "," : "", v % 16);
          out += b;
        }
      }
    }
  }
  // Selection order (the order points are handed out): CAIGroup +0x10 list head, node {next, .., id +0x10}.
  out += " ids=";
  int n = 0;
  for (auto node = *reinterpret_cast<const uint64_t*>(group + 0x10); node && n < 16; ++n) {
    std::snprintf(b, sizeof b, "%s%d", n ? "," : "", *reinterpret_cast<const int32_t*>(node + 0x10));
    out += b;
    node = *reinterpret_cast<const uint64_t*>(node);
  }
  std::snprintf(b, sizeof b, " calls=%d,%d", g_form8_points, g_form8_faces);
  out += b;
  return out;
}

void SetFormation8(bool on) { g_formation8 = on; }

bool Formation8Hooked() { return g_rotate != nullptr; }
bool PlayerSeriesHooked() { return g_parse != nullptr; }

void SetPlayerSeries(bool on) { g_series = on; }

std::string PlayerSeriesState() {
  char b[96];
  std::snprintf(b, sizeof b, "%d,%d,%d,%d,%d", g_series ? 1 : 0, g_parse ? 1 : 0, g_series_texts, g_series_lines,
                g_guard_fixes);
  return b;
}

std::string Banter(int frequency, int probability) {
  auto* freq = reinterpret_cast<volatile int32_t*>(sym::kVaInteractionFrequency);
  auto* prob = reinterpret_cast<volatile int32_t*>(sym::kVaInteractionProbability);
  if (frequency > 0) *freq = frequency;
  if (probability >= 0) *prob = probability;
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  const uint64_t world = chitin ? *reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinWorldScreen) : 0;
  const int32_t last = world ? *reinterpret_cast<const int32_t*>(world + sym::kOffWorldLastInteractor) : -1;
  char b[64];
  std::snprintf(b, sizeof b, "%d,%d,%d", *freq, *prob, last);
  return b;
}

int GroupMove(int x, int y, int formation) {
  const uint64_t game = GameOrZero();
  const sym::Symbol* s = Find(sym::kRvaGroupSetTarget);
  if (!game || !s || !CheckSymbol(*s)) return -1;
  auto* group = reinterpret_cast<uint8_t*>(game + 0xA290);
  const int16_t f = formation >= 0 ? static_cast<int16_t>(formation)
                                   : *reinterpret_cast<const int16_t*>(game + sym::kOffGameFormation);
  const uint64_t target = (static_cast<uint64_t>(static_cast<uint32_t>(y)) << 32) | static_cast<uint32_t>(x);
  // As the ground click: GroupSetTarget(group, point, add=0, formation, drag=-1,-1).
  reinterpret_cast<void(__fastcall*)(uint8_t*, uint64_t, int32_t, int16_t, int64_t)>(Va(s->rva))(group, target, 0,
                                                                                                  f, -1);
  return f;
}

// CBaldurChitin screen pointers (lin CBaldurChitin::Init 157800: this[554] inventory, this[557] map; win
// 140140D10 stores them at +0x1100 / +0x1118; win CGameSprite::AIUpdateWalk 1403B80F3 reads the map at
// +0x1118). Cache offsets: party_patches.tsv (CScreenInventory pile +0x6F0/flag +0x708 -> +0x7D8/+0x7FC;
// CScreenMap markers +0x918 -> +0x984, 12 bytes: pos qword, id; count u16 +0x960; dirty mask +0x964).
std::string ScreenCaches() {
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  if (!chitin) return "";
  const auto* inv = *reinterpret_cast<const uint8_t* const*>(chitin + sym::kOffChitinInventory);
  const auto* map = *reinterpret_cast<const uint8_t* const*>(chitin + sym::kOffChitinMap);
  if (!inv || !map) return "";
  const bool on = BigParty();
  const int n = Party().max;
  const uint32_t marker = on ? 0x984 : 0x918, pile = on ? 0x7D8 : 0x6F0, flag = on ? 0x7FC : 0x708;
  char b[64];
  const int count = *reinterpret_cast<const uint16_t*>(map + 0x960);
  std::snprintf(b, sizeof b, "map count=%d ids=", count);
  std::string out = b;
  for (int i = 0; i < n; ++i) {
    std::snprintf(b, sizeof b, "%s%d", i ? "," : "", i < count ? *reinterpret_cast<const int32_t*>(map + marker + 12 * i + 8) : -1);
    out += b;
  }
  std::snprintf(b, sizeof b, " mask=%X inv sel=%d piles=", *reinterpret_cast<const uint32_t*>(map + 0x964),
                *reinterpret_cast<const int32_t*>(inv + 0x50));
  out += b;
  for (int pass = 0; pass < 2; ++pass) {
    if (pass) out += " flags=";
    for (int i = 0; i < n; ++i) {
      std::snprintf(b, sizeof b, "%s%d", i ? "," : "", *reinterpret_cast<const int32_t*>(inv + (pass ? flag : pile) + 4 * i));
      out += b;
    }
  }
  return out;
}

bool UnselectAll() {
  const sym::Symbol* s = Find(sym::kRvaUnselectAll);
  const uint64_t chitin = *reinterpret_cast<const uint64_t*>(sym::kVaBaldurChitin);
  const uint64_t game = chitin ? *reinterpret_cast<const uint64_t*>(chitin + sym::kOffChitinGame) : 0;
  if (!s || !game || !CheckSymbol(*s)) return false;
  reinterpret_cast<void(__fastcall*)(uint64_t)>(Va(s->rva))(game);
  return true;
}

bool InstallBigParty() {
  uint32_t bad = 0;
  if (const char* why = party::CheckTables(&bad)) {
    Log("party: site table inconsistent at %llX: %s; party module off",
        static_cast<unsigned long long>(sym::kImageBase + bad), why);
    return false;
  }
  const sym::Symbol* ctor = Find(sym::kRvaGameCtorCall);
  const sym::Symbol* destroy = Find(sym::kRvaDestroyGame);
  const sym::Symbol* ctrl = Find(sym::kRvaGetControlled);
  const sym::Symbol* mset = Find(sym::kRvaMarshalMemsetCall);
  const sym::Symbol* offs = Find(sym::kRvaGetOffsets);
  if (!ctor || !destroy || !ctrl || !mset || !offs || !CheckSymbol(*ctor) || !CheckSymbol(*destroy) ||
      !CheckSymbol(*ctrl) || !CheckSymbol(*mset) || !CheckSymbol(*offs) || !PartyNetFits()) {
    Log("party: hook symbols differ from the manifest; party module off");
    return false;
  }
  int n = party::ApplyAll([](uint32_t rva, const uint8_t* b, size_t len) { return BytesEqual(Va(rva), b, len); },
                          &WritePartyCode, &bad);
  if (n < 0) {
    Log("party: bytes at %llX differ from the site table; party module off (nothing patched)",
        static_cast<unsigned long long>(sym::kImageBase + bad));
    return false;
  }
  g_ctor = reinterpret_cast<CtorFn>(RedirectCall(*ctor, reinterpret_cast<void*>(&GameCtor)));
  g_destroy = reinterpret_cast<DestroyFn>(InlineHook(*destroy, 15, reinterpret_cast<void*>(&DestroyGame)));
  g_ctrl = reinterpret_cast<CtrlFn>(InlineHook(*ctrl, 6, reinterpret_cast<void*>(&GetControlled)));
  const bool net_ok = InstallPartyNet();
#ifdef PSTF_LINUX_GAME
  const bool mset_ok = true;  // MarshalAsk clears its own records
#else
  const bool mset_ok = RedirectCall(*mset, reinterpret_cast<void*>(&MarshalMemset)) != 0;
#endif
  g_offsets = reinterpret_cast<OffsetsFn>(InlineHook(*offs, 10, reinterpret_cast<void*>(&GetOffsets)));
  if (g_formation8) {
    const sym::Symbol* face = Find(sym::kRvaGetFacings);
    const sym::Symbol* rot = Find(sym::kRvaRotateOffsets);
    int tbad = -1;
    if (!face || !rot || !CheckSymbol(*face) || !CheckSymbol(*rot)) {
      Log("party: formation8: GetFacings/RotateOffsets differ from the manifest; members 8 and 9 keep the engine's rule");
    } else if (!party::kFormationsFilledLate && !FormationTablesMatch(&tbad)) {
      Log("party: formation8: engine formation table %d differs from ours; members 8 and 9 keep the engine's rule", tbad);
    } else {
      g_facings = reinterpret_cast<FacingsFn>(InlineHook(*face, 11, reinterpret_cast<void*>(&GetFacings)));
      if (g_facings) g_rotate = reinterpret_cast<RotateFn>(Va(rot->rva));
      Log("party: formation8 %s: 9-point formations (points 8 and 9 and their facings from our tables)",
          g_facings ? "on" : "FAILED (GetFacings hook)");
    }
  } else {
    Log("party: formation8 off in ini: members 8 and 9 keep the engine's rule");
  }
  if (!g_ctor || !g_destroy || !g_ctrl || !mset_ok || !g_offsets || !net_ok) {
    // The sites are already written; without the ctor hook slots 6..8 would hold heap garbage.
    Log("party: FATAL hook install failed after patching (ctor %p destroy %p ctrl %p net %d)", g_ctor, g_destroy, g_ctrl, net_ok);
    return false;
  }
  const sym::Symbol* marshal = Find(sym::kRvaGameMarshal);
  if (marshal && CheckSymbol(*marshal))
    g_marshal = reinterpret_cast<MarshalFn>(InlineHook(*marshal, 16, reinterpret_cast<void*>(&GameMarshal)));
  Log("party: save guard %s", g_marshal ? "on (CInfGame::Marshal)" : "OFF: CInfGame::Marshal differs from the manifest");
  const sym::Symbol* parse = Find(sym::kRvaPickParseCall);
  const sym::Symbol* parsed = Find(sym::kRvaPickParsedStore);
  if (!g_series) {
    Log("party: player_series off in ini: dialogue Player1..6 series stay at 6");
  } else if (parse && parsed && CheckSymbol(*parse) && CheckSymbol(*parsed)) {
    static const uint8_t kNops[] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};  // parse again on every pick
    if (parsed->len <= sizeof kNops && PatchCode(*parsed, kNops, parsed->len)) g_parse = reinterpret_cast<ParseFn>(RedirectCall(*parse, reinterpret_cast<void*>(&PickParse)));
    Log("party: player_series %s", g_parse ? "on: dialogue Player1..6 series also run for members 7-9"
                                           : "FAILED (CGameDialogReply::Pick call)");
  } else {
    Log("party: player_series off: CGameDialogReply::Pick differs from the manifest");
  }
  SetManifestRewrite(&party::RewriteBytes);
  g_layout = {sym::party::kNewFixed, sym::party::kNewOrder, sym::party::kCount, sym::party::kMax, sym::party::kMax};
  Log("party: big party on (%d slots): %d sites + patches applied, arrays at +0x%X/+0x%X, CInfGame 0x%X bytes", sym::party::kMax, n,
      sym::party::kNewFixed, sym::party::kNewOrder, sym::party::kNewSize);
  return true;
}

}  // namespace pstf::engine
