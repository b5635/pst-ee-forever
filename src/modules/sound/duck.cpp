// SPDX-License-Identifier: GPL-2.0-or-later
// [sound] duck: while a voice line plays, the music and the area's background sounds go down by `duck` percent and come back
// up a moment after the last line. Voice lines are the mixer's voices on NARRATIO (0: examine, journal, bestiary, quest,
// item, spell and biography readings, the read-aloud panel) and, while a dialogue is on screen, on the dialogue channel (7; in a
// fight the engine plays creatures' cries there, which lower nothing). Background sounds are the
// voices on the SNDCHANN.2DA rows named AMB.. whose CSound still owns them (the area's ambients); the music is every OpenAL
// source that streams. We only scale each source's volume (AL_GAIN) and give the engine's own back when the voice ends.
// No engine code is changed: with duck=0 nothing is touched.
#include "modules/sound/duck.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <vector>

#include "core/gameres.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/tick.h"
#include "engine/dialog.h"
#include "engine/lua.h"
#include "engine/sound.h"
#include "modules/dev/lua_bridge.h"
#include "modules/sound/duck_logic.h"
#include "platform/platform.h"

namespace pstf::sound {
namespace {

constexpr uint32_t kHighestSource = 1024;  // source numbers looked at for the music (256 sources at most on Windows)
constexpr uint64_t kMusicLookMs = 500;     // how often the music's source is looked for again while lowered

int g_percent = 0;
Ducker g_d;
uint64_t g_last = 0;
std::vector<int> g_ambient_channels;
bool g_channels_read = false;
std::map<uint32_t, GainTrack> g_tracks;  // sources lowered now, by OpenAL number
std::vector<uint32_t> g_music;
uint64_t g_music_look = 0;
struct Stats {
  int voices = 0, ambients = 0, music = 0;  // on the last tick
  uint64_t times = 0;                       // times lowered so far
  int no_music_logs = 3, logs = 40;
} g_s;

GameRes& Res() {
  static GameRes res(plat::GameDir().wstring());
  return res;
}

void ReadChannels() {
  g_channels_read = true;
  const std::vector<uint8_t> t = Res().Read("SNDCHANN", kRes2da);
  g_ambient_channels = AmbientChannels(std::string(t.begin(), t.end()));
  std::string list;
  for (int c : g_ambient_channels) list += (list.empty() ? "" : ", ") + std::to_string(c);
  if (g_ambient_channels.empty()) Log("sound: duck: SNDCHANN.2DA has no AMB.. row (%zu bytes): background sounds stay as they are", t.size());
  else Log("sound: duck: background sounds are the channels %s (SNDCHANN.2DA)", list.c_str());
}

bool Ambient(int channel) {
  return std::find(g_ambient_channels.begin(), g_ambient_channels.end(), channel) != g_ambient_channels.end();
}

// The engine's own volume back on every source we lowered, unless the engine has set it again since (that stands).
void Restore() {
  for (const auto& [source, t] : g_tracks) {
    const float is = engine::SourceGain(source);
    if (is >= 0 && std::fabs(is - t.set) <= 0.002f) engine::SetSourceGain(source, t.base);
  }
  g_tracks.clear();
}

void Tick(uint64_t) {
  const uint64_t now = plat::TickMs();
  const double ms = g_last ? static_cast<double>(now - g_last) : 0.0;
  g_last = now;
  if (g_percent == 0 && g_d.Resting() && g_tracks.empty()) return;  // off: nothing is read or touched
  std::vector<engine::MixerVoice> voices;
  engine::ListVoices(&voices);
  const bool in_dialogue = engine::DialogActive();
  int heard = 0, channel = -1;
  for (const engine::MixerVoice& v : voices)
    if (LowersMusic(v.channel, in_dialogue) && v.playing) ++heard, channel = v.channel;
  g_s.voices = heard;
  const bool was_resting = g_d.Resting();
  g_d.Step(heard > 0, g_percent, ms);
  if (g_d.Resting()) {
    if (!was_resting && g_s.logs > 0) {
      --g_s.logs;
      Log("sound: duck: back to full volume (%d background sounds, %d music sources were lowered)", g_s.ambients, g_s.music);
    }
    Restore();
    g_s.ambients = g_s.music = 0;
    return;
  }
  if (was_resting) {
    ++g_s.times;
    if (g_s.logs > 0) {
      --g_s.logs;
      Log("sound: duck: a voice on channel %d, music and background sounds go down to %d %%", channel,
          static_cast<int>(DuckFloor(g_percent) * 100 + 0.5f));
    }
  }
  if (!g_channels_read) ReadChannels();
  std::vector<uint32_t> lower;
  for (const engine::MixerVoice& v : voices)
    if (v.source && Ambient(v.channel)) lower.push_back(v.source);
  g_s.ambients = static_cast<int>(lower.size());
  if (was_resting || now - g_music_look >= kMusicLookMs) {
    engine::StreamingSources(kHighestSource, &g_music);
    g_music_look = now;
    if (g_music.empty() && was_resting && g_s.no_music_logs > 0) {
      --g_s.no_music_logs;
      Log("sound: duck: no music playing (no OpenAL source 1..%u streams)", kHighestSource);
    }
  } else {
    g_music.erase(std::remove_if(g_music.begin(), g_music.end(), [](uint32_t s) { return !engine::SourceStreams(s); }), g_music.end());
  }
  g_s.music = static_cast<int>(g_music.size());
  lower.insert(lower.end(), g_music.begin(), g_music.end());
  // A sound that ended is forgotten without a write: the engine may already have given its number to a new sound.
  for (auto it = g_tracks.begin(); it != g_tracks.end();)
    it = std::find(lower.begin(), lower.end(), it->first) == lower.end() ? g_tracks.erase(it) : std::next(it);
  for (const uint32_t source : lower) {
    const float is = engine::SourceGain(source);
    if (is >= 0) engine::SetSourceGain(source, DuckedGain(&g_tracks[source], is, g_d.level));
  }
}

void Live(std::string_view id, int v) {
  g_percent = std::clamp(v, 0, 100);
  Log("sound: %.*s = %d", static_cast<int>(id.size()), id.data(), g_percent);
}

// Probe: PSTF_Duck([percent]) -> percent, level music and background sounds play at now (1 = full), voice lines playing,
// background sounds lowered now, music sources lowered now, background channels known, times lowered so far, then the first
// music source's volume now and the engine's own volume for it (-1 = no music). percent sets [sound] duck as the options
// do (0 = the toggle check: nothing goes down).
int __cdecl LuaDuck(engine::LuaState* L) {
  if (engine::LuaTop(L) >= 1) Live("sound.duck", static_cast<int>(engine::LuaNumberArg(L, 1, kDuckDefault)));
  float music_now = -1, music_base = -1;
  if (!g_music.empty()) {
    music_now = music_base = engine::SourceGain(g_music[0]);
    if (const auto it = g_tracks.find(g_music[0]); it != g_tracks.end()) music_base = it->second.base;
  }
  const double v[] = {double(g_percent), double(g_d.level), double(g_s.voices), double(g_s.ambients), double(g_s.music),
                      double(g_ambient_channels.size()), double(g_s.times), double(music_now), double(music_base)};
  for (double x : v) engine::LuaPushNumber(L, x);
  return 9;
}

}  // namespace

float AmbientDuck() { return g_d.level; }

void InstallDuck(const IniMap& ini) {
  dev::AddLuaFunction("PSTF_Duck", &LuaDuck);
  g_percent = std::clamp(IniInt(ini, "sound.duck", 0), 0, 100);
  RegisterLive("sound.duck", &Live);
  if (!AddTickHandler(&Tick, "sound duck")) {
    Log("sound: the frame tick is missing; duck off");
    return;
  }
  Log("sound: duck=%d (music and background sounds at %d %% while a voice line plays)", g_percent,
      static_cast<int>(DuckFloor(g_percent) * 100 + 0.5f));
}

}  // namespace pstf::sound
