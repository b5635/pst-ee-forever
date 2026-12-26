// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] cast_chants: casters speak BG2's spell chants while they cast (rules: cast_chant.h). Never the main
// characters, never a creature with casting lines of its own.
// The chant starts with the engine's own casting effects and stops when the spell goes off, the cast is cut short,
// or the caster dies or leaves; one chant per caster at a time.
#include "modules/sound/cast_chants.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/cast_sound.h"
#include "engine/lua.h"
#include "engine/party.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/sound/cast_chant.h"

namespace pstf::sound {
namespace {

struct Chant {
  int32_t id = -1;
  uint64_t area = 0;
  char res[9] = {};
  char spell[9] = {};
  engine::SoundHandle h;
  uint16_t start_action = 0;
  bool was_in_progress = false;
  bool released = false;
  bool far = false;      // another PC's caster: that PC says when it stops
  bool checked = false;  // looked at once by the tick (the action it casts with is read then)
};

bool g_installed = false;
bool g_on = false;
std::vector<Chant> g_chants;
// probe counts
int g_casts = 0, g_played = 0, g_failed = 0, g_skips[6] = {};
int g_stops[7] = {};
std::string g_last;  // "id spell chant" of the last chant played
int g_logs = 400;    // cast log lines left (one per cast; a long session stays readable)

std::string Who(int32_t id) {
  const std::string n = engine::ScriptName(id);
  char b[64];
  std::snprintf(b, sizeof b, "%X (%s)", static_cast<unsigned>(id), n.empty() ? "?" : n.c_str());
  return b;
}

// The main characters: by script name, Player1 (the Nameless One's live CRE is "None"), or any party member (the party
// holds only them and the characters players made, who do chant).
bool IsMain(int32_t id) {
  const std::vector<int32_t> p = engine::PartyIds();
  return NeverChants(engine::ScriptName(id).c_str(), std::find(p.begin(), p.end(), id) != p.end());
}

// Multiplayer: the engine starts a cast on the PC that runs the caster. chant "" = it stopped.
void Tell(int32_t id, const char* chant, const char* spell) {
  net::NetWriter w(net::NetMsg::Chant);
  w.Id(net::IdOf(id)), w.Str(chant), w.Str(spell);
  net::Send(w.Bytes());
}

void Stop(Chant& c, ChantStop why) {
  if (!c.far) Tell(c.id, "", "");
  engine::StopSound(c.h);
  ++g_stops[static_cast<int>(why)];
  if (g_logs > 0) {
    --g_logs;
    Log("sound: %s chant %s (%s) stopped: %s", Who(c.id).c_str(), c.res, c.spell, ChantStopName(why));
  }
}

bool OnCastStart(const engine::CastStart& c, char chant[9]) {
  // a new cast replaces the caster's running chant
  for (auto it = g_chants.begin(); it != g_chants.end(); ++it)
    if (it->id == c.id) {
      Stop(*it, ChantStop::Replaced);
      g_chants.erase(it);
      break;
    }
  if (!g_on) return false;
  ++g_casts;
  ChantAsk a;
  a.school = ChantSchool(c.spell, c.graphic);
  a.caster_type = c.caster_type;
  a.casting_time = c.casting_time;
  a.gender = c.gender;
  a.main_character = IsMain(c.id);
  a.own_voice = OwnCastVoice(c.voices);
  a.made = MadeCharacter(engine::ScriptName(c.id).c_str());
  const ChantSkip skip = ChantFor(a, chant);
  if (skip != ChantSkip::None) {
    ++g_skips[static_cast<int>(skip)];
    if (g_logs > 0 && skip != ChantSkip::MainCharacter) {
      --g_logs;
      Log("sound: %s casts %s (graphic %d, type %d, casting time %d, gender %d): no chant, %s", Who(c.id).c_str(),
          c.spell, c.graphic, c.caster_type, c.casting_time, c.gender, ChantSkipName(skip));
    }
    return false;
  }
  return true;
}

void OnCastPlayed(const engine::CastStart& cs, const char* chant, const engine::SoundHandle& h, uint32_t ms) {
  const int32_t id = cs.id;
  engine::SpriteInfo s;
  const bool known = engine::GetSprite(id, &s);
  if (!ms) {
    ++g_failed;
    if (g_logs > 0) {
      --g_logs;
      Log("sound: %s chant %s did not play (no such WAV in override, or no voice free)", Who(id).c_str(), chant);
    }
    return;
  }
  ++g_played;
  Tell(id, chant, cs.spell);
  Chant c;
  c.id = id;
  c.area = known ? s.area : 0;
  std::snprintf(c.res, sizeof c.res, "%s", chant);
  std::snprintf(c.spell, sizeof c.spell, "%s", cs.spell);
  c.h = h;
  g_chants.push_back(c);
  char b[64];
  std::snprintf(b, sizeof b, "%X %s %s", static_cast<unsigned>(id), c.spell, chant);
  g_last = b;
  if (g_logs > 0) {
    --g_logs;
    Log("sound: %s casts %s: chant %s (%u ms)", Who(id).c_str(), c.spell, chant, ms);
  }
}

void FarChant(int32_t, net::NetReader& r) {
  const int32_t id = net::Local(r.Id());
  const std::string chant = r.Str(), spell = r.Str();
  engine::SpriteInfo s;
  if (!r.Done() || !engine::GetSprite(id, &s)) return;
  for (size_t i = 0; i < g_chants.size(); ++i)
    if (g_chants[i].id == id) {
      Stop(g_chants[i], chant.empty() ? ChantStop::Released : ChantStop::Replaced);
      g_chants.erase(g_chants.begin() + i);
      break;
    }
  if (!g_on || chant.compare(0, 4, "PFCH") != 0 || chant.size() > 8 || spell.size() > 8) return;
  Chant c;
  c.id = id, c.area = s.area, c.far = true;
  std::snprintf(c.res, sizeof c.res, "%s", chant.c_str());
  std::snprintf(c.spell, sizeof c.spell, "%s", spell.c_str());
  const int xyz[3] = {s.x, s.y, 0};
  if (!engine::PlaySoundFileAt(chant.c_str(), sym::kChannelCasting, s.area, xyz, &c.h)) return;
  ++g_played;
  g_chants.push_back(c);
  Log("sound: %s casts %s on another PC: chant %s", Who(id).c_str(), c.spell, c.res);
}

void OnCastReleased(int32_t id) {
  for (Chant& c : g_chants)
    if (c.id == id) c.released = true;
}

void Tick(uint64_t) {
  for (size_t i = 0; i < g_chants.size();) {
    Chant& c = g_chants[i];
    if (!engine::SoundOwned(c.h)) {  // it played to its end; the mixer has the source for something else
      g_chants.erase(g_chants.begin() + i);
      continue;
    }
    engine::SpriteInfo s;
    ChantWatch w;
    w.exists = engine::GetSprite(c.id, &s) && s.area == c.area;
    w.alive = w.exists && s.alive;
    w.released = c.released;
    if (c.far) {
      if (w.exists && w.alive) {
        ++i;
        continue;
      }
      Stop(c, ChantStop::Gone);
      g_chants.erase(g_chants.begin() + i);
      continue;
    }
    int32_t in_progress = 0;
    w.in_progress = engine::CastState(c.id, &in_progress, nullptr) && in_progress != 0;
    if (!c.checked) {  // the first look: the action it casts with (Spell, SpellPoint, ForceSpell...)
      c.checked = true;
      c.start_action = s.action;
    }
    w.action = s.action;
    w.start_action = c.start_action;
    w.was_in_progress = c.was_in_progress;
    c.was_in_progress = c.was_in_progress || w.in_progress;
    const ChantStop why = ChantStopFor(w);
    if (why == ChantStop::Keep) {
      ++i;
      continue;
    }
    Stop(c, why);
    g_chants.erase(g_chants.begin() + i);
  }
}

void StopAll(ChantStop why) {
  for (Chant& c : g_chants) Stop(c, why);
  g_chants.clear();
}

bool ChantPart() {  // the engine's cast hooks, the first time chants are on
  if (g_installed) return true;
  if (!engine::InstallCastHooks(&OnCastStart, &OnCastPlayed, &OnCastReleased)) return false;
  g_installed = true;
  net::On(net::NetMsg::Chant, &FarChant);
  AddTickHandler(&Tick, "cast chants", [](uint64_t) { StopAll(ChantStop::Gone); });
  return true;
}

void LiveChants(std::string_view id, int v) {
  const bool ok = !v || ChantPart();
  g_on = v && ok;
  if (!ok) LiveFailed();
  if (!g_on) StopAll(ChantStop::Replaced);
  Log("sound: %.*s = %d (chants %s)", static_cast<int>(id.size()), id.data(), v, g_on ? "on" : "off");
}

// Probe: PSTF_CastChants([on[, quiet]]) (on -1 = leave it) -> on, installed, casts seen, chants played, did not play,
// skipped (no school, no casting time, neither male nor female, main character, own casting lines), stopped (gone, dead, went off, new cast,
// cut short, other action), playing now, last "id spell chant".
int __cdecl LuaCastChants(engine::LuaState* L) {
  const int on = engine::LuaTop(L) >= 1 ? static_cast<int>(engine::LuaNumberArg(L, 1, -1)) : -1;
  const bool quiet = engine::LuaNumberArg(L, 2, 0) != 0;
  if (on >= 0) g_on = on != 0;
  const double v[] = {g_on ? 1.0 : 0.0, g_installed ? 1.0 : 0.0, double(g_casts), double(g_played),
                      double(g_failed), double(g_skips[1]), double(g_skips[2]), double(g_skips[3]), double(g_skips[4]),
                      double(g_skips[5]),
                      double(g_stops[1]), double(g_stops[2]), double(g_stops[3]), double(g_stops[4]),
                      double(g_stops[5]), double(g_stops[6]), double(g_chants.size())};
  for (double x : v) engine::LuaPushNumber(L, x);
  engine::LuaPushString(L, g_last.c_str());
  if (!quiet)
    Log("lua: PSTF_CastChants -> on %d installed %d casts %d played %d failed %d skips %d/%d/%d/%d/%d stops "
      "%d/%d/%d/%d/%d/%d playing %zu last '%s'", g_on, g_installed, g_casts, g_played, g_failed, g_skips[1],
      g_skips[2], g_skips[3], g_skips[4], g_skips[5], g_stops[1], g_stops[2], g_stops[3], g_stops[4], g_stops[5], g_stops[6],
      g_chants.size(), g_last.c_str());
  return 18;
}

// Probe: PSTF_ChantFor(resref, graphic, type, casting time, gender[, script name[, own voice]]) -> the chant the rules
// give ("" = none), the reason. Pure: plays nothing.
int __cdecl LuaChantFor(engine::LuaState* L) {
  const std::string res = engine::LuaStringArg(L, 1);
  ChantAsk a;
  a.school = ChantSchool(res.c_str(), static_cast<int>(engine::LuaNumberArg(L, 2, 0)));
  a.caster_type = static_cast<int>(engine::LuaNumberArg(L, 3, 1));
  a.casting_time = static_cast<int>(engine::LuaNumberArg(L, 4, 5));
  a.gender = static_cast<int>(engine::LuaNumberArg(L, 5, 1));
  a.main_character = MainCharacter(engine::LuaStringArg(L, 6).c_str(), false);
  a.made = MadeCharacter(engine::LuaStringArg(L, 6).c_str());
  a.own_voice = engine::LuaNumberArg(L, 7, 0) != 0;
  char out[9];
  const ChantSkip s = ChantFor(a, out);
  engine::LuaPushString(L, out);
  engine::LuaPushString(L, ChantSkipName(s));
  return 2;
}

// Probe: PSTF_ChantCasters() -> "id:gender:main;..." for every live creature in the party's area (test staging: who
// can chant). gender = GENDER.IDS (1 male, 2 female); main = a main character (never chants).
int __cdecl LuaChantCasters(engine::LuaState* L) {
  const std::vector<int32_t> party = engine::PartyIds();
  engine::SpriteInfo lead;
  const bool have = !party.empty() && engine::GetSprite(party[0], &lead);
  std::string out;
  for (const auto& s : engine::AllSprites()) {
    if (!s.alive || (have && s.area != lead.area)) continue;
    char b[48];
    std::snprintf(b, sizeof b, "%d:%d:%d;", s.id, engine::SpriteGender(s.id),
                  IsMain(s.id) ? 1 : 0);
    out += b;
  }
  engine::LuaPushString(L, out.c_str());
  return 1;
}

}  // namespace

void InstallCastChants(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_ChantFor", &LuaChantFor);
  dev::AddLuaFunction("PSTF_ChantCasters", &LuaChantCasters);
  dev::AddLuaFunction("PSTF_CastChants", &LuaCastChants);
  g_on = IniInt(ini, "sound.cast_chants", 1) != 0;
  RegisterLive("sound.cast_chants", &LiveChants);
  if (!g_on) {
    Log("sound: cast_chants 0: casters chant as in vanilla PST (not at all)");
    return;
  }
  if (!ChantPart()) {
    Log("sound: ApplyCastingEffect differs from the manifest; cast_chants off");
    g_on = false;
    return;
  }
  Log("sound: spell chants on (BG2's CHA_ chants as PFCH*.WAV, %zu spells mapped; never the main characters or a "
      "creature with casting lines of its own)", sizeof(kChantTable) / sizeof(kChantTable[0]));
}

}  // namespace pstf::sound
