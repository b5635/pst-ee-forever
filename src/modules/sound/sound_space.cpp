// SPDX-License-Identifier: GPL-2.0-or-later
// How an area sounds, the way other games seen from above do it (rules in space_logic.h):
//   [sound] screen_distance  loudness goes by the distance on the screen: what is in the picture is heard, zoomed out or not;
//   [sound] wall_muffle      a sound nobody of the party has in sight is dull: it comes through a wall or a closed door;
//   [sound] room_echo        the echo each area asks for in the game's own files, which the Enhanced Edition ignores.
// All three need OpenAL Soft (surround): the game's own OpenAL has no such filters.
#include "modules/sound/sound_space.h"

#include <map>
#include <memory>

#include "core/gameres.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/lua.h"
#include "engine/reach.h"
#include "engine/screens.h"
#include "engine/sound_space.h"
#include "engine/sprites.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/space_logic.h"
#include "modules/sound/surround.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

bool g_in = false;  // the hooks are in place
bool g_screen = false, g_walls = false;
int g_echo = 0;
float g_scale = 1;
int g_w = 0, g_h = 0;
std::string g_area;  // whose echo is on
int g_room = -1;
Echo g_now;
std::vector<Room> g_rooms;
bool g_rooms_read = false;

struct Wall {
  float amount = 0;
  bool blocked = false;
};
std::map<uint32_t, Wall> g_wall;  // by source
double g_last = 0, g_look = 0;
int g_muffled = 0;  // sounds that started or went behind a wall
int g_logs = 20;

// Behind a wall = no member of the party in this area sees the spot. Nobody here, or a spot at a member's own feet = open.
bool Blocked(int x, int y) {
  bool someone = false;
  const uint64_t area = engine::ReadView().area;
  for (const int32_t id : engine::PartyIds()) {
    engine::SpriteInfo s;
    if (!engine::GetSprite(id, &s) || s.area != area) continue;
    if (OwnSpot(x - s.x, y - s.y)) return false;  // their own voice: answering when selected or ordered
    someone = true;
    if (engine::SeesPoint(id, s.x, s.y, x, y, 4000)) return false;
  }
  return someone;
}

void Apply(uint32_t source, const Wall& w) {
  const Muffle m = MuffleFor(w.amount);
  engine::MuffleSound(source, m.gain, m.treble);
}

void NewSound(const engine::PlacedSound& s) {
  if (!engine::FiltersReady()) return;
  Wall w;
  w.blocked = g_walls && !s.own_range && Blocked(s.x, s.y);
  w.amount = w.blocked ? 1.0f : 0.0f;
  g_muffled += w.blocked;
  if (w.blocked && g_logs > 0) {
    --g_logs;
    Log("sound: a sound at %d,%d is behind a wall: nobody of the party sees that spot", s.x, s.y);
  }
  g_wall[s.source] = w;
  Apply(s.source, w);  // also sends it to the echo
}

void WallTick() {
  const double now = plat::NowMs();
  const float ms = static_cast<float>(now - g_last);
  g_last = now;
  const bool look = now - g_look > 150;  // walking past a corner, a door that opens
  if (look) g_look = now;
  std::map<uint32_t, Wall> keep;
  for (const engine::PlacedSound& s : engine::PlayingSounds()) {
    Wall w = g_wall[s.source];
    if (look) {
      const bool b = g_walls && !s.own_range && Blocked(s.x, s.y);
      g_muffled += b && !w.blocked;
      w.blocked = b;
    }
    const float to = MuffleStep(w.amount, w.blocked, ms);
    if (to != w.amount) {
      w.amount = to;
      Apply(s.source, w);
    }
    keep[s.source] = w;
  }
  g_wall.swap(keep);
}

GameRes& Res() {
  static GameRes res(plat::GameDir().wstring());
  return res;
}

void EchoFrom(const std::string& area) {
  if (!g_rooms_read) {
    g_rooms_read = true;
    const std::vector<uint8_t> t = Res().Read("REVERB", kRes2da);
    g_rooms = ParseRooms(std::string(t.begin(), t.end()));
  }
  g_area = area;
  g_room = RoomOf(Res().Read(area, kResAre));
  const bool known = g_room >= 0 && g_room < static_cast<int>(g_rooms.size());
  g_now = known ? EchoFor(g_rooms[g_room], g_echo) : Echo{};
  engine::SetEcho(g_now.gain, g_now.decay, g_now.treble);
  Log("sound: %s: echo %s, %.2f loud, %.1f s (room_echo=%d)", area.c_str(), known ? g_rooms[g_room].name.c_str() : "none",
      g_now.gain, g_now.decay, g_echo);
}

void Tick(uint64_t) {
  if (engine::ActiveScreen() == engine::Screen::World) {  // the map screen is the area zoomed far out: it keeps the last view
    const engine::ViewSize v = engine::ReadView();
    if (v.area) {
      const float s = g_screen ? ViewScale(v.w) : 1.0f;
      const int w = g_screen ? v.w : 0, h = g_screen ? v.h : 0;
      if (ScaleChanged(s, g_scale) || w != g_w || h != g_h) {
        if (ScaleChanged(s, g_scale)) g_scale = s;
        g_w = w, g_h = h;
        engine::SetHearing(g_scale, w, h);
      }
      if (v.name != g_area) EchoFrom(v.name);
    }
  }
  if (engine::FiltersReady()) WallTick();
}

void Live(std::string_view id, int v) {
  if (id == "sound.screen_distance") g_screen = v != 0;
  if (id == "sound.wall_muffle") g_walls = v != 0;
  if (id == "sound.room_echo") {
    g_echo = v;
    g_area.clear();  // the next tick sets it
  }
  Log("sound: %.*s = %d", static_cast<int>(id.size()), id.data(), v);
}

// Probe: PSTF_SoundSpace([screen_distance[, wall_muffle[, room_echo]]]) (-1 = leave it) -> hooks in, listener height, full volume
// within, heard within, filters ready, sounds muffled so far, muffled now, room number, echo volume, echo seconds, sounds placed.
int __cdecl LuaSpace(engine::LuaState* L) {
  static const char* const kIds[] = {"sound.screen_distance", "sound.wall_muffle", "sound.room_echo"};
  for (int i = 0; g_in && i < 3; ++i) {
    const int v = engine::LuaTop(L) > i ? static_cast<int>(engine::LuaNumberArg(L, i + 1, -1)) : -1;
    if (v >= 0) Live(kIds[i], v);
  }
  int behind = 0;
  for (const auto& [source, w] : g_wall) behind += w.blocked;
  const double v[] = {g_in ? 1.0 : 0.0, double(kEarHeight * g_scale), double(kNearDistance * g_scale), double(HeardWithin(768, g_w, g_h)),
                      engine::FiltersReady() ? 1.0 : 0.0, double(g_muffled), double(behind), double(g_room), double(g_now.gain),
                      double(g_now.decay), double(engine::Hearing().started)};
  for (double x : v) engine::LuaPushNumber(L, x);
  return 11;
}

// Probe: PSTF_SoundDry([on]) -> on, sounds with no place started, of them on a source that still had our filter or echo send,
// made dry, not relative to the listener, with a lowest gain above 0, with a highest gain other than 1, the volume the engine gave
// the last one, sounds whose source still had our zoomed full-volume distance (put back), sounds made flat (relative at the ear, no
// fall-off, no direction), placed sounds given their distance and direction back, and what the last placed sound plays with:
// full-volume distance, fall-off, at the ear (1) or a point of the map (0); last, how often the walls or the echo were put on a
// sound with no place while it played (must stay 0), looks at music that had a finished sound's numbers, filters put on music (must
// stay 0). on = 0: they play as the engine and the last sound left
// them (the A/B).
int __cdecl LuaDry(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) engine::SetDryUnplaced(engine::LuaNumberArg(L, 1, 1) != 0);
  const engine::DryStats d = engine::DryState();
  const double v[] = {d.on ? 1.0 : 0.0, double(d.unplaced), double(d.inherited), double(d.made_dry), double(d.not_relative),
                      double(d.low_gain), double(d.high_gain), double(d.last_gain), double(d.near_back), double(d.flattened),
                      double(d.unflattened), double(d.placed_near), double(d.placed_rolloff), d.placed_relative ? 1.0 : 0.0,
                      double(d.taken_for_placed), double(d.music_matched), double(d.music_filtered)};
  for (double x : v) engine::LuaPushNumber(L, x);
  return 17;
}

// Probe: PSTF_MusicSources() -> the music's OpenAL source and buffer now, its state (2 plays, 4 stopped), at the ear; then our list.
int __cdecl LuaMusic(engine::LuaState* L) {
  engine::LuaPushString(L, engine::StreamSources().c_str());
  return 1;
}

}  // namespace

void InstallSoundSpace(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_SoundSpace", &LuaSpace);
  dev::AddLuaFunction("PSTF_SoundDry", &LuaDry);
  dev::AddLuaFunction("PSTF_MusicSources", &LuaMusic);
  g_screen = IniInt(ini, "sound.screen_distance", 0) != 0;
  g_walls = IniInt(ini, "sound.wall_muffle", 0) != 0;
  g_echo = IniInt(ini, "sound.room_echo", 0);
  if (!SurroundOn()) {
    Log("sound: surround is off, so distances, walls and echo are the game's own");
    return;
  }
  if (!engine::InstallHearing() || !AddTickHandler(&Tick, "sound space")) {
    Log("sound: CSoundImp::Play or SetListenPosition differs from the manifest; screen_distance, wall_muffle, room_echo off");
    return;
  }
  g_in = true;
  engine::SetNewSound(&NewSound);
  for (const char* id : {"sound.screen_distance", "sound.wall_muffle", "sound.room_echo"}) RegisterLive(id, &Live);
  Log("sound: screen_distance=%d, wall_muffle=%d, room_echo=%d", g_screen, g_walls, g_echo);
}

}  // namespace pstf::sound
