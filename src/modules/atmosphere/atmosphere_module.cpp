// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/atmosphere/atmosphere_module.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>

#include "core/live_options.h"
#include "core/log.h"
#include "core/perf.h"
#include "core/tick.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/sound.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "engine/walls.h"
#include "engine/world.h"
#include "modules/atmosphere/particles.h"
#include "modules/atmosphere/rain_glsl.h"
#include "modules/dev/lua_bridge.h"
#include "modules/net/net_bus.h"
#include "modules/sound/duck.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::atmosphere {
namespace {

constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kFramebuffer = 0x8D40, kReadFramebuffer = 0x8CA8, kRgba = 0x1908, kRed = 0x1903,
                   kR8 = 0x8229, kUByte = 0x1401, kMinFilter = 0x2801, kMagFilter = 0x2800, kLinear = 0x2601,
                   kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F, kBlend = 0x0BE2, kSrcAlpha = 0x0302, kOneMinusSrcAlpha = 0x0303,
                   kFuncAdd = 0x8006, kQuads = 7, kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kCompileStatus = 0x8B81,
                   kLinkStatus = 0x8B82, kUnpackAlign = 0x0CF5, kUnpackRow = 0x0CF2;
constexpr int kMostDrops = 120;
constexpr const char* kRainSound = "PFRAIN";
constexpr int kRainChannel = 17;  // AMBIENTN, not positional (the PlaySound action's channel: lin ExecuteAction 197460 L1317)

struct Settings {
  bool haze = true, ground_fog = true, rain = true, volumetric = true, particles = true;
  float haze_strength = 1, ground_fog_strength = 1, rain_strength = 1, rain_sound = 0.7f, volumetric_light = 1, particles_strength = 1;
  int rain_chance = 35;
} g_set;

std::vector<AreaAir> g_table;
AreaAir g_area;
std::string g_wed;
bool g_entered = false;  // a new area: the weather is there at once
double g_seconds = 0;    // AirClock
uint64_t g_clock_ms = 0, g_frame_ms = 0;

// The weather over Sigil: what it is (the clock's, the host's or a test's) and what is shown of it.
Weather g_target, g_shown, g_heard;
uint64_t g_heard_ms = 0, g_said_ms = 0, g_moved_ms = 0;
float g_forced = -1, g_forced_wet = -1;
bool g_test = false;  // a scripted test runs: clear skies unless it asks, so its pictures and pixel counts stay the same
bool g_particles_asked = false;  // the same for the particles: a test gets them once it sets their switch
uint32_t g_sent = 0, g_got = 0;
int g_was = -1;  // log: 0 dry, 1 rain

Surface g_surface;
std::future<Surface> g_surface_ahead;
std::string g_surface_wed, g_ahead_wed;
bool g_surface_new = false;
WalkMap g_walk;
std::string g_walk_wed;
size_t g_walk_at = 0;  // cells read so far

bool g_ready = false, g_failed = false;
unsigned g_wet_prog = 0, g_drop_prog = 0, g_open_tex = 0;
struct WetUni {
  int scene, height, info, cov, air, open, map, origin, size, area, texel, have, weather, ambient, slant, mark, have_mark;
} g_wu;
struct DropUni {
  int height, info, air, map, origin, size, texel, have;
} g_du;
int g_drops = 0, g_splashes = 0, g_frames = 0;
double g_cost_ms = -1;
bool g_cost_req = false;

engine::SoundHandle g_sound;
float g_sound_base = -1, g_sound_set = -1, g_volume = 0;
uint64_t g_sound_try = 0;

unsigned Link(const engine::Gl& gl, const char* vs, const char* fs, const char* what) {
  const unsigned p = gl.CreateProgram();
  char text[1024] = {};
  int ok = 0;
  for (const auto& s : {std::pair<unsigned, const char*>{kVertexShader, vs}, {kFragmentShader, fs}}) {
    const unsigned id = gl.CreateShader(s.first);
    gl.ShaderSource(id, 1, &s.second, nullptr);
    gl.CompileShader(id);
    gl.GetShaderiv(id, kCompileStatus, &ok);
    if (!ok) {
      gl.GetShaderInfoLog(id, sizeof text - 1, nullptr, text);
      Log("atmosphere: %s shader: %s", what, text);
    }
    gl.AttachShader(p, id);
    gl.DeleteShader(id);
  }
  gl.LinkProgram(p);
  gl.GetProgramiv(p, kLinkStatus, &ok);
  if (ok) return p;
  gl.GetProgramInfoLog(p, sizeof text - 1, nullptr, text);
  Log("atmosphere: %s program: %s", what, text);
  return 0;
}

bool SetUp(const engine::Gl& gl) {
  if (g_ready || g_failed) return g_ready;
  g_failed = true;
  perf::Scope timed("rain GL set-up (shaders)");
  g_wet_prog = Link(gl, kWetVs, kWetFs, "wet ground");
  g_drop_prog = Link(gl, kDropVs, kDropFs, "rain drops");
  if (!g_wet_prog || !g_drop_prog) {
    Log("atmosphere: no rain, its shaders do not build");
    return false;
  }
  auto w = [&](const char* n) { return gl.GetUniformLocation(g_wet_prog, n); };
  auto d = [&](const char* n) { return gl.GetUniformLocation(g_drop_prog, n); };
  g_wu = {w("u_scene"), w("u_height"), w("u_info"), w("u_cov"), w("u_airLight"), w("u_open"), w("u_map"), w("u_vpOrigin"),
          w("u_vpSize"), w("u_area"), w("u_texel"), w("u_have"), w("u_weather"), w("u_ambient"), w("u_slant"),
          w("u_mark"), w("u_haveMark")};
  g_du = {d("u_height"), d("u_info"), d("u_airLight"), d("u_map"), d("u_vpOrigin"), d("u_vpSize"), d("u_texel"), d("u_have")};
  gl.GenTextures(1, &g_open_tex);
  gl.BindTexture(kTex2D, g_open_tex);
  gl.TexParameteri(kTex2D, kMinFilter, kLinear);
  gl.TexParameteri(kTex2D, kMagFilter, kLinear);
  gl.TexParameteri(kTex2D, kWrapS, kClampEdge);
  gl.TexParameteri(kTex2D, kWrapT, kClampEdge);
  g_failed = false;
  return g_ready = true;
}

// The walkable cells, a part of them per frame (a big area has 100000, each a call into the engine). True = all read.
bool ReadWalk(uint64_t area) {
  engine::CellCoster c;
  for (int32_t id : engine::PartyIds()) {
    c = engine::CosterFor(id);
    if (c.ok() && c.bitmap == area + sym::kOffAreaSearch) break;
    c = {};
  }
  if (!c.ok()) return false;
  if (g_walk_wed != g_wed || g_walk.w != c.width || g_walk.h != c.height) {
    g_walk_wed = g_wed;
    g_walk_at = 0;
    g_walk.w = c.width, g_walk.h = c.height;
    g_walk.ok.assign(size_t(c.width) * c.height, 0);
  }
  for (int k = 0; k < 8000 && g_walk_at < g_walk.ok.size(); ++k, ++g_walk_at)
    g_walk.ok[g_walk_at] = c.Walkable(int(g_walk_at % g_walk.w), int(g_walk_at / g_walk.w));
  return g_walk_at == g_walk.ok.size();
}

// The area's walkable floor under the open sky: worked out on a thread the first time an area is drawn in the wet.
void NeedSurface(const RainScene& s) {
  if (g_surface_wed == g_wed) return;
  if (g_surface_ahead.valid()) {
    if (g_surface_ahead.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    g_surface = g_surface_ahead.get();
    if (g_ahead_wed != g_wed) return;  // the party went on meanwhile
    g_surface_wed = g_wed;
    g_surface_new = true;
    Log("atmosphere: %s: %.0f %% of the map is walkable floor in the rain (%dx%d cells)", g_wed.c_str(), g_surface.OpenShare() * 100, g_surface.w, g_surface.h);
    return;
  }
  if (!s.height || s.height->empty() || !ReadWalk(s.area)) return;
  std::vector<Outline> shapes;
  for (engine::WallOutline& o : engine::WallOutlines(s.area)) shapes.push_back({!(o.flags & engine::kWallBaseline), std::move(o.pts)});
  auto map = std::make_shared<lighting::SceneMap>(*s.height);
  g_ahead_wed = g_wed;
  g_surface_ahead = std::async(std::launch::async, [map, shapes, walk = g_walk] { return BuildSurface(*map, shapes, walk); });
}

void FullView(const engine::Gl& gl) {
  gl.Begin(kQuads);
  gl.Vertex2f(-1, -1), gl.Vertex2f(1, -1), gl.Vertex2f(1, 1), gl.Vertex2f(-1, 1);
  gl.End();
}

void Drops(const engine::Gl& gl, const RainScene& s, float rain) {
  float x0, y0, x1, y1;
  lighting::ToArea(s.vm, 0, float(s.vh), &x0, &y0);
  lighting::ToArea(s.vm, float(s.vw), 0, &x1, &y1);
  if (y0 > y1) std::swap(y0, y1);
  const float cell = DropCell(x1 - x0, y1 - y0, kMostDrops), px = std::fabs(s.vm.ax);  // px = area px of one screen pixel
  g_drops = g_splashes = 0;
  gl.Begin(kQuads);
  for (int cy = int(std::floor(y0 / cell)); cy * cell < y1 + kFallPx; ++cy)
    for (int cx = int(std::floor((x0 - kFallPx * 0.12f) / cell)); cx * cell < x1 + kFallPx * 0.12f; ++cx) {
      const Drop d = DropAt(cx, cy, cell, g_seconds, rain);
      if (!d.on) continue;
      const float open = g_surface.empty() ? 1.0f : g_surface.Open(d.x, d.y), high = g_surface.Height(d.x, d.y);
      if (!g_surface.empty() && g_surface.Sheltered(d.x, d.y)) continue;  // the floor under an arch: nothing falls there
      const float foot = d.y + high;
      if (d.splash < 0) {
        // From (x, y) up along the slant: head at `above`, tail `len` further.
        const float len = 34.0f * d.size, half = std::max(0.55f * d.size, 0.75f * px);
        const float hy = d.y - d.above, ty = hy - len;
        if (hy < y0 || ty > y1) continue;
        const float hx = d.x - d.above * kSlant, tx = hx - len * kSlant;
        gl.Color4f(1, 1, 1, 0.30f);
        gl.TexCoord4f(-1, 1, foot, -1), gl.Vertex2f(hx - half, hy);
        gl.TexCoord4f(1, 1, foot, -1), gl.Vertex2f(hx + half, hy);
        gl.TexCoord4f(1, -1, foot, -1), gl.Vertex2f(tx + half, ty);
        gl.TexCoord4f(-1, -1, foot, -1), gl.Vertex2f(tx - half, ty);
        ++g_drops;
      } else if (open >= 0.3f) {
        const float r = 5.5f * d.size;
        gl.Color4f(1, 1, 1, 0.42f * open);
        gl.TexCoord4f(-1, -1, foot + r, d.splash), gl.Vertex2f(d.x - r, d.y + r * 0.65f);
        gl.TexCoord4f(1, -1, foot + r, d.splash), gl.Vertex2f(d.x + r, d.y + r * 0.65f);
        gl.TexCoord4f(1, 1, foot + r, d.splash), gl.Vertex2f(d.x + r, d.y - r * 1.35f);
        gl.TexCoord4f(-1, 1, foot + r, d.splash), gl.Vertex2f(d.x - r, d.y - r * 1.35f);
        ++g_splashes;
      }
    }
  gl.End();
}

void StopRainSound() {
  engine::StopSound(g_sound);
  g_sound = {};
  g_sound_base = g_sound_set = -1;
}

// The rain is heard while the world is on screen: a menu screen or a loading screen fades it out.
void SoundTick(uint64_t now, double seconds) {
  const bool there = now - g_frame_ms < 700;
  const float want = there && g_set.rain ? g_shown.rain * g_area.rain * g_set.rain_sound : 0.0f;
  const float step = float(std::min(seconds, 0.1)) * 0.8f;
  g_volume = want > g_volume ? std::min(want, g_volume + step) : std::max(want, g_volume - step);
  if (g_volume <= 0.001f) {
    if (g_sound.source) StopRainSound();
    return;
  }
  if (!engine::SoundAudible(g_sound)) {  // not yet, or the engine cleared its sounds (travel, a load)
    if (now - g_sound_try < 2000) return;
    g_sound_try = now;
    g_sound = {};
    if (!engine::PlaySoundFileHandle(kRainSound, kRainChannel, &g_sound) || !engine::LoopSound(g_sound)) {
      static int told = 0;
      if (told++ < 3) Log("atmosphere: %s.WAV did not play", kRainSound);
      StopRainSound();
      return;
    }
    g_sound_base = engine::SoundGain(g_sound);
    g_sound_set = -1;
  }
  // The engine sets the volume again when a slider moves: that is the new full volume.
  const float is = engine::SoundGain(g_sound);
  if (g_sound_set >= 0 && std::fabs(is - g_sound_set) > 0.002f) g_sound_base = is;
  engine::SetSoundGain(g_sound, g_sound_base * g_volume * sound::AmbientDuck());  // lower under voice lines ([sound] duck)
  g_sound_set = engine::SoundGain(g_sound);
}

void Heard(int32_t, net::NetReader& r) {
  WeatherMsg m;
  if (!m.Read(r) || net::Role() != net::NetRole::Guest) return;
  g_heard = Unpack(m);
  g_heard_ms = plat::TickMs();
  ++g_got;
}
void RoleChanged(net::NetRole) { g_heard_ms = g_said_ms = 0; }

void Tick(uint64_t) {
  const uint64_t now = plat::TickMs();
  const double seconds = g_moved_ms ? double(now - g_moved_ms) / 1000.0 : 0.0;
  g_moved_ms = now;
  const net::NetRole role = net::Role();
  uint32_t ticks = 0;
  bool running = false;
  Weather own;
  if (g_forced >= 0) own = {g_forced, g_forced_wet};
  else if (g_set.rain && !g_test && engine::WorldTime(&ticks, &running)) own = WeatherAt(ticks, g_set.rain_chance);
  g_target = WeatherFor(role, own, g_heard, g_heard_ms && now - g_heard_ms < kSilentMs);
  if (g_entered) {
    g_entered = false;
    g_shown = g_target;
  }
  g_shown.rain = Toward(g_shown.rain, g_target.rain, seconds);
  g_shown.wet = Toward(g_shown.wet, g_target.wet, seconds);
  if (role == net::NetRole::Host && now - g_said_ms >= (own.rain > 0 || own.wet > 0 ? kWeatherMs : kClearMs)) {
    g_said_ms = now;
    if (net::Send(PackWeather(own).Pack())) ++g_sent;
  }
  const int is = g_target.rain > 0 ? 1 : 0;
  if (is != g_was) {
    if (g_was >= 0 || is)
      Log("atmosphere: rain over Sigil %s (%s)", is ? "starts" : "is over", role == net::NetRole::Guest ? "the host's weather" : g_forced >= 0 ? "asked for" : "its own time");
    g_was = is;
  }
  SoundTick(now, seconds);
}

void LiveSet(std::string_view id, int value) {
  const std::string k(id.substr(id.find('.') + 1));
  SetByName(k, value);
  Log("atmosphere: %s = %d from the options panel", k.c_str(), value);
}

// PSTF_Weather([rain[, wet[, now]]]) -> rain and wet as they should be, as shown, role (0 alone, 1 host, 2 guest), messages sent, got,
// this area's share of the rain, drops and splashes in the last frame, sound volume (-1 not playing), GPU + CPU ms of the rain in a frame
// after the last call. rain 0..100 (wet: as much, or its own) holds that weather, -1 goes back to the clock; now = 1: no fading. A guest's
// own is never shown. PSTF_WeatherAt(ticks) is what the clock would give.
int __cdecl LuaWeather(engine::LuaState* L) {
  const int n = engine::LuaTop(L);
  if (n >= 1) {
    const double r = engine::LuaNumberArg(L, 1, -1);
    g_forced = r < 0 ? -1.0f : float(std::min(r, 100.0) / 100.0);
    g_forced_wet = n >= 2 ? float(std::max(0.0, std::min(engine::LuaNumberArg(L, 2, 0), 100.0)) / 100.0) : std::min(1.0f, g_forced * 2);
    if (n >= 3 && engine::LuaNumberArg(L, 3, 0) != 0) g_entered = true;
    g_said_ms = 0;
  }
  const double v[] = {g_target.rain, g_target.wet, g_shown.rain, g_shown.wet, double(static_cast<int>(net::Role())), double(g_sent), double(g_got),
                      g_area.rain, double(g_drops), double(g_splashes), engine::SoundAudible(g_sound) ? g_volume : -1.0, g_cost_ms};
  for (double x : v) engine::LuaPushNumber(L, x);
  Log("lua: PSTF_Weather -> %s rain %.2f wet %.2f shown %.2f %.2f role %.0f sent %.0f got %.0f here %.2f drops %.0f splashes %.0f sound %.2f, %.2f ms",
      g_wed.c_str(), v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]);
  g_cost_req = true;
  return 12;
}
int __cdecl LuaWeatherAt(engine::LuaState* L) {
  const Weather w = WeatherAt(uint32_t(engine::LuaNumberArg(L, 1, 0)), g_set.rain_chance);
  engine::LuaPushNumber(L, w.rain);
  engine::LuaPushNumber(L, w.wet);
  return 2;
}
// PSTF_RainAt(x, y) -> open floor there (0..1, -1 no map yet), height px, share of the map that is open floor.
int __cdecl LuaRainAt(engine::LuaState* L) {
  const float x = float(engine::LuaNumberArg(L, 1, 0)), y = float(engine::LuaNumberArg(L, 2, 0));
  const bool have = g_surface_wed == g_wed && !g_surface.empty();
  engine::LuaPushNumber(L, have ? g_surface.Open(x, y) : -1);
  engine::LuaPushNumber(L, have ? g_surface.Height(x, y) : -1);
  engine::LuaPushNumber(L, have ? g_surface.OpenShare() : -1);
  return 3;
}

bool Env(const char* name) {
  return plat::EnvVar(name).rfind("1", 0) == 0;
}

}  // namespace

void EnterArea(const std::string& wed) {
  g_wed = wed;
  g_area = AirFor(g_table, wed);
  g_entered = true;
  Log("atmosphere: %s: ground fog %.0f %%, haze %.0f %%, wind %.0f px/s, rain %.0f %% (%s)", wed.c_str(), g_area.fog * 100, g_area.haze * 100,
      g_area.wind, g_area.rain * 100, g_area.pattern[0] ? g_area.pattern : "no row in fog.tsv");
}

Air Frame(float night, bool has_day, const Rgb& hour) {
  const uint64_t now = plat::TickMs();
  uint32_t ticks = 0;
  bool running = true;
  if (!engine::WorldTime(&ticks, &running)) running = true;
  g_seconds = AirClock(g_seconds, g_clock_ms ? double(now - g_clock_ms) : 0.0, running);
  g_clock_ms = g_frame_ms = now;
  g_drops = g_splashes = 0;  // DrawRain counts again
  Air a;
  if (g_set.rain) {
    a.rain = g_shown.rain * g_area.rain;
    a.wet = g_shown.wet * g_area.rain;
  }
  a.fog = g_set.ground_fog ? g_set.ground_fog_strength * g_area.fog * FogForHour(night, has_day) : 0.0f;
  a.haze = g_set.haze ? g_set.haze_strength * g_area.haze * (1.0f + 0.7f * a.rain) : 0.0f;  // rain takes the distance away
  a.tint = {g_area.hue.r * hour.r, g_area.hue.g * hour.g, g_area.hue.b * hour.b};
  a.wind = g_area.wind;
  a.volumetric = g_set.volumetric;
  a.volume_light = g_set.volumetric_light;
  a.time = g_seconds;
  a.particles = g_set.particles && (!g_test || g_particles_asked) ? g_set.particles_strength : 0.0f;
  return a;
}

bool SetByName(const std::string& k, double v) {
  const float share = float(v) / 100.0f;
  if (k == "haze") g_set.haze = v != 0;
  else if (k == "haze_strength") g_set.haze_strength = share;
  else if (k == "ground_fog") g_set.ground_fog = v != 0;
  else if (k == "ground_fog_strength") g_set.ground_fog_strength = share;
  else if (k == "volumetric") g_set.volumetric = v != 0;
  else if (k == "volumetric_light") g_set.volumetric_light = share;
  else if (k == "particles") g_set.particles = v != 0, g_particles_asked = true;
  else if (k == "particles_strength") g_set.particles_strength = share;
  else if (k == "rain") g_set.rain = v != 0;
  else if (k == "rain_strength") g_set.rain_strength = share;
  else if (k == "rain_chance") g_set.rain_chance = int(v);
  else if (k == "rain_sound") g_set.rain_sound = share;
  else return false;
  return true;
}

void DrawRain(const engine::Gl& gl, const RainScene& s) {
  const float rain = std::min(1.0f, g_shown.rain * g_area.rain * g_set.rain_strength);
  const float wet = std::min(1.0f, g_shown.wet * g_area.rain * std::min(1.0f, 0.3f + 0.7f * g_set.rain_strength));
  if (!g_set.rain || g_set.rain_strength <= 0 || (rain <= 0 && wet <= 0) || s.shown <= 0) return;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  if (!SetUp(gl)) {
    engine::RestoreGlState(gl, saved);
    return;
  }
  uint8_t one[4];
  const bool cost = g_cost_req;
  if (cost) gl.ReadPixels(s.vx, s.vy, 1, 1, kRgba, kUByte, one);  // waits for the card
  const double t0 = plat::NowMs();
  NeedSurface(s);
  auto bind = [&](int unit, unsigned tex) {
    gl.ActiveTexture(kTexture0 + unit);
    gl.BindTexture(kTex2D, tex);
  };
  const bool open = g_surface_wed == g_wed && !g_surface.empty();
  if (open && g_surface_new) {
    perf::Scope timed("rain surface upload");
    g_surface_new = false;
    bind(0, g_open_tex);
    gl.PixelStorei(kUnpackAlign, 1);
    gl.PixelStorei(kUnpackRow, 0);
    gl.TexImage2D(kTex2D, 0, kR8, g_surface.w, g_surface.h, 0, kRed, kUByte, g_surface.open.data());
  }
  gl.BindFramebuffer(kReadFramebuffer, s.draw_fbo);
  bind(0, s.scene_tex);
  gl.CopyTexSubImage2D(kTex2D, 0, 0, 0, s.vx, s.vy, s.vw, s.vh);
  gl.BindFramebuffer(kFramebuffer, s.draw_fbo);
  gl.Viewport(s.vx, s.vy, s.vw, s.vh);
  bind(1, s.height_tex), bind(2, s.info_tex), bind(3, s.cov_tex), bind(4, s.air_tex), bind(5, open ? g_open_tex : 0), bind(6, s.mark_tex);
  gl.ActiveTexture(kTexture0);
  const float texel = float(s.height && s.height->texel > 0 ? s.height->texel : 2);
  gl.Disable(kBlend);
  gl.UseProgram(g_wet_prog);
  gl.Uniform1i(g_wu.scene, 0), gl.Uniform1i(g_wu.height, 1), gl.Uniform1i(g_wu.info, 2), gl.Uniform1i(g_wu.cov, 3);
  gl.Uniform1i(g_wu.air, 4), gl.Uniform1i(g_wu.open, 5), gl.Uniform1i(g_wu.mark, 6);
  gl.Uniform1f(g_wu.have_mark, s.mark_tex ? 1.0f : 0.0f);
  gl.Uniform4f(g_wu.map, s.vm.ax, s.vm.ay, s.vm.bx, s.vm.by);
  gl.Uniform2f(g_wu.origin, float(s.vx), float(s.vy));
  gl.Uniform2f(g_wu.size, float(s.vw), float(s.vh));
  gl.Uniform2f(g_wu.area, float(std::max(1, g_surface.w) * kCell), float(std::max(1, g_surface.h) * kCell));
  gl.Uniform1f(g_wu.texel, texel);
  gl.Uniform4f(g_wu.have, s.height_tex ? 1.0f : 0.0f, s.info_tex ? 1.0f : 0.0f, s.cov_tex ? 1.0f : 0.0f, open ? 1.0f : 0.0f);
  gl.Uniform4f(g_wu.weather, rain, wet, float(std::fmod(g_seconds, 3600.0)), s.shown);
  gl.Uniform3f(g_wu.ambient, s.ambient.r, s.ambient.g, s.ambient.b);
  gl.Uniform1f(g_wu.slant, kSlant);
  FullView(gl);
  if (rain > 0) {
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(kSrcAlpha, kOneMinusSrcAlpha, 0, 1);  // the picture keeps its alpha
    gl.UseProgram(g_drop_prog);
    gl.Uniform1i(g_du.height, 1), gl.Uniform1i(g_du.info, 2), gl.Uniform1i(g_du.air, 4);
    gl.Uniform4f(g_du.map, s.vm.ax, s.vm.ay, s.vm.bx, s.vm.by);
    gl.Uniform2f(g_du.origin, float(s.vx), float(s.vy));
    gl.Uniform2f(g_du.size, float(s.vw), float(s.vh));
    gl.Uniform1f(g_du.texel, texel);
    gl.Uniform4f(g_du.have, s.height_tex ? 1.0f : 0.0f, s.info_tex ? 1.0f : 0.0f, 0, 0);
    if (s.shown > 0.5f) Drops(gl, s, rain);
    gl.Color4f(1, 1, 1, 1);
  }
  if (cost) {
    gl.ReadPixels(s.vx, s.vy, 1, 1, kRgba, kUByte, one);
    g_cost_ms = plat::NowMs() - t0;
    g_cost_req = false;
  }
  if (++g_frames == 1) Log("atmosphere: first frame with rain: %d drops, %d splashes, GL error %X", g_drops, g_splashes, gl.GetError());
  engine::RestoreGlState(gl, saved);
}

void InstallAtmosphere(const IniMap& ini) {
  const char* const kKeys[] = {"haze", "haze_strength", "ground_fog", "ground_fog_strength", "volumetric", "volumetric_light", "particles", "particles_strength", "rain", "rain_strength", "rain_chance", "rain_sound"};
  g_set.haze = IniBool(ini, "atmosphere.haze", true);
  g_set.ground_fog = IniBool(ini, "atmosphere.ground_fog", true);
  g_set.volumetric = IniBool(ini, "atmosphere.volumetric", true);
  g_set.rain = IniBool(ini, "atmosphere.rain", true);
  g_set.particles = IniBool(ini, "atmosphere.particles", true);
  auto share = [&](const char* key, int fallback, int most) { return float(std::max(0, std::min(most, IniInt(ini, key, fallback)))) / 100.0f; };
  g_set.haze_strength = share("atmosphere.haze_strength", 100, 200);
  g_set.ground_fog_strength = share("atmosphere.ground_fog_strength", 100, 200);
  g_set.volumetric_light = share("atmosphere.volumetric_light", 100, 200);
  g_set.particles_strength = share("atmosphere.particles_strength", 100, 200);
  g_set.rain_strength = share("atmosphere.rain_strength", 100, 150);
  g_set.rain_sound = share("atmosphere.rain_sound", 70, 100);
  g_set.rain_chance = std::max(0, std::min(100, IniInt(ini, "atmosphere.rain_chance", 35)));
  g_test = Env("PSTF_TEST_TICK") || Env("PSTF_DLG_TEST");
  std::ifstream f(plat::Local(std::string(DataDir()) + "\\assets\\lighting\\fog.tsv"), std::ios::binary);
  if (f) g_table = ParseAreaAir(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()));
  InstallParticles();
  net::On(net::NetMsg::Weather, &Heard);
  net::OnRole(&RoleChanged);
  dev::AddLuaFunction("PSTF_Weather", &LuaWeather);
  dev::AddLuaFunction("PSTF_WeatherAt", &LuaWeatherAt);
  dev::AddLuaFunction("PSTF_RainAt", &LuaRainAt);
  const bool ticks = AddTickHandler(&Tick, "atmosphere");
  for (const char* k : kKeys)  // read each frame; with the lighting off they show once it comes on
    if (ticks || std::string(k).rfind("rain", 0) != 0) RegisterLive((std::string("atmosphere.") + k).c_str(), &LiveSet);
  Log("atmosphere: %zu areas in fog.tsv, haze %d, ground fog %d (volumetric %d), rain %d (%d %% of the slots)%s", g_table.size(), g_set.haze, g_set.ground_fog,
      g_set.volumetric, g_set.rain, g_set.rain_chance, g_test ? ", a test runs: clear unless it asks" : "");
}

}  // namespace pstf::atmosphere
