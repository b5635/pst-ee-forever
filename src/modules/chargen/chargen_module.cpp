// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker: fills in a creature file (chargen_cre.h) in an override folder of our own, then the engine does the
// rest: CreateCreature by the leader, JoinParty by the new one. In between we give it its name text and read nothing else.
// In multiplayer the host announces the character first (chargen_rules.h Announcement): each guest writes the same file and
// gives the creature the same name when it turns up. A guest's own character, or a guest's change on the Customize screen, is asked
// of the host in a chat line (Ask, kCustomAskMark): the host's game makes it and announces it as its own.
#include "modules/chargen/chargen_module.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "core/gameres.h"
#include "core/log.h"
#include "core/text.h"
#include "core/text_en.h"
#include "core/tick.h"
#include "engine/hires_tiles.h"
#include "engine/lua.h"
#include "engine/combat.h"
#include "engine/dialog.h"
#include "engine/menu.h"
#include "engine/own_text.h"
#include "engine/party.h"
#include "engine/reach.h"
#include "engine/regions.h"
#include "engine/sound.h"
#include "engine/symbols.h"
#include "engine/sprites.h"
#include "engine/world.h"
#include "modules/chargen/chargen_body.h"
#include "modules/chargen/chargen_cre.h"
#include "modules/chargen/chargen_menu.h"
#include "modules/chargen/chargen_screens.h"
#include "modules/dev/lua_bridge.h"
#include "modules/mp/mp_module.h"
#include "modules/net/net_bus.h"

namespace pstf::chargen {
namespace {

constexpr uint32_t kGiveUpTicks = 150;  // world ticks a step may take (10 s at 15 a second)

constexpr uint64_t kAnnounceMs = 500;   // the chat line gets this much of a lead over the creature

enum class Step { Idle, Announced, Spawning, Joining };

struct VoiceLine {
  std::string text, file;
};

struct Guest {  // announced by the host, not seen here yet
  std::string script, name;
  uint32_t since;
};

struct State {
  bool waiting = false;      // a character made at the main menu, for the next game
  uint64_t quiet_since = 0;  // ms, 0 = not quiet
  std::vector<Race> races, all;  // the ones whose bodies are here; every row
  std::wstring dir;  // the override folder with the creature files
  std::wstring art;  // the folder with the heroes' pictures
  std::array<bool, kCreFiles> used{};  // files this session has had a character in
  std::vector<Guest> guests;
  uint64_t due = 0;    // when the creature follows the announcement
  std::string spawn;   // the action that makes it
  Step step = Step::Idle;
  std::string name, script, last = "none";
  int32_t id = -1;
  uint32_t since = 0;
  int made = 0;
  std::unique_ptr<GameRes> res;
  std::array<bool, kHeroCount> hero{};       // the ones whose art is here
  bool heroes = false;                       // any of them
  std::map<std::string, std::string> codes;  // ITM -> its animation code
  std::map<int, VoiceLine> lines;            // voice * 100 + slot
  engine::SoundHandle sample;                // what the creation screen plays
  int samples = 0;
  bool own_text = false;
  bool gear = false;  // [dev] starting_gear
  std::array<std::array<bool, kBodies>, kHeroCount> drawn{};  // sets with pictures, own or leather's: the engine crashes on one without
  std::array<std::array<bool, kBodies>, kHeroCount> own{};    // sets with pictures of their own
  int bodies = 0;                            // sets changed so far
  std::map<int32_t, int> motion;             // the heroes' sequence last tick
  int cries = 0;                             // hurt and dying lines played
  std::string cry;                           // the last one's file
  std::array<uint32_t, kClasses> xp{};       // experience of kStartLevel per class (XPLEVEL.2DA)
  int customized = 0;                        // Customize screen changes so far
} g;

std::wstring GameDir() {
  wchar_t exe[MAX_PATH] = {};
  const std::wstring p(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
  return p.substr(0, p.find_last_of(L'\\'));
}

bool WriteOurs(const std::string& name, const void* bytes, size_t n) {
  std::lock_guard<std::mutex> turn(engine::EngineFileMutex());
  std::ofstream f(g.dir + std::wstring(name.begin(), name.end()), std::ios::binary | std::ios::trunc);
  f.write(static_cast<const char*>(bytes), static_cast<std::streamsize>(n));
  f.close();
  return !f.fail();
}
bool WriteCre(int n, const std::vector<uint8_t>& cre) { return WriteOurs(CreName(n) + ".CRE", cre.data(), cre.size()); }

// data/voicesets as voicesets.tsv lists it: set, slot, file, text.
void ReadVoices(const std::wstring& game) {
  std::ifstream f(game + L"\\pst_forever\\assets\\voicesets\\voicesets.tsv", std::ios::binary);
  std::string row;
  while (std::getline(f, row)) {
    while (!row.empty() && row.back() == '\r') row.pop_back();
    std::array<std::string, 4> c;
    std::istringstream in(row);
    for (std::string& x : c) std::getline(in, x, '\t');
    for (int v = 0; v < kVoiceCount; ++v)
      if (c[0] == kVoices[v] && c[2].size() > 4) g.lines[v * kSoundSlots + std::atoi(c[1].c_str())] = {c[3], c[2].substr(0, c[2].size() - 4)};
  }
  Log("chargen: %u spoken lines of the voice sets%s", static_cast<unsigned>(g.lines.size()), g.lines.empty() ? ": no voices to choose from" : "");
}

// A line nobody has the file of is an empty text, not the engine's "Invalid".
engine::OwnText OurText(uint32_t number) {
  if (const uint32_t n = number - kVoiceText; n < kVoiceCount * kSoundSlots) {
    const auto it = g.lines.find(static_cast<int>(n));
    if (it == g.lines.end()) return {""};
    return {it->second.text.c_str(), it->second.file.c_str()};
  }
  return {nullptr};
}

// The animation code of an ITM (0x22, two letters), "" for none.
const std::string& CodeOf(const std::string& itm) {
  const auto it = g.codes.find(itm);
  if (it != g.codes.end()) return it->second;
  const std::vector<uint8_t> f = itm.empty() ? std::vector<uint8_t>() : g.res->Read(itm, kResItm);
  std::string c;
  if (f.size() > 0x24 && f[0x22] > ' ') c.assign(reinterpret_cast<const char*>(&f[0x22]), 2);
  return g.codes[itm] = c;
}

// The engine picks the Nameless One's set by his weapon in EquipWeapon (win 140392810), for his own ids only. Ours by weapon
// too, with the engine's own animation change (opcode 53, permanent: the save keeps it).
void DressHeroes() {
  if (!g.heroes) return;
  for (int32_t id : engine::PartyIds()) {
    const int now = BodyOf(engine::SpriteAnimId(id)), hero = HeroOf(now);
    if (hero < 0) continue;
    std::string weapon;
    int ability = 0;
    engine::SelectedWeapon(id, &weapon, &ability);
    const int want = BodyFor(hero, CodeOf(weapon));
    if (want == now || !g.drawn[hero][want - kHeroes[hero].first]) continue;
    engine::EffectSpec e;
    e.opcode = 53;
    e.param1 = 0xF000 + want;
    e.param2 = 2;
    e.timing = 1;
    const bool ok = engine::ApplyEffect(id, id, e);
    ++g.bodies;
    if (g.bodies < 60)
      Log("chargen: %s holds %s: set %s -> %s%s", engine::OwnName(id).c_str(), weapon.empty() ? "nothing" : weapon.c_str(), BodyLetters(now).c_str(), BodyLetters(want).c_str(), ok ? "" : " REFUSED");
  }
}

// A PST body plays its own cry of pain (its INI's hitsound), the voice set's is never asked for. Ours has none, so the character's
// voice does it, from where he stands.
void CryOut() {
  if (!g.heroes) return;
  for (int32_t id : engine::PartyIds()) {
    if (HeroOf(BodyOf(engine::SpriteAnimId(id))) < 0) continue;
    const int now = engine::SpriteSequence(id);
    const auto was = g.motion.emplace(id, now).first;
    const int slot = CrySlot(was->second, now);
    was->second = now;
    if (slot < 0) continue;
    const auto line = g.lines.find(static_cast<int>(engine::VoiceRef(id, slot) - kVoiceText));
    engine::SpriteInfo s;
    if (line == g.lines.end() || !engine::GetSprite(id, &s)) continue;
    const int at[3] = {s.x, s.y, 0};
    engine::SoundHandle h;
    const uint32_t ms = engine::PlaySoundFileAt(line->second.file.c_str(), sym::kChannelCasting, s.area, at, &h);
    g.cry = line->second.file;
    if (++g.cries < 60)
      Log("chargen: %s %s: %s (%u ms)", engine::OwnName(id).c_str(), slot == 18 ? "is hurt" : "dies", g.cry.c_str(), static_cast<unsigned>(ms));
  }
}

uint32_t Now() {
  uint32_t t = 0;
  bool running = false;
  engine::WorldTime(&t, &running);
  return t;
}

void Say(const std::string& text) {
  engine::LuaDoString(("Infinity_DisplayString(" + LuaText(text) + ")").c_str());
}

void Finish(bool ok, const char* what) {
  g.last = ok ? "joined" : std::string("failed: ") + what;
  Log("chargen: %s (%s, id %X): %s", g.name.c_str(), g.script.c_str(), static_cast<unsigned>(g.id), g.last.c_str());
  Say(ok ? Txf(T::cg_joined, {g.name}) : Txf(T::cg_failed, {g.name}));
  g.step = Step::Idle;
  g.made += ok;
}

void NameGuests(uint32_t now) {
  if (g.guests.empty()) return;
  const auto sprites = engine::AllSprites();
  for (size_t i = 0; i < g.guests.size();) {
    const Guest& w = g.guests[i];
    const auto s = std::find_if(sprites.begin(), sprites.end(),
                                [&](const auto& x) { return _stricmp(engine::ScriptName(x.id).c_str(), w.script.c_str()) == 0; });
    const bool here = s != sprites.end();
    if (here)
      Log("chargen: %s is here (id %X), name %s", w.name.c_str(), static_cast<unsigned>(s->id),
          engine::SetOwnName(s->id, w.name) ? "set" : "NOT set");
    else if (now >= w.since && now - w.since <= kGiveUpTicks) {
      ++i;
      continue;
    } else
      Log("chargen: %s was announced but never came", w.name.c_str());
    g.guests.erase(g.guests.begin() + static_cast<ptrdiff_t>(i));
  }
}

void Spawn() {
  const auto party = engine::PartyIds();
  g.since = Now();
  g.step = Step::Spawning;
  if (party.empty() || !engine::EvalAs(party[0], g.spawn)) Finish(false, "CreateCreature was refused");
}

// The character made at the main menu comes in once a game is under way: two seconds of the world running, no dialogue, no fight and
// no cutscene (a new game begins with both).
void Arrive() {
  if (!g.waiting) return;
  uint32_t t = 0;
  bool running = false;
  const bool quiet = engine::WorldTime(&t, &running) && running && !engine::PartyIds().empty() && !engine::DialogActive() && !engine::CutsceneMode() &&
                     engine::VisibleBattleCounter() <= 0;
  const uint64_t ms = GetTickCount64();
  if (!quiet) g.quiet_since = 0;
  else if (!g.quiet_since) g.quiet_since = ms;
  if (!quiet || ms - g.quiet_since < 2000 || g.step != Step::Idle) return;
  g.waiting = false;
  Log("chargen: a game is running: the character made at the main menu comes in");
  engine::LuaDoString("pstfCgArrive()");
}

void Tick(uint64_t) {
  const uint32_t now = Now();
  Arrive();
  NameGuests(now);
  DressHeroes();
  CryOut();
  if (g.step == Step::Idle) return;
  if (g.step == Step::Announced) {
    if (GetTickCount64() >= g.due) Spawn();
    return;
  }
  if (now < g.since) {  // another game was loaded: its party is not the one we were adding to
    Log("chargen: %s: dropped, another game was loaded", g.name.c_str());
    g.last = "dropped";
    g.step = Step::Idle;
    return;
  }
  if (g.step == Step::Spawning) {
    for (const auto& s : engine::AllSprites()) {
      if (_stricmp(engine::ScriptName(s.id).c_str(), g.script.c_str()) != 0) continue;
      g.id = s.id;
      if (!engine::SetOwnName(g.id, g.name)) return Finish(false, "its name could not be set");
      if (!engine::EvalAs(g.id, "JoinParty()")) return Finish(false, "JoinParty was refused");
      Log("chargen: %s is here (id %X) and joins", g.name.c_str(), static_cast<unsigned>(g.id));
      g.step = Step::Joining;
      g.since = now;
      return;
    }
  } else {
    const auto party = engine::PartyIds();
    if (std::find(party.begin(), party.end(), g.id) != party.end()) return Finish(true, "");
  }
  if (now - g.since > kGiveUpTicks) Finish(false, g.step == Step::Spawning ? "it did not appear" : "it did not join");
}

std::string ScriptOf(uint32_t number) {
  char t[32];
  std::snprintf(t, sizeof t, "%s%08X", kScriptPrefix, static_cast<unsigned>(number));
  return t;
}

// A face from 1 as PSTF_CgCreate counts: the companions' are always there, a hero's only with the art.
bool FaceHere(int face) { return face >= 1 && (face <= kCompanionFaces || (face <= kFaceCount && g.hero[face - kCompanionFaces - 1])); }

// The choices alone, as the screens make them: "" = within the rules, otherwise the text key of the reason.
const char* Valid(const std::string& race, int cls, int face, const std::string& typed, const Build& build) {
  const auto r = std::find_if(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == race; });
  if (r == g.races.end() || cls < 1 || cls > kClasses || !FaceHere(face)) return "too_many";
  static std::string why;
  why = Problem(build, *r);
  if (!why.empty()) return why.c_str();
  return CleanName(typed).empty() ? "no_name" : "";
}

// The engine is in battle in the area on screen (a turn-based fight keeps its battle counter up): nobody new comes in then.
bool InFight() { return engine::VisibleBattleCounter() > 0; }

// "" = on its way, otherwise the text key of the reason.
const char* Create(const std::string& race, int cls, int face, const std::string& typed, const Build& build, bool announce,
                   std::string* line) {
  if (g.step != Step::Idle) return "busy";
  if (InFight()) return "in_fight";
  if (const char* why = Valid(race, cls, face, typed, build); *why) return why;
  const auto r = std::find_if(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == race; });
  const std::string name = CleanName(typed);
  const auto party = engine::PartyIds();
  if (party.empty() || static_cast<int>(party.size()) >= engine::Party().limit) return "party_full";
  engine::SpriteInfo at;
  if (!engine::GetSprite(party[0], &at)) return "busy";
  Announcement a;
  a.script = static_cast<uint32_t>(GetTickCount64());
  a.race = race;
  a.name = name;
  a.face = face;
  a.build = build;
  g.name = name;
  g.script = ScriptOf(a.script);
  g.id = -1;
  // Not always the first free one: a guest may have read that file in an earlier game of its session.
  int n = static_cast<int>((a.script * 2654435761u) >> 24) % kCreFiles, tries = 0;
  while (tries < kCreFiles && g.used[n]) n = (n + 1) % kCreFiles, ++tries;
  if (tries == kCreFiles) {
    Finish(false, "all creature files of this session are used; restart the game");
    return "";
  }
  g.used[n] = true;
  a.file = n;
  const uint32_t xp = g.xp[static_cast<int>(build.cls)];
  if (!WriteCre(n, BuildCre(*r, build, kFaces[face - 1], g.script, xp, g.gear))) {
    Finish(false, "the creature file could not be written");
    return "";
  }
  g.spawn = std::string("CreateCreature(\"") + CreName(n) + "\",[" + std::to_string(at.x + 40) + "." + std::to_string(at.y) + "],0)";
  g.last = "on the way";
  std::string spells;
  for (const auto& k : build.known) spells += (spells.empty() ? "knows " : ",") + k;
  for (size_t i = 0; i < build.memorised.size(); ++i) spells += (i ? "," : (spells.empty() ? "memorised " : ", memorised ")) + build.memorised[i];
  Log("chargen: %s: %s, class %d, face %s, abilities over 9 %d,%d,%d,%d,%d,%d, strength 18/%d, voice %d, level %d (%u XP), thief %d,%d,%d,%d%s%s, script name %s, file %s%s",
      name.c_str(), race.c_str(), cls, kFaces[face - 1].code, build.bought[0], build.bought[1], build.bought[2], build.bought[3],
      build.bought[4], build.bought[5], build.extra, build.voice, kStartLevel, static_cast<unsigned>(xp), build.thief[0], build.thief[1], build.thief[2],
      build.thief[3], spells.empty() ? "" : ", ", spells.c_str(), g.script.c_str(), CreName(n).c_str(), announce ? ", announced to the other players" : "");
  if (announce) {
    *line = Announce(a);
    g.due = GetTickCount64() + kAnnounceMs;
    g.step = Step::Announced;
  } else
    Spawn();
  return "";
}

bool Ours(int32_t id) {
  return _strnicmp(engine::ScriptName(id).c_str(), kScriptPrefix, sizeof(kScriptPrefix) - 1) == 0;
}

// Customize: a new appearance (a hero the screen offers; "" = as it is) and voice set (1..9; 0 = as it is) for one of our characters.
// "" = done, otherwise the text key of the reason.
const char* Customize(int32_t id, const std::string& race, int voice) {
  if (!Ours(id)) return "not_ours";
  if (voice < 0 || voice > kVoiceCount || (voice && g.lines.empty())) return "custom_failed";
  const auto r = std::find_if(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == race; });
  const int hero = race.empty() || r == g.races.end() ? -1 : HeroNamed(race);
  if (!race.empty() && (hero < 0 || !g.hero[hero])) return "custom_failed";
  const std::string who = engine::OwnName(id);
  const int was_body = BodyOf(engine::SpriteAnimId(id)), was_voice = VoiceOf(engine::VoiceRef(id, kVoiceSlots[0]));
  bool ok = true;
  if (hero >= 0) {
    // the set that goes with their weapon, as DressHeroes picks it; their first set (always drawn) if that one is not
    std::string weapon;
    int ability = 0;
    engine::SelectedWeapon(id, &weapon, &ability);
    int want = BodyFor(hero, CodeOf(weapon));
    if (!g.drawn[hero][want - kHeroes[hero].first]) want = kHeroes[hero].first;
    engine::EffectSpec e;
    e.opcode = 53;
    e.param1 = 0xF000 + want;
    e.param2 = 2;
    e.timing = 1;
    const Face& face = kFaces[FaceOfHero(hero) - 1];
    ok = engine::ApplyEffect(id, id, e) && ok;
    ok = engine::SetPortraits(id, std::string("AMP") + face.code, std::string("WMP") + face.code) && ok;
    ok = engine::SetGender(id, static_cast<uint8_t>(r->gender)) && ok;
  }
  if (voice) {
    for (int slot : kVoiceSlots) ok = engine::SetVoiceRef(id, slot, kVoiceText + (voice - 1) * kSoundSlots + slot) && ok;
    ok = engine::ReloadVoice(id) && ok;
  }
  ++g.customized;
  Log("chargen: %s (id %X) customized: look %s -> %s, voice %d -> %d%s", who.c_str(), static_cast<unsigned>(id),
      HeroOf(was_body) >= 0 ? BodyLetters(was_body).c_str() : std::to_string(was_body).c_str(), race.empty() ? "as it was" : race.c_str(), was_voice,
      voice ? voice : was_voice, ok ? "" : " (a change was REFUSED)");
  return ok ? "" : "custom_failed";
}

Customization FindsBy(int32_t id, const std::string& race, int voice) {
  const std::string script = engine::ScriptName(id);
  Customization c;
  c.script = static_cast<uint32_t>(std::strtoul(script.c_str() + (std::min)(script.size(), sizeof(kScriptPrefix) - 1), nullptr, 16));
  c.race = race;
  c.voice = voice;
  return c;
}

int32_t ByScript(const std::string& script) {
  for (const auto& x : engine::AllSprites())
    if (_stricmp(engine::ScriptName(x.id).c_str(), script.c_str()) == 0) return x.id;
  return -1;
}

// What Receive hands back: a line the host has to send now ("" = none).
struct Reply {
  std::string line, name, why;  // why: a guest's character the host could not make, the reason's text key
};

// A line from another player's game (NetMsg::Chargen, never in the chat). Every player: another player's new character is written into the same file here; a change from the Customize screen is
// made here too. The host also takes the guests' asks: makes their character and announces it, makes their change and passes it on.
Reply Receive(const std::string& line, bool hosting) {
  Reply out;
  if (line.find(kAskMark) != std::string::npos) {
    if (!hosting) return out;
    Announcement a;
    if (!ReadAsk(line, &a)) return Log("chargen: a guest's character that does not read: ignored"), out;
    std::string said;
    const char* why = Create(a.race, static_cast<int>(a.build.cls) + 1, a.face, a.name, a.build, true, &said);
    Log("chargen: a guest asks for %s (%s): %s", a.name.c_str(), a.race.c_str(), *why ? why : "on the way");
    out.line = said, out.name = a.name, out.why = why;
    return out;
  }
  if (line.find(kCustomAskMark) != std::string::npos) {
    if (!hosting) return out;
    Customization c;
    if (!ReadCustom(line, &c, kCustomAskMark)) return Log("chargen: a guest's Customize line that does not read: ignored"), out;
    const std::string script = ScriptOf(c.script);
    const int32_t id = ByScript(script);
    if (id < 0) return Log("chargen: a guest customized %s, who is not here", script.c_str()), out;
    const char* why = Customize(id, c.race, g.lines.empty() ? 0 : c.voice);
    Log("chargen: a guest customized %s: %s", script.c_str(), *why ? why : "done, passed on");
    if (!*why) out.line = AnnounceCustom(c);
    return out;
  }
  if (line.find(kCustomMark) != std::string::npos) {
    if (hosting) return out;  // the host made it before it sent the line
    Customization c;
    if (!ReadCustom(line, &c)) return Log("chargen: a Customize line that does not read: ignored"), out;
    const std::string script = ScriptOf(c.script);
    const int32_t id = ByScript(script);
    if (id < 0) return Log("chargen: the host customized %s, who is not here", script.c_str()), out;
    const bool shown = c.race.empty() || std::any_of(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == c.race; });
    const char* why = Customize(id, shown ? c.race : "", g.lines.empty() ? 0 : c.voice);
    Log("chargen: the host customized %s: %s%s", script.c_str(), *why ? why : "done here too", shown ? "" : " (that body is not here: look kept)");
    return out;
  }
  if (line.find(kAnnounceMark) == std::string::npos || hosting) return out;  // the host's own announcement
  Announcement a;
  if (!ReadAnnouncement(line, kCreFiles, &a)) return Log("chargen: an announcement that does not read: ignored"), out;
  const std::string script = ScriptOf(a.script);
  if (script == g.script) return out;  // our own
  const auto r = std::find_if(g.all.begin(), g.all.end(), [&](const Race& x) { return x.id == a.race; });
  if (r == g.all.end() || !Problem(a.build, *r).empty()) return Log("chargen: an announcement outside the rules: ignored"), out;
  Race body = *r;
  const bool shown = std::any_of(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == a.race; });
  if (!shown) body.anim = g.races[0].anim;  // its mod is not installed here: another body, all else the same
  if (!FaceHere(a.face)) a.face = 1;
  const bool ok = WriteCre(a.file, BuildCre(body, a.build, kFaces[a.face - 1], script, g.xp[static_cast<int>(a.build.cls)], g.gear));
  Log("chargen: the host makes %s: %s%s, class %d, face %s, script name %s, file %s %s%s", a.name.c_str(), a.race.c_str(),
      shown ? "" : " (no such body here, another shown)", static_cast<int>(a.build.cls) + 1, kFaces[a.face - 1].code, script.c_str(),
      CreName(a.file).c_str(), ok ? "written" : "NOT written",
      g.used[a.file] ? "; this session has read that file before, so the old character may show" : "");
  g.used[a.file] = true;
  g.guests.push_back({script, a.name, Now()});
  return out;
}

// A list of words from one Lua argument, split at commas ("" = none).
std::vector<std::string> Words(const std::string& s) {
  std::vector<std::string> out;
  std::istringstream in(s);
  for (std::string w; std::getline(in, w, ',');)
    if (!w.empty()) out.push_back(w);
  return out;
}

// PSTF_CgCreate(race id, class 1..4, face 1..16, name, str, dex, con, int, wis, cha over 9 (at least 21 together)[, other players: 1[, alignment 1..9,
// five stars, voice 0..9[, thief points "locks,pockets,traps,stealth", known spells "SPWI107,..", memorised spells "SPWI107,.."[, the 18/xx 0..100]]]])
// (what is left out is spent for you) -> "" or the reason's text key, the chat line that has to go to the other players now ("" = none).
Build BuildArgs(engine::LuaState* L) {
  Build b;
  const int cls = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  if (cls >= 1 && cls <= kClasses) b.cls = static_cast<Class>(cls - 1);
  for (int a = 0; a < kAbilities; ++a) b.bought[a] = static_cast<int>(engine::LuaNumberArg(L, 5 + a, 0));
  const int align = static_cast<int>(engine::LuaNumberArg(L, 12, 0));
  const std::string thief = engine::LuaStringArg(L, 19);
  b.extra = std::clamp(static_cast<int>(engine::LuaNumberArg(L, 22, 0)), 0, kExtraMost);
  if (align) {
    b.align = align - 1;
    for (int i = 0; i < kSkills; ++i) b.stars[i] = static_cast<int>(engine::LuaNumberArg(L, 13 + i, 0));
    b.voice = std::clamp(static_cast<int>(engine::LuaNumberArg(L, 18, 0)), 0, kVoiceCount);
  } else {
    FillStars(&b);
  }
  if (!thief.empty()) {
    const auto w = Words(thief);
    for (int i = 0; i < kThiefSkills && i < static_cast<int>(w.size()); ++i) b.thief[i] = std::atoi(w[i].c_str());
    b.known = Words(engine::LuaStringArg(L, 20));
    b.memorised = Words(engine::LuaStringArg(L, 21));
  } else {
    FillThief(&b);
    const std::string race = engine::LuaStringArg(L, 1);
    const auto r = std::find_if(g.all.begin(), g.all.end(), [&](const Race& x) { return x.id == race; });
    if (r != g.all.end()) FillSpells(&b, *r);
  }
  return b;
}

int __cdecl LuaCreate(engine::LuaState* L) {
  const Build b = BuildArgs(L);
  std::string line;
  const char* why = Create(engine::LuaStringArg(L, 1), static_cast<int>(engine::LuaNumberArg(L, 2, 0)), static_cast<int>(engine::LuaNumberArg(L, 3, 0)),
                           engine::LuaStringArg(L, 4), b, engine::LuaNumberArg(L, 11, 0) != 0, &line);
  if (*why) Log("chargen: not made: %s", why);
  engine::LuaPushString(L, why);
  engine::LuaPushString(L, line.c_str());
  return 2;
}

// PSTF_CgAsk(the same as PSTF_CgCreate): a guest's character, checked here -> "" or the reason's text key, the chat line that asks the
// host for it (the host's game makes every creature).
int __cdecl LuaAsk(engine::LuaState* L) {
  Announcement a;
  a.build = BuildArgs(L);
  a.race = engine::LuaStringArg(L, 1);
  a.face = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  a.name = CleanName(engine::LuaStringArg(L, 4));
  const char* why = InFight() ? "in_fight" : Valid(a.race, static_cast<int>(engine::LuaNumberArg(L, 2, 0)), a.face, a.name, a.build);
  const std::string line = *why ? "" : Ask(a);
  Log("chargen: %s asked of the host: %s", a.name.c_str(), *why ? why : "sent");
  engine::LuaPushString(L, why);
  engine::LuaPushString(L, line.c_str());
  return 2;
}

// PSTF_CgVoice(voice 1..9): one of its lines, the next one each time; anything else only stops the last. -> the file played.
int __cdecl LuaVoice(engine::LuaState* L) {
  static constexpr int kSamples[] = {26, 27, 28, 32, 33, 34};
  const int v = static_cast<int>(engine::LuaNumberArg(L, 1, 0));
  engine::StopSound(g.sample);
  g.sample = {};
  const auto it = v < 1 || v > kVoiceCount ? g.lines.end() : g.lines.find((v - 1) * kSoundSlots + kSamples[g.samples++ % 6]);
  const std::string file = it == g.lines.end() ? "" : it->second.file;
  if (!file.empty()) {
    const uint32_t ms = engine::PlaySoundFileHandle(file.c_str(), sym::kChannelGui, &g.sample);
    Log("chargen: voice sample %s (%u ms)", file.c_str(), static_cast<unsigned>(ms));
  }
  engine::LuaPushString(L, file.c_str());
  return 1;
}

// The other players' games get the line without a word in the chat.
void SendLine(const std::string& line) {
  if (!net::Send(net::PackLong(net::NetMsg::Chargen, line))) Log("chargen: nobody to send the line to");
}
void OnLine(int32_t, net::NetReader& r) {
  std::string line;
  if (!net::ReadLong(r, &line)) return;
  const Reply said = Receive(line, net::Role() == net::NetRole::Host);
  if (!said.why.empty())
    engine::LuaDoString(("Infinity_DisplayString(pstfTx('cg.ask_failed', " + engine::LuaQuote(said.name) + ") .. ' ' .. pstfTx('cg." + said.why + "'))").c_str());
  if (!said.line.empty()) SendLine(said.line);
}
// PSTF_CgSend(line): the line PSTF_CgCreate, CgAsk, CgCustomize or CgCustomAsk gave, to the other players.
int __cdecl LuaSend(engine::LuaState* L) {
  SendLine(engine::LuaStringArg(L, 1));
  return 0;
}

// PSTF_CgOurs(id) -> 1 for one of our characters (0 otherwise), its look (the race id of a hero the screen offers, "" for another body)
// and voice set (1..9, 0 = none). The record screen asks it every frame for its Customize button.
int __cdecl LuaOurs(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const bool ours = id >= 0 && Ours(id);
  std::string race;
  int voice = 0;
  if (ours) {
    const int hero = HeroOf(BodyOf(engine::SpriteAnimId(id)));
    if (hero >= 0 && g.hero[hero]) race = kHeroes[hero].id;
    voice = VoiceOf(engine::VoiceRef(id, kVoiceSlots[0]));
  }
  engine::LuaPushNumber(L, ours ? 1 : 0);
  engine::LuaPushString(L, race.c_str());
  engine::LuaPushNumber(L, voice);
  return 3;
}

// PSTF_CgCustomize(id, race id or "", voice 0..9) -> "" or the reason's text key, the chat line for the other players ("" = none).
int __cdecl LuaCustomize(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string race = engine::LuaStringArg(L, 2);
  const int voice = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  const char* why = Customize(id, race, voice);
  const std::string line = *why ? "" : AnnounceCustom(FindsBy(id, race, voice));
  if (*why) Log("chargen: not customized: %s", why);
  engine::LuaPushString(L, why);
  engine::LuaPushString(L, line.c_str());
  return 2;
}

// PSTF_CgCustomAsk(id, race id or "", voice 0..9): a guest's change, checked here and made by the host -> "" or the reason's text key,
// the chat line that asks the host for it.
int __cdecl LuaCustomAsk(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const std::string race = engine::LuaStringArg(L, 2);
  const int voice = static_cast<int>(engine::LuaNumberArg(L, 3, 0));
  const bool offered = race.empty() || std::any_of(g.races.begin(), g.races.end(), [&](const Race& x) {
    return x.id == race && HeroNamed(race) >= 0 && g.hero[HeroNamed(race)];
  });
  const char* why = id < 0 || !Ours(id) ? "not_ours" : !offered || voice < 0 || voice > kVoiceCount || (voice && g.lines.empty()) ? "custom_failed" : "";
  const std::string line = *why ? "" : AnnounceCustom(FindsBy(id, race, voice), kCustomAskMark);
  Log("chargen: %s: a change asked of the host: %s", engine::OwnName(id).c_str(), *why ? why : "sent");
  engine::LuaPushString(L, why);
  engine::LuaPushString(L, line.c_str());
  return 2;
}

// The inventory's paper doll goes with the face, as the record sheet does.
std::string PaperDoll(int32_t id) {
  if (HeroOf(BodyOf(engine::SpriteAnimId(id))) >= 0) return "";  // has one per set, as the Nameless One
  const std::string sheet = Ours(id) ? SheetFor(engine::LargePortrait(id)) : "";
  return sheet.size() > 3 ? sheet.substr(3) : "";
}

// PSTF_CgSheet(id, the engine's picture) -> the record screen picture: our characters show their face's.
int __cdecl LuaSheet(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  std::string pic = engine::LuaStringArg(L, 2);
  if (Ours(id))
    if (const std::string s = SheetFor(engine::LargePortrait(id)); !s.empty()) pic = s;
  engine::LuaPushString(L, pic.c_str());
  return 1;
}

// PSTF_CgSpells() -> "RES,level,name text,description text,icon;.." of the first and second level spells a new character can have that are
// in this game (kWizardSpells, kPriestSpells): the creation screen's lists.
int __cdecl LuaSpells(engine::LuaState* L) {
  static std::string list;
  if (list.empty() && g.res) {
    auto add = [&](const char* res) {
      const std::vector<uint8_t> f = g.res->Read(res, kResSpl);
      if (f.size() < 0x54 || std::memcmp(f.data(), "SPL ", 4) != 0) return;
      auto u32 = [&](size_t at) { return static_cast<uint32_t>(f[at] | f[at + 1] << 8 | f[at + 2] << 16 | static_cast<uint32_t>(f[at + 3]) << 24); };
      list += std::string(res) + "," + std::to_string(SpellLevel(res)) + "," + std::to_string(static_cast<int32_t>(u32(0x08))) + "," +
              std::to_string(static_cast<int32_t>(u32(0x50))) + ",";
      for (size_t at = 0x3A; at < 0x42 && f[at]; ++at) list += static_cast<char>(f[at]);
      list += ";";
    };
    for (const char* x : kWizardSpells) add(x);
    for (const char* x : kPriestSpells) add(x);
    Log("chargen: spells a new character can have: %s", list.c_str());
  }
  engine::LuaPushString(L, list.c_str());
  return 1;
}

// PSTF_CgRoll(class 1..4) -> str, dex, con, int, wis, cha, the 18/xx: a fresh roll for the Abilities screen.
int __cdecl LuaRoll(engine::LuaState* L) {
  static std::mt19937 rng{std::random_device{}()};
  const int cls = std::clamp(static_cast<int>(engine::LuaNumberArg(L, 1, 1)), 1, kClasses);
  const Rolled r = RollAbilities(static_cast<Class>(cls - 1), [](int n) { return std::uniform_int_distribution<int>(1, n)(rng); });
  for (int v : r.score) engine::LuaPushNumber(L, v);
  engine::LuaPushNumber(L, r.extra);
  return kAbilities + 1;
}

// PSTF_CgWait(1|0): a finished character waits for the next game, or no longer.
int __cdecl LuaFight(engine::LuaState* L) {  // PSTF_CgFight() -> 1 while there is a fight: no new character then
  engine::LuaPushNumber(L, InFight() ? 1 : 0);
  return 1;
}

int __cdecl LuaWait(engine::LuaState* L) {
  g.waiting = engine::LuaNumberArg(L, 1, 0) != 0;
  g.quiet_since = 0;
  Log("chargen: %s", g.waiting ? "made at the main menu: waits for a game" : "no longer waits for a game");
  return 0;
}

// PSTF_CgState([id]) -> last result, id of the last one, made so far, that creature's name text, large portrait and
// the file its bottom bar face is drawn from. Probe.
int __cdecl LuaState(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.id));
  engine::LuaPushString(L, g.last.c_str());
  engine::LuaPushNumber(L, g.id);
  engine::LuaPushNumber(L, g.made);
  engine::LuaPushString(L, engine::OwnName(id).c_str());
  engine::LuaPushString(L, engine::LargePortrait(id).c_str());
  engine::LuaPushString(L, engine::BarFace(id).c_str());
  return 6;
}

// PSTF_CgItems(id) -> "slot:ITM;.." of every slot, animation set, sets changed so far, cries of pain so far, the last one's file. Probe.
int __cdecl LuaItems(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.id));
  std::string s;
  for (int i = 0; i < 48; ++i)
    if (const std::string r = engine::ItemAt(id, i); !r.empty()) s += std::to_string(i) + ":" + r + ";";
  const int body = BodyOf(engine::SpriteAnimId(id));
  engine::LuaPushString(L, s.c_str());
  engine::LuaPushString(L, HeroOf(body) >= 0 ? BodyLetters(body).c_str() : std::to_string(body).c_str());
  engine::LuaPushNumber(L, g.bodies);
  engine::LuaPushNumber(L, g.cries);
  engine::LuaPushString(L, g.cry.c_str());
  return 5;
}

// The heroes: their animations, portraits and pictures in an override folder (if the player made them), and
// RESDATA.INI's new sections beside the creature files. One whose first set is not here is not offered.
void SetUpHeroes() {
  for (int h = 0; h < kHeroCount; ++h) {
    if (std::none_of(g.races.begin(), g.races.end(), [&](const Race& r) { return r.id == kHeroes[h].id; })) continue;
    g.hero[h] = g.heroes = true;
    int drawn = 0;
    for (int i = 0; i < kBodies; ++i) {
      const std::string bam = "DWLK" + BodyLetters(kHeroes[h].first + i) + "B.BAM";
      drawn += g.own[h][i] = GetFileAttributesW((g.art + std::wstring(bam.begin(), bam.end())).c_str()) != INVALID_FILE_ATTRIBUTES;
      g.drawn[h][i] = g.own[h][i] || g.own[h][i % 5];
    }
    if (drawn < kBodies)
      Log("chargen: %d of the %s's %d sets have sprites of their own: chain and plate without move in the leather ones", drawn, kHeroes[h].id, kBodies);
  }
  if (!g.heroes) return Log("chargen: no hero art in pst_forever\\assets\\chargen: none is offered");
  const std::vector<uint8_t> ini = g.res->Read("RESDATA", kResIni);
  bool ok = !ini.empty() && engine::ReachAvailable() && engine::EffectsAvailable() && g.own_text;
  if (ok) {
    const std::string all = WithBodies(std::string(ini.begin(), ini.end()));
    ok = WriteOurs("RESDATA.INI", all.data(), all.size());
  }
  const std::vector<uint8_t> races = g.res->Read("PSTCHAR", kRes2da);
  const std::string humans = WithHumans(std::string(races.begin(), races.end()));
  if (humans.empty() || !WriteOurs("PSTCHAR.2DA", humans.data(), humans.size())) Log("chargen: PSTCHAR.2DA not changed: the record sheet shows no race");
  for (int h = 0; h < kHeroCount; ++h)
    for (int i = 0; ok && i < kBodies; ++i) {
      const int section = kHeroes[h].first + i;
      const std::string set = BodyIni(section, g.own[h][i]);
      ok = WriteOurs(BodyIniName(section), set.data(), set.size());
    }
  for (const wchar_t* old : {L"PFBLEATH.ITM", L"PFBCHAIN.ITM", L"PFBPLATE.ITM"}) DeleteFileW((g.dir + old).c_str());  // armours we once made
  std::string here;
  for (int h = 0; h < kHeroCount; ++h)
    if (g.hero[h]) here += std::string(here.empty() ? "" : ", ") + kHeroes[h].id;
  if (!ok) {
    g.races.erase(std::remove_if(g.races.begin(), g.races.end(), [](const Race& r) { return HeroNamed(r.id) >= 0; }), g.races.end());
    g.hero.fill(false);
    g.heroes = false;
  }
  Log("chargen: heroes %s: %s", ok ? "here" : "off (RESDATA.INI or an engine function could not be set up)", here.c_str());
}

std::string Transform(const std::string& ui) {
  std::string why;
  ChargenEdit e = EditMenu(ui, &why);
  Log("chargen: button on the options screen %s, record screen picture %s, Customize %s", e.button ? "added" : "NOT added (menu differs)",
      e.sheet ? "ours for our characters" : "NOT changed (menu differs)",
      e.customize ? "in place of Biography for our characters" : ("NOT added (" + why + ")").c_str());
  return e.text;
}

}  // namespace

bool InstallChargen(const IniMap& ini) {
  if (!mp::Installed() || !IniBool(ini, "mp.character_maker", false)) {
    Log("chargen: character maker off");
    return false;
  }
  if (!engine::OwnNameAvailable() || !engine::LuaApiAvailable()) {
    Log("chargen: off: the engine's bytes differ from the manifest");
    return false;
  }
  g.gear = IniBool(ini, "dev.starting_gear", false);
  if (g.gear) Log("chargen: new characters start with weapons ([dev] starting_gear, for testing)");
  const std::wstring game = GameDir();
  std::ifstream f(game + L"\\pst_forever\\chargen\\races.tsv", std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  std::vector<std::string> bad;
  g.all = ParseRaces(ss.str(), &bad);
  for (const auto& b : bad) Log("chargen: races.tsv %s", b.c_str());
  g.res = std::make_unique<GameRes>(game);
  g.art = game + L"\\pst_forever\\assets\\chargen\\";
  g.races = Available(g.all, [&](const std::string& bam) {
    const std::wstring own = g.art + std::wstring(bam.begin(), bam.end()) + L".BAM";
    return GetFileAttributesW(own.c_str()) != INVALID_FILE_ATTRIBUTES || !g.res->Read(bam, kResBam).empty();
  });
  if (g.races.empty()) {
    Log("chargen: off: no races (pst_forever\\chargen\\races.tsv missing?)");
    return false;
  }
  // The engine lists its override folders' files at the start, so they are there before the first character is made. Files
  // of an earlier session stay: each is written again before it is used.
  CreateDirectoryW((game + L"\\pst_forever\\cache").c_str(), nullptr);
  CreateDirectoryW((game + L"\\pst_forever\\cache\\chargen").c_str(), nullptr);
  g.dir = game + L"\\pst_forever\\cache\\chargen\\";
  const std::vector<uint8_t> blank = BuildCre(g.races[0], Build{}, kFaces[0], kScriptPrefix);
  bool written = true;
  for (int n = 0; n < kCreFiles; ++n) {
    const std::string name = CreName(n) + ".CRE";
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (GetFileAttributesExW((g.dir + std::wstring(name.begin(), name.end())).c_str(), GetFileExInfoStandard, &d) &&
        !d.nFileSizeHigh && d.nFileSizeLow == kCreSize)
      continue;
    written &= WriteCre(n, blank);
  }
  {
    const std::vector<uint8_t> t = g.res->Read("XPLEVEL", kRes2da);
    int found = 0;
    g.xp = XpForLevel(std::string(t.begin(), t.end()), kStartLevel, &found);
    Log("chargen: new characters get the experience of level %d: fighter %u, thief %u, mage %u, priest %u (%d of 4 from XPLEVEL.2DA)", kStartLevel,
        static_cast<unsigned>(g.xp[0]), static_cast<unsigned>(g.xp[1]), static_cast<unsigned>(g.xp[2]), static_cast<unsigned>(g.xp[3]), found);
  }
  g.own_text = engine::InstallOwnText(&OurText);
  if (g.own_text) ReadVoices(game);
  if (!g.lines.empty()) engine::InstallHiresFolder("pstf_voicesets", "install:/pst_forever/assets/voicesets");
  SetUpHeroes();
  if (!engine::InstallHiresFolder("pstf_chargen_ui", "install:/pst_forever/assets/chargen_ui")) Log("chargen: the screens' art folder could not be added");
  if (g.heroes) engine::InstallHiresFolder("pstf_chargen_art", "install:/pst_forever/assets/chargen");
  if (!written || !engine::InstallHiresFolder("pstf_chargen", "install:/pst_forever/cache/chargen") || !engine::InstallMenuHook() ||
      !engine::InstallPaperDolls(&PaperDoll) || !AddTickHandler(&Tick, "chargen")) {
    Log("chargen: off: its creature file or a hook could not be set up");
    return false;
  }
  dev::AddLuaFunction("PSTF_CgCreate", &LuaCreate);
  dev::AddLuaFunction("PSTF_CgVoice", &LuaVoice);
  dev::AddLuaFunction("PSTF_CgSend", &LuaSend);
  net::On(net::NetMsg::Chargen, &OnLine);
  dev::AddLuaFunction("PSTF_CgSheet", &LuaSheet);
  dev::AddLuaFunction("PSTF_CgWait", &LuaWait);
  dev::AddLuaFunction("PSTF_CgFight", &LuaFight);
  dev::AddLuaFunction("PSTF_CgState", &LuaState);
  dev::AddLuaFunction("PSTF_CgItems", &LuaItems);
  dev::AddLuaFunction("PSTF_CgOurs", &LuaOurs);
  dev::AddLuaFunction("PSTF_CgCustomize", &LuaCustomize);
  dev::AddLuaFunction("PSTF_CgAsk", &LuaAsk);
  dev::AddLuaFunction("PSTF_CgCustomAsk", &LuaCustomAsk);
  dev::AddLuaFunction("PSTF_CgSpells", &LuaSpells);
  dev::AddLuaFunction("PSTF_CgRoll", &LuaRoll);
  engine::AddMenuTransform(&Transform);
  // The screen offers the heroes only; the other bodies stay for the host's own calls and the tests.
  std::vector<Race> offered;
  std::copy_if(g.races.begin(), g.races.end(), std::back_inserter(offered), [](const Race& r) { return HeroNamed(r.id) >= 0; });
  engine::AddMenuText(PanelMenu(offered, !g.lines.empty()));
  Log("chargen: character maker on, %u of %u races", static_cast<unsigned>(g.races.size()), static_cast<unsigned>(g.all.size()));
  return true;
}

}  // namespace pstf::chargen
