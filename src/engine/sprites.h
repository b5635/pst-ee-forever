// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: creatures (CGameSprite) by id. Game thread only. Pointers never leave this file;
// callers get ids and plain values. Evidence: src/engine/symbols.h ("creatures").
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace pstf::engine {

struct SpriteInfo {
  int32_t id = -1;
  int x = 0, y = 0;
  uint64_t area = 0;  // identity only (compare), never dereferenced outside the adapter
  uint8_t ea = 0;
  bool alive = false;
  bool busy = false;  // has a current action or queued actions
  int hp = 0;         // current hit points
  // HUD fields (valid only if HudAvailable()):
  int max_hp = 0;
  int32_t name_ref = -1;   // TLK strref of the name (-1: party member with a custom name)
  int32_t bestiary = -1;   // PST bestiary index of its animation (-1: none)
  uint16_t action = 0;     // current action id (ACTION.IDS)
  bool has_path = false;   // the engine has a walk path for it
  bool renderable = true;  // false: the engine does not draw it (symbols.h kOffSpriteRenderable)
  int32_t target = -1;     // object id of its current action's target (UpdateTarget), -1: none or unreadable
};

bool SpritesAvailable();

std::vector<SpriteInfo> AllSprites();       // every CGameSprite in the object array
std::vector<int32_t> PartyIds();            // CInfGame party slots, in order
bool GetSprite(int32_t id, SpriteInfo* out);
// For everything we draw over, under or for a creature: true = the engine does not draw it just now, so neither do we.
// `what` names the feature: logged when the first creature goes out of sight for it and when all are back. Game thread only.
bool HiddenSprite(const SpriteInfo& s, const char* what);
uint64_t HiddenSkips();                     // HiddenSprite answers of true so far (probe PSTF_Renderable)
int32_t SpriteIdOf(const void* sprite);     // for hooks that receive `this`
int SpriteAnimId(int32_t id);               // animation id (RESDATA.INI section), -1 if unreadable
int SpriteGender(int32_t id);               // GENDER.IDS (what the Gender() trigger tests: symbols.h kOffSpriteGender), -1

void ClearAI(int32_t id);    // CGameSprite::ClearAI(0): actions, triggers, current action
// SpellPST's cast-in-progress flag, casting-aura counter (-1 = may cast a spell) and cast-running flag.
bool CastState(int32_t id, int32_t* in_progress, int16_t* counter, bool* running = nullptr);
bool SetCastAura(int32_t id, int16_t counter);
// The spell it is casting now (its CSpell resource's resref), "" when none.
std::string CurrentSpell(int32_t id);
void DropPath(int32_t id);   // CGameSprite::DropPath
bool MakeEnemy(int32_t id);  // CGameSprite::Enemy (the Enemy() action), for staging fights

// Turn-based HUD reads (symbols.h "turn-based HUD"); all false/empty when the bytes differ.
bool HudAvailable();
// Remaining walk path of a creature as world points (cells it has not reached yet).
// From the point it is walking to at the moment; its own cell (the start of every path) only with `own_cell`.
std::vector<std::pair<int, int>> PathPoints(int32_t id, bool own_cell = false);
// Puts these points (world px) into the path it walks now, in place of what is left of it after the point it is walking to:
// it goes on without a stop. False, and nothing changed: no path, or an engine function that is not as expected.
bool LayPath(int32_t id, const std::vector<std::pair<int, int>>& pts);
// World point of the visible area -> UI (menu) coordinates, as the engine places map notes.
bool WorldToUi(int x, int y, int* ux, int* uy);
bool UiToWorld(int ux, int uy, int* x, int* y);  // inverse of WorldToUi (zoom aware)

// Selection, the engine's way (as a portrait click: UnselectAll + SelectCharacter + SelectToolbar).
bool IsSelected(int32_t id);

// Cursor position in the world of the visible area (false when it is outside the world viewport).
// sx, sy (optional): the cursor in game window pixels.
bool CursorWorld(int* x, int* y, int* sx = nullptr, int* sy = nullptr);
// The object under the mouse as the engine picked it for clicks (select / attack): inside its selection
// circle. -1 when nothing (may be a door or container id: check it is a sprite you want).
int32_t PickedId();
// The engine's own hit test (CGameSprite::IsOver): is world point x,y inside the creature's selection circle?
bool SpriteIsOver(int32_t id, int x, int y);
// A world point where the object's own IsOver holds (creature, container, door, trigger region), nearest its
// position; false if none within 320 px or the object is of another kind. Test probe (where to click).
bool ObjectPointOver(int32_t id, int* x, int* y);
// What a left click on the picked object runs: its own OnActionButton(x, y) (container: walk there, trap, open;
// door: open/locked feedback; trigger: examine/travel; creature: talk/attack per the cursor). Test probe.
bool ObjectClick(int32_t id, int x, int y);

// Walk cost of search-map cells for one creature, as CGameSprite::SetTarget asks the engine
// (CSearchBitmap::GetCost with its terrain table and personal space). 0xFF = impassable.
struct CellCoster {
  uint64_t bitmap = 0;
  const uint8_t* terrain = nullptr;
  uint8_t personal_space = 1;
  int flags = 0;
  int width = 0, height = 0;  // search map in cells (CSearchBitmap +312/+316, GetCost's bounds)  // GetCost's last argument (SetTarget passes 1); 0 = terrain only
  uint64_t occ = 0;  // occupancy bytes (CSearchBitmap +288)
  bool ok() const { return bitmap && terrain; }
  int Cost(int cx, int cy, int16_t* pixel = nullptr) const;
  // The ground alone: Cost() also says 0xFF for a cell with a standing creature or a closed door on it, whatever `flags` is (the
  // occupancy test at the end of GetCost, bits 0x81 and 0x70), but the terrain number it writes to `pixel` comes before that.
  bool Walkable(int cx, int cy) const;
  // The cost the engine's path search uses (CSearchBitmap::SnapshotGetCost lin 33FC20, win 1402AFA70):
  // Cost(), plus for every creature-count bit (0x0E) of the occupancy over the footprint diamond
  // (box (ps-2)/2, |dx|+|dy| <= that + 1) 5 x cost x bits: a standing creature (0x02) is not a wall,
  // it is ten times the ground's cost to walk through, so paths go round it.
  int SearchCost(int cx, int cy) const;
};
CellCoster CosterFor(int32_t id);
// While it lives, the creature's own footprint is out of the live search map (CSearchBitmap +288: one
// occupancy byte per cell, bit 0 / 0x70 stationary creatures, 0x0E moving count; lin 33F6B0
// AddObject / 33F860 RemoveObject, same diamond: box (ps-1)/2, |dx|+|dy| <= ps/2+1), as the engine's
// own search does with the walker (SetTarget lin 51E5F0 L155 RemoveObject; SearchThreadMain
// SnapshotRemoveObject). Restored byte for byte. Game thread only, for a synchronous preview search.
class SearchMapLift {
 public:
  explicit SearchMapLift(int32_t id);
  ~SearchMapLift();
  SearchMapLift(const SearchMapLift&) = delete;
  SearchMapLift& operator=(const SearchMapLift&) = delete;

 private:
  uint64_t occ_ = 0;
  std::vector<std::pair<uint64_t, uint8_t>> saved_;
};
// While it lives, these creatures' footprints are out of the live search map: one count less per cell each, put back as a
// count (not as bytes), so the engine may move another creature's own count in the meantime (a rat's step). The
// creatures themselves must not move or leave while it lives.
class FootprintLift {
 public:
  explicit FootprintLift(const std::vector<int32_t>& ids);
  ~FootprintLift();
  FootprintLift(const FootprintLift&) = delete;
  FootprintLift& operator=(const FootprintLift&) = delete;

 private:
  std::vector<std::pair<uint64_t, uint8_t>> taken_;  // cell, the count taken from it
};
int SearchMapByte(int32_t id, int cx, int cy);  // probe: occupancy byte of a cell in id's area (-1)
// Bumping/walk state of a sprite (symbols.h kOffSpriteBumpable...): probe and stuck-walk log.
struct WalkProbe {
  int bumpable = -1;   // flag its search-map footprint carries (1: 0x0E bits, 0: 0x70 bits)
  int bump_back = 0;   // >0 while it walks back after being pushed
  int wait = 0;        // blocked-step wait counter
  int in_map = 0;      // footprint in the search map
  int last_x = 0, last_y = 0;  // position before its last step
};
bool GetWalkProbe(int32_t id, WalkProbe* out);
// -1: select nobody; sound: its selection line; keep_cursor: a spell's target cursor stays up (SelectToolbar resets it)
void SelectOnly(int32_t id, bool sound = false, bool keep_cursor = false);
// Selection lines counted since the last annoyed one (over 8 = the next is annoyed), -1 unknown; set >= 0 writes it.
int SelectClicks(int32_t id, int set = -1);
int Orderable(int32_t id);  // the engine's CGameSprite::Orderable: 1 the player may command it, 0 not, -1 unknown
void SelectSet(const std::vector<int32_t>& ids);  // exactly these party members selected (no sound)

// Sub-tick draw state (symbols.h "frame interpolation"). draw_x/draw_y are the integer positions the
// engine draws at (object +0x0C/+0x10); x/y are exact positions. For a walking creature x/y carry the
// fraction the engine keeps between ticks (Q10 at sprite+0x442C/+0x4430, y scaled 3/4), so x/y differ
// from draw_x/draw_y; for anything else (a creature that is not walking, a projectile) they are the
// integer position.
struct MoveState {
  float x = 0.0f, y = 0.0f;
  int draw_x = 0, draw_y = 0;
  bool exact = false;  // x/y carry a sub-pixel fraction
};
bool SpriteMoveState(int32_t id, MoveState* out);   // creature
bool ObjectMoveState(int32_t id, MoveState* out);   // non-creature object (projectiles)

// Temporary draw shift for the render pass (used by engine/frame.cpp on the game thread): pos becomes
// draw + (dx, dy) and the old ints come back in old_x/old_y so the caller can put them back.
bool ShiftSpritePos(int32_t id, int dx, int dy, int* old_x, int* old_y);
void RestoreSpritePos(int32_t id, int x, int y);
bool ShiftObjectPos(int32_t id, int dx, int dy, int* old_x, int* old_y);
void RestoreObjectPos(int32_t id, int x, int y);

// Every live object in the object array that is not a creature (projectiles, doors, ...): for probes
// and for "the caster's spell is still resolving".
struct ObjectInfo {
  int32_t id = -1;
  uint8_t type = 0;       // CGameObject +8 (GetObjectType)
  uint64_t vtable = 0;    // compare only
  uint64_t area = 0;      // compare only
  int32_t source = -1;    // projectiles: the caster (CProjectile +0x68; DeliverEffects lin 2BAB20 +0x64, win 140282EC0)
  int32_t target = -1;    // projectiles: +0x6C
  int x = 0, y = 0;
  int32_t raw[16] = {};   // probe: dwords +0x50..+0x8C
};
std::vector<ObjectInfo> AllObjects();
// A non-creature object's STR_REF (CGameTrigger +0x57C, symbols.h kOffTrigStrRef: the "?" click shows
// the fetched text only when it is not -1). -1 when the object is not in the array.
int32_t ObjectStrRef(int32_t id);

// The area animations (CGameStatic, symbols.h kObjTypeStatic) of `area` (0 = any): their ARE entry as the engine holds it now
// (a script's StaticStart/Stop changes the flags), and whether its resource is loaded.
struct StaticInfo {
  int32_t id = -1;
  char bam[9] = {};
  int x = 0, y = 0;        // the ARE point (where the BAM's frames are anchored)
  uint32_t flags = 0;      // ARE animation flags (1 enabled, 0x1000 shown on slow machines)
  uint32_t schedule = 0;   // ARE hours bitmask
  bool ready = false;
};
std::vector<StaticInfo> AllStatics(uint64_t area);
// CInfGame's slow-machine switches (symbols.h kOffGameSlowA/B): the engine hides most area animations while one is set.
bool SlowMachine();

// Queues BCS actions on any creature through the engine's own console path (CLUAConsole::Eval,
// lin 27BFE0): Eval(text, slot) inserts the parsed actions into the creature in party slot `slot`;
// party slot 0 holds `id` for the duration of that one synchronous call. Game thread only.
bool EvalAs(int32_t id, const std::string& bcs);


}  // namespace pstf::engine
