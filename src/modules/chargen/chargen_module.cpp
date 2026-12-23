// SPDX-License-Identifier: GPL-2.0-or-later
// Character maker: fills in a creature file (chargen_cre.h) in an override folder of our own, then the engine does the
// rest: CreateCreature by the leader, JoinParty by the new one. In between we give it its name text and read nothing else.
// In multiplayer the host announces the character first (chargen_rules.h Announcement): each guest writes the same file and
// gives the creature the same name when it turns up.
#include "modules/chargen/chargen_module.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <fstream>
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
#include "engine/menu.h"
#include "engine/party.h"
#include "engine/sprites.h"
#include "engine/world.h"
#include "modules/chargen/chargen_cre.h"
#include "modules/chargen/chargen_menu.h"
#include "modules/dev/lua_bridge.h"
#include "modules/mp/mp_module.h"

namespace pstf::chargen {
namespace {

constexpr uint32_t kGiveUpTicks = 150;  // world ticks a step may take (10 s at 15 a second)

constexpr uint64_t kAnnounceMs = 500;   // the chat line gets this much of a lead over the creature

enum class Step { Idle, Announced, Spawning, Joining };

struct Guest {  // announced by the host, not seen here yet
  std::string script, name;
  uint32_t since;
};

struct State {
  std::vector<Race> races, all;  // the ones whose bodies are here; every row
  std::wstring dir;  // the override folder with the creature files
  std::array<bool, kCreFiles> used{};  // files this session has had a character in
  std::vector<Guest> guests;
  uint64_t due = 0;    // when the creature follows the announcement
  std::string spawn;   // the action that makes it
  Step step = Step::Idle;
  std::string name, script, last = "none";
  int32_t id = -1;
  uint32_t since = 0;
  int made = 0;
} g;

std::wstring GameDir() {
  wchar_t exe[MAX_PATH] = {};
  const std::wstring p(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
  return p.substr(0, p.find_last_of(L'\\'));
}

bool WriteCre(int n, const std::vector<uint8_t>& cre) {
  std::lock_guard<std::mutex> turn(engine::EngineFileMutex());
  const std::string name = CreName(n) + ".CRE";
  std::ofstream f(g.dir + std::wstring(name.begin(), name.end()), std::ios::binary | std::ios::trunc);
  f.write(reinterpret_cast<const char*>(cre.data()), static_cast<std::streamsize>(cre.size()));
  f.close();
  return !f.fail();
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

void Tick(uint64_t) {
  const uint32_t now = Now();
  NameGuests(now);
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

// "" = on its way, otherwise the text key of the reason.
const char* Create(const std::string& race, int cls, int face, const std::string& typed, const Build& build, bool announce,
                   std::string* line) {
  if (g.step != Step::Idle) return "busy";
  const auto r = std::find_if(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == race; });
  if (r == g.races.end() || cls < 1 || cls > 3 || face < 1 || face > kFaceCount) return "too_many";
  static std::string why;
  why = Problem(build, *r);
  if (!why.empty()) return why.c_str();
  const std::string name = CleanName(typed);
  if (name.empty()) return "no_name";
  const auto party = engine::PartyIds();
  if (party.empty() || static_cast<int>(party.size()) >= engine::Party().max) return "party_full";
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
  if (!WriteCre(n, BuildCre(*r, build, kFaces[face - 1], g.script))) {
    Finish(false, "the creature file could not be written");
    return "";
  }
  g.spawn = std::string("CreateCreature(\"") + CreName(n) + "\",[" + std::to_string(at.x + 40) + "." + std::to_string(at.y) + "],0)";
  g.last = "on the way";
  Log("chargen: %s: %s, class %d, face %s, bought %d,%d,%d,%d,%d,%d, script name %s, file %s%s", name.c_str(), race.c_str(), cls,
      kFaces[face - 1].code, build.bought[0], build.bought[1], build.bought[2], build.bought[3], build.bought[4], build.bought[5],
      g.script.c_str(), CreName(n).c_str(), announce ? ", announced to the other players" : "");
  if (announce) {
    *line = Announce(a);
    g.due = GetTickCount64() + kAnnounceMs;
    g.step = Step::Announced;
  } else
    Spawn();
  return "";
}

// A chat line: another player's new character is written into the same file here.
void Receive(const std::string& line) {
  if (line.find(kAnnounceMark) == std::string::npos) return;
  Announcement a;
  if (!ReadAnnouncement(line, kCreFiles, &a)) return Log("chargen: an announcement that does not read: ignored");
  const std::string script = ScriptOf(a.script);
  if (script == g.script) return;  // our own
  const auto r = std::find_if(g.all.begin(), g.all.end(), [&](const Race& x) { return x.id == a.race; });
  if (r == g.all.end() || !Problem(a.build, *r).empty()) return Log("chargen: an announcement outside the rules: ignored");
  Race body = *r;
  const bool shown = std::any_of(g.races.begin(), g.races.end(), [&](const Race& x) { return x.id == a.race; });
  if (!shown) body.anim = g.races[0].anim;  // its mod is not installed here: another body, all else the same
  const bool ok = WriteCre(a.file, BuildCre(body, a.build, kFaces[a.face - 1], script));
  Log("chargen: the host makes %s: %s%s, class %d, face %s, script name %s, file %s %s%s", a.name.c_str(), a.race.c_str(),
      shown ? "" : " (no such body here, another shown)", static_cast<int>(a.build.cls) + 1, kFaces[a.face - 1].code, script.c_str(),
      CreName(a.file).c_str(), ok ? "written" : "NOT written",
      g.used[a.file] ? "; this session has read that file before, so the old character may show" : "");
  g.used[a.file] = true;
  g.guests.push_back({script, a.name, Now()});
}

// PSTF_CgCreate(race id, class 1..3, face 1..8, name, str, dex, con, int, wis, cha bought[, other players: 1]) -> "" or the
// reason's text key, the chat line that has to go to the other players now ("" = none).
int __cdecl LuaCreate(engine::LuaState* L) {
  Build b;
  const int cls = static_cast<int>(engine::LuaNumberArg(L, 2, 0));
  if (cls >= 1 && cls <= 3) b.cls = static_cast<Class>(cls - 1);
  for (int a = 0; a < kAbilities; ++a) b.bought[a] = static_cast<int>(engine::LuaNumberArg(L, 5 + a, 0));
  std::string line;
  const char* why = Create(engine::LuaStringArg(L, 1), cls, static_cast<int>(engine::LuaNumberArg(L, 3, 0)), engine::LuaStringArg(L, 4), b,
                           engine::LuaNumberArg(L, 11, 0) != 0, &line);
  if (*why) Log("chargen: not made: %s", why);
  engine::LuaPushString(L, why);
  engine::LuaPushString(L, line.c_str());
  return 2;
}

// PSTF_CgReceive(chat line): every line that comes in.
int __cdecl LuaReceive(engine::LuaState* L) {
  Receive(engine::LuaStringArg(L, 1));
  return 0;
}

bool Ours(int32_t id) {
  return _strnicmp(engine::ScriptName(id).c_str(), kScriptPrefix, sizeof(kScriptPrefix) - 1) == 0;
}

// The inventory's paper doll goes with the face, as the record sheet does.
std::string PaperDoll(int32_t id) {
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

// PSTF_CgState([id]) -> last result, id of the last one, made so far, that creature's name text and bar face. Probe.
int __cdecl LuaState(engine::LuaState* L) {
  const auto id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, g.id));
  engine::LuaPushString(L, g.last.c_str());
  engine::LuaPushNumber(L, g.id);
  engine::LuaPushNumber(L, g.made);
  engine::LuaPushString(L, engine::OwnName(id).c_str());
  engine::LuaPushString(L, engine::LargePortrait(id).c_str());
  return 5;
}

std::string Transform(const std::string& ui) {
  ChargenEdit e = EditMenu(ui);
  Log("chargen: button on the options screen %s, record screen picture %s", e.button ? "added" : "NOT added (menu differs)",
      e.sheet ? "ours for our characters" : "NOT changed (menu differs)");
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
  const std::wstring game = GameDir();
  std::ifstream f(game + L"\\pst_forever\\chargen\\races.tsv", std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  std::vector<std::string> bad;
  g.all = ParseRaces(ss.str(), &bad);
  for (const auto& b : bad) Log("chargen: races.tsv %s", b.c_str());
  GameRes res(game);
  g.races = Available(g.all, [&](const std::string& bam) { return !res.Read(bam, kResBam).empty(); });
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
  if (!written || !engine::InstallHiresFolder("pstf_chargen", "install:/pst_forever/cache/chargen") || !engine::InstallMenuHook() ||
      !engine::InstallPaperDolls(&PaperDoll) || !AddTickHandler(&Tick, "chargen")) {
    Log("chargen: off: its creature file or a hook could not be set up");
    return false;
  }
  dev::AddLuaFunction("PSTF_CgCreate", &LuaCreate);
  dev::AddLuaFunction("PSTF_CgReceive", &LuaReceive);
  dev::AddLuaFunction("PSTF_CgSheet", &LuaSheet);
  dev::AddLuaFunction("PSTF_CgState", &LuaState);
  engine::AddMenuTransform(&Transform);
  engine::AddMenuText(PanelMenu(g.races));
  Log("chargen: character maker on, %u of %u races", static_cast<unsigned>(g.races.size()), static_cast<unsigned>(g.all.size()));
  return true;
}

}  // namespace pstf::chargen
