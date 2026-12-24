// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] cast_chants: BG2's spoken spell chants for casters other than the main characters. Pure rules (unit-tested).
//
// The EE engine builds the chant in CGameSprite::ApplyCastingEffect (lin 4B4330 / win 1403FB660, BG2:EE alike):
// "CHA_" + sex (F for CRE sex 2, S for 3/4 and for casting times <= 2, else M) + P for priest spells / M
// + the school of the SPL casting graphic (9..16 -> 07 08 05 02 01 03 06 04), played on the caster's casting sound
// (channel 5) when the casting time is > 0; ApplyCastingEffectPost stops it when the spell goes off (non-PST mode).
// PST:EE spells use graphics 35..45 and PST mode takes the AURA0N branch instead, so nobody chants. We ship BG2's
// CHA_ files as PFCH<g><t><nn>.WAV (tools/cast_chants.py) and play them the same way, with the user's rules: the main
// characters never chant (a hard rule, in the party or not; a character a player made does chant), a creature with casting lines of its own keeps them and
// gets no chant, and only male or female casters chant (BG2 gives the others the
// voiceless S chant; they get nothing here). The gender is GENDER.IDS (CRE 0x275, the Gender() trigger's), not the
// engine's CRE sex byte: PST leaves that at 1 (male) for cranium rats, Nordom and most others. A male or female caster with a short cast gets BG2's S chant, as there;
// a character a player made keeps his or her voice: nearly every spell of the first two levels is that short.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstring>

#include "modules/sound/cast_chant_table.h"

namespace pstf::sound {

// SPL casting graphic -> chant school (1..8), 0 = no chant. BG2's school graphics as the engine maps them, and
// PST's school auras (ApplyCastingEffect lin L254-325: 43 shares 39's AURA06).
constexpr int ChantSchoolForGraphic(int graphic) {
  switch (graphic) {
    case 9: return 7;    // necromancy
    case 10: return 8;   // alteration
    case 11: return 5;   // enchantment
    case 12: return 2;   // abjuration
    case 13: return 1;   // illusion
    case 14: return 3;   // conjuration
    case 15: return 6;   // invocation
    case 16: return 4;   // divination
    case 35: return 2;   // PST abjuration
    case 36: return 8;   // PST alteration
    case 37: return 3;   // PST conjuration
    case 38: return 5;   // PST enchantment
    case 39: return 4;   // PST divination
    case 40: return 1;   // PST illusion
    case 41: return 6;   // PST invocation
    case 42: return 7;   // PST necromancy
    case 43: return 4;   // PST divination (healing); the table gives the cures BG2's necromancy
    default: return 0;   // 0 (scripts, sub-spells), 44/45 (innate tricks), sparks
  }
}

// A spell's chant school: its row in kChantTable (every PST:EE spell, tools/cast_chants.py), else its graphic (a mod's).
inline int ChantSchool(const char* resref, int graphic) {
  for (const ChantRow& r : kChantTable)
    if (std::strcmp(r.resref, resref) == 0) return r.school;
  return ChantSchoolForGraphic(graphic);
}

constexpr int kGenderMale = 1, kGenderFemale = 2;  // GENDER.IDS
constexpr int kCasterPriest = 2;                   // SPL type 2 (CSpell::GetCasterType)

// The main characters, by script name (CRE death variable: ANNAH/ANNAHEG "Annah", ANNAHF "AnnahF", CHARBASE
// "Nameless", VHAIL "Vhail", ...): never a chant, in the party or not. The Nameless One's live CRE (NAMELESS) has the
// script name "None", like many others, so he is also caught as Player1 (MainCharacter's `player1`).
inline constexpr const char* kMainCharacters[] = {"Nameless", "Morte", "Dakkon", "Annah", "Grace",
                                                  "Nordom", "Ignus", "Vhail"};

inline bool SameName(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

// Script name of a main character: exactly one of kMainCharacters, or it with the "F" of the late-game copies.
inline bool MainCharacter(const char* script, bool player1) {
  if (player1) return true;
  const size_t len = std::strlen(script);
  for (const char* m : kMainCharacters) {
    const size_t n = std::strlen(m);
    if ((len == n || (len == n + 1 && (script[n] == 'F' || script[n] == 'f'))) && SameName(script, m, n)) return true;
  }
  return false;
}

// A character a player made (mp character maker, chargen::kScriptPrefix): the one kind of party member that chants.
inline constexpr char kMadeCharacter[] = "PFCG_";
inline bool MadeCharacter(const char* script) {
  return std::strlen(script) >= sizeof kMadeCharacter - 1 && SameName(script, kMadeCharacter, sizeof kMadeCharacter - 1);
}

// Who is kept silent by the hard rule: the main characters, and whoever else is in the party, but no made character.
inline bool NeverChants(const char* script, bool in_party) {
  return !MadeCharacter(script) && (in_party || MainCharacter(script, false));
}

// The casting lines a creature brings: the three soundset strrefs the engine picks one of when a cast starts in PST
// mode (CGameSprite::PlaySound(SOUND_ATTACK) from ApplyCastingEffect; CRE 0xE0..0xE8). Any set = it has its own.
inline bool OwnCastVoice(const int32_t refs[3]) { return refs[0] > 0 || refs[1] > 0 || refs[2] > 0; }

enum class ChantSkip { None, NoSchool, NoCastingTime, Gender, MainCharacter, OwnVoice };

struct ChantAsk {
  int school = 0;        // ChantSchool
  int caster_type = 1;   // SPL type
  int casting_time = 0;  // CDerivedStats::GetCastingTime of the ability's speed
  int gender = 0;        // GENDER.IDS
  bool main_character = false;  // NeverChants
  bool own_voice = false;       // OwnCastVoice
  bool made = false;            // MadeCharacter: a man's or a woman's voice, however short the cast
};

// The chant to play, written to out (9 chars: "PFCHMM01"), or why there is none.
inline ChantSkip ChantFor(const ChantAsk& a, char out[9]) {
  out[0] = 0;
  if (a.main_character) return ChantSkip::MainCharacter;  // the hard rule: before anything else
  if (a.own_voice) return ChantSkip::OwnVoice;            // the creature's own casting lines win
  if (a.school < 1 || a.school > 8) return ChantSkip::NoSchool;
  if (a.casting_time <= 0) return ChantSkip::NoCastingTime;  // the engine plays nothing for these either
  if (a.gender != kGenderMale && a.gender != kGenderFemale) return ChantSkip::Gender;
  const char g = a.casting_time <= 2 && !a.made ? 'S' : a.gender == kGenderFemale ? 'F' : 'M';
  const char t = a.caster_type == kCasterPriest ? 'P' : 'M';
  const char s[9] = {'P', 'F', 'C', 'H', g, t, '0', static_cast<char>('0' + a.school), 0};
  std::memcpy(out, s, 9);
  return ChantSkip::None;
}

inline const char* ChantSkipName(ChantSkip s) {
  switch (s) {
    case ChantSkip::None: return "chants";
    case ChantSkip::NoSchool: return "no school";
    case ChantSkip::NoCastingTime: return "no casting time";
    case ChantSkip::Gender: return "neither male nor female";
    case ChantSkip::MainCharacter: return "a main character";
    case ChantSkip::OwnVoice: return "it has casting lines of its own";
  }
  return "?";
}

// What a running chant's caster is doing now (one look per tick).
struct ChantWatch {
  bool exists = false;       // still in the object array, same area
  bool alive = false;
  bool released = false;     // ApplyCastingEffectPost ran for it: the spell went off
  bool started_again = false;  // a new ApplyCastingEffect (a new chant replaces this one)
  bool in_progress = false;  // SpellPST's cast-in-progress flag (sprite +0x46AC; cleared by DoAction/SetCurrAction)
  bool was_in_progress = false;  // it was set on an earlier look at this chant
  uint16_t action = 0, start_action = 0;  // current action id, and the one it cast with
};

enum class ChantStop { Keep, Gone, Dead, Released, Replaced, Interrupted, ActionChanged };

// When BG2 stops the chant (the spell goes off, ApplyCastingEffectPost) or the cast is cut short.
inline ChantStop ChantStopFor(const ChantWatch& w) {
  if (!w.exists) return ChantStop::Gone;
  if (!w.alive) return ChantStop::Dead;
  if (w.released) return ChantStop::Released;
  if (w.started_again) return ChantStop::Replaced;
  if (w.was_in_progress && !w.in_progress) return ChantStop::Interrupted;
  if (w.action != w.start_action) return ChantStop::ActionChanged;
  return ChantStop::Keep;
}

inline const char* ChantStopName(ChantStop s) {
  switch (s) {
    case ChantStop::Keep: return "plays";
    case ChantStop::Gone: return "the caster is gone";
    case ChantStop::Dead: return "the caster died";
    case ChantStop::Released: return "the spell went off";
    case ChantStop::Replaced: return "a new cast";
    case ChantStop::Interrupted: return "the cast was cut short";
    case ChantStop::ActionChanged: return "the caster does something else";
  }
  return "?";
}

}  // namespace pstf::sound
