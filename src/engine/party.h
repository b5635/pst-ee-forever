// SPDX-License-Identifier: GPL-2.0-or-later
// 8-member party: the engine adapter (CInfGame party arrays moved and grown to 8; bounds patched).
// Layout and the generated site table: engine/party_layout.h, engine/party_sites.h.
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

// Applies every site and patch (all-or-nothing, before CBaldurChitin::Init allocates CInfGame).
// Must run from PSTF_Init, before any other module checks or patches its symbols.
bool InstallParty8();

// Where the party arrays live now (vanilla offsets until InstallParty8 succeeded).
struct PartyLayout {
  uint32_t fixed_off, order_off, count_off;
  int max;  // 6 or 8
};
const PartyLayout& Party();

// "max=8 count=N order=a,b,.. fixed=a,b,.." (ids, -1 = empty) for probes; "" without a game.
// Game thread only.
std::string PartyDump();

// Script names of the party in order ("NAMELESS,MORTE,..."; CGameSprite +0x478 char[32], the name
// CPlanescape::PSIsCharacterInParty compares, lin 5A4780 / win AddCharacterToParty 1402D0C68).
std::string PartyNames();
// Script name of any creature (same field), "" if it has none or is unknown. Game thread only.
std::string ScriptName(int32_t id);

// Character maker. A creature with no name string number (-1) shows its own name text: set it (saved with the game).
// False: no such creature, it has a string number, or the bytes differ. Game thread only.
bool OwnNameAvailable();
bool SetOwnName(int32_t id, const std::string& name);
std::string OwnName(int32_t id);
// The large portrait's resref (PST: the bottom bar face, WMPxxx), "" if unknown.
std::string LargePortrait(int32_t id);
// The file the bottom bar's face is drawn from (the sprite's face cell): differs from LargePortrait when the cell was not reloaded.
std::string BarFace(int32_t id);
// Character maker's Customize: the creature's small and large portrait resrefs (CRE 0x34 / 0x3C, saved with the game; the record
// sheet, the inventory and the bottom bar's face follow at once) and its sex
// (CRE 0x237) and GENDER.IDS (what the Gender() trigger tests). False: no such creature or the bytes differ. Game thread only.
bool SetPortraits(int32_t id, const std::string& small, const std::string& large);
bool SetGender(int32_t id, uint8_t gender);
// The inventory's paper doll: pick(id) = the three letters of the IVPxxx picture for a party member, "" = the body's own.
// A body without one (any animation type but PST's own) then shows an empty frame where the engine would crash.
using PaperDollFn = std::string (*)(int32_t id);
bool InstallPaperDolls(PaperDollFn pick);

// Evaluates a status trigger the engine's way (CGameAIBase::EvaluateStatusTrigger) for creature `who`:
// trigger id (TRIGGER.IDS), first integer parameter, optional object name and first string parameter
// (CAITrigger +0x30 CString). -1 if unavailable.
// For tests (NumInParty, NumInPartyGT, InParty, InPartySlot, ...). Game thread only.
int EvalTrigger(int32_t who, uint16_t id, int32_t param1, const char* object_name, const char* string1 = "");

// CInfGame::CanSaveGame(reason, 0, 0, 1) as the quick save asks it: 1/0, *reason = refusal strref
// (-1 = none). -1 if unavailable. Game thread only.
int CanSaveGame(uint32_t* reason);

// CAIGroup::GetOffsets(selection group, formation, angle, party=1) through its hooked entry, as area
// moves call it: "selected=N pts=x,y;..." (8 points, x1000 grid units). "" without a game. Probe;
// game thread only.
// "selected=N f8=0|1 pts=x,y;.. rot=x,y;.. face=a,b,.. want=a,b,.. ids=a,b,.. calls=P,F": pts = the
// hooked GetOffsets (8 points, x1000 grid units); rot = RotateOffsets of each table point (our 8th
// included); face = GetFacings for the selection, want = the table facings rotated; ids = selection
// order; calls = 8th points / facings our hooks wrote so far.
std::string FormationPoints(int formation, int angle);

// [party] formation8 (before InstallParty8): the 8th member's formation point and facing come from our
// tables (party_layout.h kFormationPts/kFormationFace) instead of "where it stands now".
void SetFormation8(bool on);

// [party] player_series (before InstallParty8; also at run time for the toggle check): dialogue actions
// that list the party as Player1..Player6 one line each also run for members 7 and 8 (by script name;
// rule in modules/party/party_rules.h, hook on CGameDialogReply::Pick's parse call).
void SetPlayerSeries(bool on);
// The hooks behind formation8 / player_series were installed at the start (on then): only then can they be
// switched while the game runs.
bool Formation8Hooked();
bool PlayerSeriesHooked();
// "on,hooked,texts,lines,guard": switch, hook installed, action texts extended and lines added so far,
// save-guard repairs so far. Probe.
std::string PlayerSeriesState();

// Banter timing (probe): sets INTERACTION_FREQUENCY (world ticks, > 0) and INTERACTION_PROBABILITY (%, >= 0)
// when given (-1 = keep) and returns "frequency,probability,last" (last = the party member
// CScreenWorld::HandleInteraction picked last, -1 none). Game thread only.
std::string Banter(int frequency, int probability);

// CAIGroup::GroupSetTarget(point, 0, formation, -1) on the selection, as a ground click does
// (formation -1 = the game's current one, CInfGame +0xB56C). Returns the formation, -1 if unavailable.
// Probe; game thread only.
int GroupMove(int x, int y, int formation);

// CInfGame::UnselectAll (probe: a selection smaller than the party). Game thread only.
bool UnselectAll();

// The per-party-member caches the party layout grew in other screens, for probes:
// "map count=N ids=a,b,.. mask=X inv sel=S piles=a,b,.. flags=a,b,.." (8 entries each when the layout is
// on, 6 otherwise). "" without the screens. Game thread only.
std::string ScreenCaches();

// True when the 8-slot layout is active.
inline bool Party8() { return Party().max == 8; }

}  // namespace pstf::engine
