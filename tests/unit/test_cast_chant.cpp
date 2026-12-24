// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstring>
#include <string>

#include "mini_test.h"
#include "modules/chargen/chargen_cre.h"
#include "modules/sound/cast_chant.h"

using namespace pstf::sound;

namespace {
std::string Chant(int school, int type, int time, int gender, bool main = false, bool own_voice = false,
                  ChantSkip* why = nullptr) {
  ChantAsk a;
  a.school = school, a.caster_type = type, a.casting_time = time, a.gender = gender, a.main_character = main,
  a.own_voice = own_voice;
  char out[9];
  const ChantSkip s = ChantFor(a, out);
  if (why) *why = s;
  return out;
}
}  // namespace

TEST_CASE("cast chant: the engine's school order for BG2 graphics 9..16") {
  // ApplyCastingEffect win 1403FB7EA: 9 07, 10 08, 11 05, 12 02, 13 01, 14 03, 15 06, 16 04
  const int want[] = {7, 8, 5, 2, 1, 3, 6, 4};
  for (int g = 9; g <= 16; ++g) CHECK(ChantSchoolForGraphic(g) == want[g - 9]);
  CHECK(ChantSchoolForGraphic(0) == 0);
  CHECK(ChantSchoolForGraphic(17) == 0);  // sparks: no chant in BG2
  CHECK(ChantSchoolForGraphic(44) == 0);  // PST innate trick
  CHECK(ChantSchoolForGraphic(45) == 0);
}

TEST_CASE("cast chant: PST school graphics follow their aura's school") {
  CHECK(ChantSchoolForGraphic(35) == 2);  // abjuration, AURA01
  CHECK(ChantSchoolForGraphic(36) == 8);  // alteration
  CHECK(ChantSchoolForGraphic(37) == 3);  // conjuration
  CHECK(ChantSchoolForGraphic(38) == 5);  // enchantment
  CHECK(ChantSchoolForGraphic(39) == 4);  // divination (AURA06)
  CHECK(ChantSchoolForGraphic(43) == 4);  // shares AURA06
  CHECK(ChantSchoolForGraphic(40) == 1);  // illusion
  CHECK(ChantSchoolForGraphic(41) == 6);  // invocation
  CHECK(ChantSchoolForGraphic(42) == 7);  // necromancy
}

TEST_CASE("cast chant: every PST spell is in the table, BG2 names win over the graphic") {
  CHECK(sizeof(kChantTable) / sizeof(kChantTable[0]) == 169);  // every SPL of PST:EE 3.2.2 + PST-UB + Hidden Gameplay Options (cast_chants.py check)
  CHECK(ChantSchool("SPWI107", 41) == 6);  // Magic Missile: invocation in both
  CHECK(ChantSchool("SPPR102", 43) == 7);  // Cure Light Wounds: BG2 SPPR103 is necromancy, the graphic says 04
  CHECK(ChantSchool("SPPR202", 43) == 7);  // Cure Moderate Wounds = BG2's Cure Medium Wounds
  CHECK(ChantSchool("SPWI105", 0) == 4);   // Identify: graphic 0 in PST, divination in BG2
  CHECK(ChantSchool("SPWI103", 43) == 4);  // Minor Embalming: no BG2 spell, by its graphic
  CHECK(ChantSchool("SPIN101", 45) == 0);  // Litany of Curses: a trick
  CHECK(ChantSchool("BDD11", 0) == 0);     // a cutscene damage sub-spell
  CHECK(ChantSchool("MODSPELL", 42) == 7); // not in the table (a mod): by its graphic
  CHECK(ChantSchool("MODSPELL", 0) == 0);
}

TEST_CASE("cast chant: names as BG2 builds them") {
  CHECK(Chant(6, 1, 5, kGenderMale) == "PFCHMM06");    // male wizard, invocation
  CHECK(Chant(7, 2, 5, kGenderFemale) == "PFCHFP07");  // female priest, necromancy
  CHECK(Chant(3, 4, 5, kGenderMale) == "PFCHMM03");    // innate: the wizard chant, as GetCasterType != 2
  CHECK(Chant(3, 1, 3, kGenderFemale) == "PFCHFM03");  // casting time 3: voiced
  CHECK(Chant(3, 1, 2, kGenderFemale) == "PFCHSM03");  // 2 or less: BG2's background chant
  CHECK(Chant(8, 2, 1, kGenderMale) == "PFCHSP08");
}

TEST_CASE("cast chant: a character a player made chants, the companions beside it never") {
  CHECK(std::string(kMadeCharacter) == pstf::chargen::kScriptPrefix);
  CHECK(!NeverChants("PFCG_0725F4B0", true));
  CHECK(!NeverChants("pfcg_0725f4b0", true));
  CHECK(!NeverChants("PFCG_0725F4B0", false));
  CHECK(NeverChants("Dakkon", true));
  CHECK(NeverChants("Dakkon", false));
  CHECK(NeverChants("None", true));  // the Nameless One
  CHECK(!NeverChants("None", false));
  CHECK(!NeverChants("", false));
  for (int slot : pstf::chargen::kVoiceSlots) CHECK(slot < 15 || slot > 17);  // a voice set brings no casting lines: those would win
}

TEST_CASE("cast chant: who stays silent") {
  ChantSkip why;
  CHECK(Chant(6, 1, 5, 4, false, false, &why).empty());  // neither (cranium rats, Nordom)
  CHECK(why == ChantSkip::Gender);
  CHECK(Chant(6, 1, 1, 3, false, false, &why).empty());  // "other": no S chant either
  CHECK(why == ChantSkip::Gender);
  CHECK(Chant(6, 1, 0, kGenderMale, false, false, &why).empty());  // no casting time: the engine plays none
  CHECK(why == ChantSkip::NoCastingTime);
  CHECK(Chant(0, 1, 5, kGenderMale, false, false, &why).empty());
  CHECK(why == ChantSkip::NoSchool);
  CHECK(Chant(6, 1, 5, kGenderMale, true, false, &why).empty());  // a main character: never
  CHECK(why == ChantSkip::MainCharacter);
  CHECK(Chant(6, 1, 5, kGenderMale, false, true, &why).empty());  // Ravel, Trias: their own casting lines win
  CHECK(why == ChantSkip::OwnVoice);
  CHECK(Chant(0, 1, 0, 4, true, true, &why).empty());  // the main-character rule comes first, whatever else holds
  CHECK(why == ChantSkip::MainCharacter);
}

TEST_CASE("cast chant: the main characters by script name") {
  for (const char* s : {"Nameless", "Morte", "MorteF", "Dakkon", "DakkonF", "Annah", "AnnahF", "Grace", "GraceF",
                        "Nordom", "NordomF", "Ignus", "IgnusF", "Vhail", "VhailF", "dakkon"})
    CHECK_MSG(MainCharacter(s, false), s);
  for (const char* s : {"None", "", "Ravel", "Trias", "MorteX", "Morte2", "Gracious", "Annahs", "Spell_Rat"})
    CHECK_MSG(!MainCharacter(s, false), s);
  CHECK(MainCharacter("None", true));  // the Nameless One's live CRE is "None": Player1
}

TEST_CASE("cast chant: a creature's own casting lines") {
  const int32_t none[3] = {-1, 0, -1}, ravel[3] = {-1, 58961, 58962}, one[3] = {0, 0, 7};
  CHECK(!OwnCastVoice(none));
  CHECK(OwnCastVoice(ravel));  // RAVEL.CRE 0xE0: RAV059B, RAV060B
  CHECK(OwnCastVoice(one));
}

TEST_CASE("cast chant: it stops when the spell goes off or the cast ends") {
  ChantWatch w;
  w.exists = w.alive = true;
  w.action = w.start_action = 31;
  CHECK(ChantStopFor(w) == ChantStop::Keep);
  w.in_progress = true;
  CHECK(ChantStopFor(w) == ChantStop::Keep);
  w.was_in_progress = true;
  w.in_progress = false;  // DoAction / SetCurrAction cleared SpellPST's flag
  CHECK(ChantStopFor(w) == ChantStop::Interrupted);
  w.in_progress = true;
  w.released = true;  // ApplyCastingEffectPost
  CHECK(ChantStopFor(w) == ChantStop::Released);
  w.released = false;
  w.action = 0;  // ClearAI (a turn end, a stun)
  CHECK(ChantStopFor(w) == ChantStop::ActionChanged);
  w.action = 31;
  w.alive = false;
  CHECK(ChantStopFor(w) == ChantStop::Dead);
  w.exists = false;
  CHECK(ChantStopFor(w) == ChantStop::Gone);
}

TEST_CASE("cast chant: a made character has a man's or a woman's chant for short casts too") {
  char out[9];
  ChantAsk a;
  a.school = 6, a.casting_time = 1, a.gender = kGenderFemale, a.made = true;
  CHECK(ChantFor(a, out) == ChantSkip::None && std::string(out) == "PFCHFM06");  // Magic Missile
  a.gender = kGenderMale, a.caster_type = kCasterPriest, a.casting_time = 2;
  CHECK(ChantFor(a, out) == ChantSkip::None && std::string(out) == "PFCHMP06");
  a.made = false;
  CHECK(ChantFor(a, out) == ChantSkip::None && std::string(out) == "PFCHSP06");
}
