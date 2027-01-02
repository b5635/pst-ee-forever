// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/deaths/deaths_module.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <future>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hit_fx.h"
#include "core/live_options.h"
#include "core/log.h"
#include "core/perf.h"
#include "core/unpack.h"
#include "engine/combat.h"
#include "engine/frame.h"
#include "engine/gl_world.h"
#include "engine/lua.h"
#include "engine/occlusion.h"
#include "engine/party.h"
#include "engine/render.h"
#include "engine/soft_draw.h"
#include "engine/sound.h"
#include "engine/sprites.h"
#include "engine/symbols.h"
#include "engine/walls.h"
#include "modules/deaths/death_logic.h"
#include "modules/deaths/deaths_shader.h"
#include "modules/dev/lua_bridge.h"
#include "modules/gore/gore_logic.h"
#include "modules/hires/sprite_file.h"
#include "modules/lighting/lighting_logic.h"
#include "modules/net/net_bus.h"
#include "platform/files.h"
#include "platform/platform.h"

namespace pstf::deaths {
namespace {

constexpr unsigned kQuads = 7, kBlend = 0x0BE2, kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kCompileStatus = 0x8B81, kLinkStatus = 0x8B82,
                   kOneMinusSrcAlpha = 0x0303, kOne = 1, kFuncAdd = 0x8006, kScissor = 0x0C11, kDepth = 0x0B71, kCull = 0x0B44, kStencil = 0x0B90,
                   kAlphaTest = 0x0BC0, kTexture0 = 0x84C0, kTex2D = 0x0DE1, kRgba = 0x1908, kRgba8 = 0x8058, kUByte = 0x1401, kViewport = 0x0BA2,
                   kDrawFb = 0x8CA9, kReadFb = 0x8CA8, kFramebuffer = 0x8D40, kDrawFbBinding = 0x8CA6, kColorMask = 0x0C23, kClearColor = 0x0C22,
                   kColorBit = 0x4000;
constexpr int kPad = 10;       // px round the engine's blit: an HD outline is a little bigger
constexpr char kMark[] = "PFDEATH";  // LOCALS of a dead creature: its Death, so that a save remembers it

Options g_opt;
bool g_in = false, g_gl_tried = false, g_gl_ok = false;
gore::MaterialTable g_table;
engine::Gl g_gl = {};
unsigned g_body = 0, g_piece = 0;
int b_target = -1, b_tex = -1, b_texel = -1, b_straight = -1, b_tint = -1, b_look = -1, b_more = -1, b_scale = -1, b_height = -1, b_seed = -1;
int p_target = -1, p_tex = -1, p_walls = -1, p_bits = -1, p_occ = -1, p_occ_on = -1, p_owner = -1;
struct Target {
  unsigned tex = 0, fbo = 0;
};
Target g_raw;  // the creature as drawn
int g_w = 0, g_h = 0, g_prev_fbo = 0, g_cmask[4] = {1, 1, 1, 1};
engine::WallMask g_wall;

Atlas g_atlas[2];  // the original pictures, the HD ones
unsigned g_atlas_tex[2] = {};
std::future<std::pair<Atlas, Atlas>> g_loading;

std::map<int32_t, Corpse> g_dead;
struct Waiting {  // a killing blow told, the death not seen yet
  Death death;
  double at;
};
std::map<int32_t, Waiting> g_waiting;
std::map<int32_t, int> g_seen;  // creatures of this area looked at: 1 alive or no mark, 2 dead and its mark read
Pieces g_pieces;
double g_now = 0;
uint64_t g_last = 0, g_area = 0;
double g_next_scan = 0;
std::vector<Splash> g_splashes;

// The creature being drawn into g_raw now.
struct Now {
  Corpse* c = nullptr;
  Look look;
  int blit[4] = {}, fx = 0, fy = 0;
} g_cur;
uint64_t g_counts[static_cast<int>(Death::Count)] = {}, g_shaded = 0, g_hidden = 0, g_broke = 0, g_unseen = 0;
int g_last_kill_hp = 0;

unsigned Compile(unsigned type, const char* src) {
  const unsigned s = g_gl.CreateShader(type);
  g_gl.ShaderSource(s, 1, &src, nullptr);
  g_gl.CompileShader(s);
  int ok = 0;
  g_gl.GetShaderiv(s, kCompileStatus, &ok);
  if (ok) return s;
  char buf[1024] = {};
  g_gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
  Log("deaths: shader failed: %s", buf);
  return 0;
}
unsigned Link(const char* vs, const char* fs) {
  const unsigned v = Compile(kVertexShader, vs), f = Compile(kFragmentShader, fs);
  if (!v || !f) return 0;
  const unsigned p = g_gl.CreateProgram();
  g_gl.AttachShader(p, v);
  g_gl.AttachShader(p, f);
  g_gl.LinkProgram(p);
  g_gl.DeleteShader(v);
  g_gl.DeleteShader(f);
  int ok = 0;
  g_gl.GetProgramiv(p, kLinkStatus, &ok);
  return ok ? p : 0;
}

std::vector<uint8_t> ReadBytes(const std::string& path) {
  std::ifstream f(plat::Local(path), std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// The HD effects download's two files as one atlas laid out like ours. Empty: not installed.
Atlas LoadHd() {
  Atlas a;
  const std::string dir = std::string(DataDir()) + "\\assets\\hires\\effects\\";
  std::vector<std::vector<uint8_t>> pics;
  int cw = 0, ch = 0;
  for (const char* name : {"SPBLOOD.HDS", "SPCHUNKS.HDS"}) {
    const std::vector<uint8_t> f = ReadBytes(dir + name);
    hires::HdsFile h;
    if (f.size() < hires::kHdsHeader || !hires::ParseHds(f, f.size(), &h) || h.frames.size() != 30 || h.regions) return {};
    a.scale = float(h.scale);
    for (const hires::HdsFrame& r : h.frames) {
      std::vector<uint8_t> raw;
      if (!r.size || !Unpack(&f[r.offset], r.size, &raw, h.Bc3Bytes(r) + h.LowBytes(r))) return {};
      Atlas::Frame q;
      q.w = h.TexW(r), q.h = h.TexH(r);
      q.cx = 0.5f * float(q.w), q.cy = 0.5f * float(q.h);
      cw = std::max(cw, q.w), ch = std::max(ch, q.h);
      std::vector<uint8_t> px(size_t(q.w) * size_t(q.h) * 4);
      DecodeBc3(raw.data(), q.w, q.h, px.data(), q.w * 4);
      pics.push_back(std::move(px));
      a.frames.push_back(q);
    }
  }
  a.w = cw * 10, a.h = ch * 6;
  a.rgba.resize(size_t(a.w) * size_t(a.h) * 4);
  for (size_t i = 0; i < pics.size(); ++i) {
    Atlas::Frame& q = a.frames[i];
    q.x = int(i % 10) * cw, q.y = int(i / 10) * ch;
    for (int y = 0; y < q.h; ++y)
      std::copy_n(&pics[i][size_t(y) * size_t(q.w) * 4], size_t(q.w) * 4, &a.rgba[(size_t(q.y + y) * size_t(a.w) + size_t(q.x)) * 4]);
  }
  return a;
}

std::pair<Atlas, Atlas> LoadAtlases() {
  std::pair<Atlas, Atlas> r;
  if (!ParseGibs(ReadBytes(std::string(DataDir()) + "\\assets\\deaths\\gibs.bin"), &r.first)) Log("deaths: assets\\deaths\\gibs.bin missing or damaged: no pieces");
  r.second = LoadHd();
  return r;
}

unsigned NewTex(int w, int h, const void* px, bool smooth) {
  unsigned t = 0;
  g_gl.GenTextures(1, &t);
  g_gl.BindTexture(kTex2D, t);
  g_gl.PixelStorei(0x0CF5, 4);
  g_gl.PixelStorei(0x0CF2, 0);
  g_gl.TexImage2D(kTex2D, 0, kRgba8, w, h, 0, kRgba, kUByte, px);
  g_gl.TexParameteri(kTex2D, 0x2802, 0x812F);
  g_gl.TexParameteri(kTex2D, 0x2803, 0x812F);
  g_gl.TexParameteri(kTex2D, 0x2800, smooth ? 0x2601 : 0x2600);
  g_gl.TexParameteri(kTex2D, 0x2801, 0x2601);
  return t;
}

bool SetUpGl() {
  if (g_gl_tried) return g_gl_ok;
  g_gl_tried = true;
  const std::string err = engine::LoadGl(&g_gl);
  if (!err.empty() || !engine::EngineProgram(0)) {
    Log("deaths: off, %s", err.empty() ? "the engine runs without shaders" : err.c_str());
    return false;
  }
  perf::Scope timed("deaths GL set-up");
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_body = Link(kBodyVs, kBodyFs), g_piece = Link(kPieceVs, kPieceFs);
  if (g_body && g_piece) {
    const auto u = [](unsigned p, const char* n) { return g_gl.GetUniformLocation(p, n); };
    b_target = u(g_body, "u_target"), b_tex = u(g_body, "u_tex"), b_texel = u(g_body, "u_texel"), b_straight = u(g_body, "u_straight");
    b_tint = u(g_body, "u_tint"), b_look = u(g_body, "u_look"), b_more = u(g_body, "u_more"), b_scale = u(g_body, "u_scale");
    b_height = u(g_body, "u_height"), b_seed = u(g_body, "u_seed");
    p_target = u(g_piece, "u_target"), p_tex = u(g_piece, "u_tex"), p_occ = u(g_piece, "u_occ");
    p_occ_on = u(g_piece, "u_occ_on"), p_owner = u(g_piece, "u_owner"), p_walls = u(g_piece, "u_walls"), p_bits = u(g_piece, "u_wall_bits");
    std::pair<Atlas, Atlas> a = g_loading.valid() ? g_loading.get() : LoadAtlases();
    g_atlas[0] = std::move(a.first), g_atlas[1] = std::move(a.second);
    g_gl.ActiveTexture(kTexture0);
    for (int i = 0; i < 2; ++i)
      if (!g_atlas[i].rgba.empty()) {
        g_atlas_tex[i] = NewTex(g_atlas[i].w, g_atlas[i].h, g_atlas[i].rgba.data(), i == 1);
        g_atlas[i].rgba = {};
      }
    g_gl_ok = true;
    Log("deaths: GL ready, pieces: original %s, HD %s", g_atlas_tex[0] ? "yes" : "missing", g_atlas_tex[1] ? "yes" : "not installed");
  }
  engine::RestoreGlState(g_gl, saved);
  return g_gl_ok;
}

bool Buffers(int w, int h) {
  if (w == g_w && h == g_h) return g_raw.fbo != 0;
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return false;
  engine::GlState saved;
  engine::SaveGlState(g_gl, &saved);
  g_gl.ActiveTexture(kTexture0);
  bool ok = true;
  for (Target* t : {&g_raw}) {
    if (t->tex) g_gl.DeleteTextures(1, &t->tex);
    t->tex = NewTex(w, h, nullptr, true);
    if (!t->fbo) g_gl.GenFramebuffers(1, &t->fbo);
    g_gl.BindFramebuffer(kFramebuffer, t->fbo);
    g_gl.FramebufferTexture2D(kFramebuffer, 0x8CE0, kTex2D, t->tex, 0);
    ok = ok && g_gl.CheckFramebufferStatus(kFramebuffer) == 0x8CD5;
  }
  engine::RestoreGlState(g_gl, saved);
  g_w = w, g_h = h;
  if (!ok) {
    Log("deaths: buffer %dx%d incomplete: bodies keep their look", w, h);
    g_gl_ok = false;
  }
  return ok;
}

void ClearBound() {
  float cc[4];
  g_gl.GetFloatv(kClearColor, cc);
  const bool sc = g_gl.IsEnabled(kScissor) != 0;
  if (sc) g_gl.Disable(kScissor);
  g_gl.ColorMask(1, 1, 1, 1);
  g_gl.ClearColor(0, 0, 0, 0);
  g_gl.Clear(kColorBit);
  g_gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
  if (sc) g_gl.Enable(kScissor);
}

Corpse* Find(int32_t id) {
  const auto it = g_dead.find(id);
  return it == g_dead.end() ? nullptr : &it->second;
}
float Age(const Corpse& c) { return static_cast<float>(g_now - c.t0); }

void Play(const char* res, uint64_t area, int x, int y) {
  const int xyz[3] = {x, y, 0};
  if (!engine::PlaySoundFileAt(res, sym::kChannelCasting, area, xyz, nullptr)) {
    static int told = 0;
    if (told++ < 5) Log("deaths: sound %s did not play", res);
  }
}

// What is left of the body, thrown from where it stood. `rest` = it lies there already.
void Throw(const Corpse& c, float x, float y, bool rest) {
  const int h = engine::SpriteTextHeight(c.id);
  const float height = float(std::max(40, std::min(150, h > 0 ? h : 70)));
  g_pieces.rng.s = c.seed;  // the same pieces after a load
  if (c.death == Death::Gibs) g_pieces.Gibs(c.id, x, y, height);
  else if (BreakAt(c.death, c.party) >= 0) g_pieces.Shatter(c.id, x, y, height, c.death, c.death == Death::Break ? 1.5f : 1.0f);
  if (rest) g_pieces.Settle(c.id);
}

void Sound(const Corpse& c, uint64_t area, int x, int y) {
  if (c.death == Death::Gibs || c.death == Death::Break) Play(c.seed >> 4 & 1 ? "PFGIB" : "PFGIB2", area, x, y);
  else Play(c.death == Death::Ice ? "PFICEBRK" : "PFSTNBRK", area, x, y);
}

// --- while the engine draws a creature ---------------------------------------------------------------------
engine::BodyLook Want(int32_t who, const int blit[4], int fx, int fy) {
  g_cur.c = nullptr;
  if (g_dead.empty()) return engine::BodyLook::kNone;
  Corpse* c = Find(who);
  if (!c) return engine::BodyLook::kNone;
  const Look l = LookAt(c->death, Age(*c), c->party);
  if (!l.gone && !l.shaded) return engine::BodyLook::kNone;
  if (l.gone) {
    if (!c->broken && BreakAt(c->death, c->party) >= 0) {
      float ox, oy;
      engine::WorldPassOffset(&ox, &oy);
      c->broken = true;
      ++g_broke;
      Throw(*c, float(fx) + ox, float(fy) + oy, false);
      Sound(*c, engine::WorldPassArea(), fx + int(ox), fy + int(oy));
      Log("deaths: %X breaks up (%s)", static_cast<unsigned>(who), DeathName(c->death));
    }
    ++g_hidden;
    return engine::BodyLook::kHide;
  }
  if (!SetUpGl()) return engine::BodyLook::kNone;
  g_cur.c = c;
  g_cur.look = l;
  std::copy(blit, blit + 4, g_cur.blit);
  g_cur.fx = fx, g_cur.fy = fy;
  return engine::BodyLook::kShade;
}

bool Begin() {
  int vp[4];
  g_gl.GetIntegerv(kViewport, vp);
  if (!g_cur.c || !Buffers(vp[0] + vp[2], vp[1] + vp[3])) return false;
  g_gl.GetIntegerv(kDrawFbBinding, &g_prev_fbo);
  g_gl.GetIntegerv(kColorMask, g_cmask);
  g_gl.BindFramebuffer(kDrawFb, g_raw.fbo);
  ClearBound();
  return true;
}

// The changed picture into what is bound now.
void DrawBody(bool straight) {
  auto& gl = g_gl;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (st[0] != 0 && st[1] != 0) {
    const lighting::ViewMap vm = lighting::MakeViewMap(g_w, g_h, st, ox, oy);
    const float ax[2] = {float(g_cur.blit[0] - kPad) + ox, float(g_cur.blit[2] + kPad) + ox};
    const float ay[2] = {float(g_cur.blit[1] - kPad) + oy, float(g_cur.blit[3] + kPad) + oy};
    const float feet_x = float(g_cur.fx) + ox, feet_y = float(g_cur.fy) + oy;
    float x[2], y[2];
    for (int i = 0; i < 2; ++i) lighting::ToPhys(vm, ax[i], ay[i], &x[i], &y[i]);
    float tint[3] = {1, 1, 1};
    engine::SceneTint(engine::WorldPassArea(), int(feet_x), int(feet_y), tint);
    gl.Viewport(0, 0, g_w, g_h);
    for (unsigned cap : {kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
    gl.UseProgram(g_body);
    gl.ActiveTexture(kTexture0);
    gl.BindTexture(kTex2D, g_raw.tex);
    gl.Uniform1i(b_tex, 0);
    gl.Uniform2f(b_target, float(g_w), float(g_h));
    gl.Uniform2f(b_texel, 1.0f / float(g_w), 1.0f / float(g_h));
    gl.Uniform1i(b_straight, straight ? 1 : 0);
    gl.Uniform3f(b_tint, tint[0], tint[1], tint[2]);
    const Look& l = g_cur.look;
    gl.Uniform4f(b_look, l.stone, l.ice, l.burnt, l.ember);
    gl.Uniform4f(b_more, l.acid, l.rot, l.crack, Age(*g_cur.c));
    gl.Uniform2f(b_scale, 1.0f / vm.ax, 1.0f / vm.ay);
    gl.Uniform1f(b_height, float(std::max(20, g_cur.blit[3] - g_cur.blit[1])));
    gl.Uniform1f(b_seed, float(g_cur.c->seed % 97));
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
    gl.Color4f(1, 1, 1, 1);
    gl.Begin(kQuads);
    for (int i = 0; i < 4; ++i) {
      const int a = i == 1 || i == 2, b = i >= 2;
      gl.TexCoord2f(ax[a] - feet_x, ay[b] - feet_y);
      gl.Vertex2f(x[a], y[b]);
    }
    gl.End();
    ++g_shaded;
  }
  engine::RestoreGlState(gl, saved);
}

void DrawLook(bool again, bool straight) {
  if (!again) {
    g_gl.BindFramebuffer(kDrawFb, unsigned(g_prev_fbo));
    g_gl.ColorMask(g_cmask[0] != 0, g_cmask[1] != 0, g_cmask[2] != 0, g_cmask[3] != 0);
  }
  if (g_cur.c) DrawBody(straight);
}

int Pose(int32_t id) {
  if (g_dead.empty()) return -1;
  const Corpse* c = Find(id);
  if (!c) return -1;
  const float t = Age(*c);
  const Look l = LookAt(c->death, t, c->party);
  if (!l.hold && c->death != Death::Shocked) return -1;
  bool dying = false;
  const int n = engine::AnimLength(id, &dying);
  if (n <= 0 || !dying) return -1;
  if (l.hold) return 0;
  const int back = Twitch(t, n, c->seed);
  return back ? n - 1 - back : -1;
}

bool KeepsPlace(int32_t id) {
  const Corpse* c = g_dead.empty() ? nullptr : Find(id);
  return c && Upright(c->death, Age(*c), c->party);
}

// --- who died how --------------------------------------------------------------------------------------------
Body BodyOf(int32_t id) {
  switch (g_table.Of(std::max(0, engine::SpriteAnimId(id)))) {
    case gore::Material::Flesh:
    case gore::Material::Leather:
    case gore::Material::Armored: return Body::Flesh;
    case gore::Material::Stone:
    case gore::Material::Bone:
    case gore::Material::ArmoredBone:
    case gore::Material::Metal: return Body::Hard;
    default: return Body::Thin;
  }
}
bool InParty(int32_t id) {
  const std::vector<int32_t> p = engine::PartyIds();
  return std::find(p.begin(), p.end(), id) != p.end();
}

void Add(int32_t id, Death d, double t0, bool broken, const char* how) {
  Corpse c;
  c.id = id, c.death = d, c.party = InParty(id);
  c.t0 = t0, c.broken = broken;
  c.seed = static_cast<uint32_t>(id) * 2654435761u >> 7 | 1u;
  g_dead[id] = c;
  ++g_counts[static_cast<int>(d)];
  Log("deaths: %X: %s (%s)", static_cast<unsigned>(id), DeathName(d), how);
}

void Mark(int32_t id, int value) {
  if (net::Mine(id) && !InParty(id)) engine::EvalAs(id, std::string("SetGlobal(\"") + kMark + "\",\"LOCALS\"," + std::to_string(value) + ")");
}
int ReadMark(int32_t id) {
  for (int k = 1; k < static_cast<int>(Death::Count); ++k)
    if (engine::EvalTrigger(id, 0x400F, k, "", (std::string("LOCALS") + kMark).c_str()) == 1) return k;
  return 0;
}

bool Watching() { return g_opt.gibs || g_opt.stone || g_opt.elements; }

void Expect(int32_t id, Death d) {
  if (Allowed(d, g_opt)) g_waiting[id] = {d, g_now};
}
void OnKill(int32_t id, uint32_t bits, int hp_left) {
  g_last_kill_hp = hp_left;
  if (!Watching()) return;
  Options all;  // what the others show is theirs to choose
  const Death d = DeathOf(bits, hp_left, BodyOf(id), InParty(id), all);
  Log("deaths: %X is killed by damage type %X, %d hp left: %s", static_cast<unsigned>(id), bits, hp_left, DeathName(d));
  if (d == Death::None) return;
  net::NetWriter w(net::NetMsg::Death);
  w.Id(net::IdOf(id)), w.U8(static_cast<uint32_t>(d));
  net::Send(w.Bytes());
  Expect(id, d);
}
void FarDeath(int32_t, net::NetReader& r) {
  const int32_t id = net::Local(r.Id());
  const uint32_t d = r.U8();
  if (r.Done() && id != -1 && d > 0 && d < static_cast<uint32_t>(Death::Count)) Expect(id, static_cast<Death>(d));
}
// core/hit_fx.h: the gore module asks whether this death has blood of its own.
bool Bloodless(int32_t id) {
  Death d = Death::None;
  if (const auto it = g_waiting.find(id); it != g_waiting.end()) d = it->second.death;
  else if (const Corpse* c = Find(id)) d = c->death;
  return d != Death::None && d != Death::Acid;
}

constexpr int64_t kStateStone = 0x80, kStateDead = 0x800;

void Scan(uint64_t area) {
  std::map<int32_t, int> here;
  for (const engine::SpriteInfo& s : engine::AllSprites()) {
    if (s.area != area) continue;
    const int64_t state = engine::SpriteState(s.id);
    if (state < 0) continue;
    const bool stone = state & kStateStone, dead = (state & kStateDead) || stone;
    int& seen = here[s.id];
    const auto was = g_seen.find(s.id);
    seen = was == g_seen.end() ? 0 : was->second;
    Corpse* c = Find(s.id);
    if (!dead) {
      if (c) {
        Log("deaths: %X lives again", static_cast<unsigned>(s.id));
        g_dead.erase(s.id);
        g_pieces.Release(s.id);
        Mark(s.id, 0);
      }
      seen = 1;
      continue;
    }
    if (c) continue;
    if (const auto w = g_waiting.find(s.id); w != g_waiting.end()) {
      Add(s.id, w->second.death, g_now, false, "killed");
      Mark(s.id, static_cast<int>(w->second.death));
      g_waiting.erase(w);
    } else if (stone && seen == 1) {  // it stood there alive: turned to stone now
      if (g_opt.stone) {
        Add(s.id, Death::Stone, g_now, false, "petrified");
        Mark(s.id, static_cast<int>(Death::Stone));
      }
    } else if (seen == 0) {  // dead when we first saw it: a save or a journey back
      const int k = ReadMark(s.id);
      if (k && Allowed(static_cast<Death>(k), g_opt)) {
        Add(s.id, static_cast<Death>(k), g_now - 1000, true, "as it was left");
        Throw(g_dead[s.id], float(s.x), float(s.y), true);
      }
    }
    seen = 2;
  }
  g_seen = std::move(here);
  for (auto it = g_dead.begin(); it != g_dead.end();) {
    if (g_seen.count(it->first)) {
      ++it;
      continue;
    }
    g_pieces.Release(it->first);  // the engine has cleared the corpse away
    it = g_dead.erase(it);
  }
  for (auto it = g_waiting.begin(); it != g_waiting.end();) it = g_now - it->second.at > 1.5 ? g_waiting.erase(it) : std::next(it);
}

void PreDraw() {
  if (!g_in) return;
  const uint64_t area = engine::WorldPassArea(), now = plat::TickMs();
  float dt = g_last ? float(std::min<uint64_t>(now - g_last, 100)) / 1000.0f : 0;
  g_last = now;
  if (area != g_area) {
    g_area = area;
    g_dead.clear(), g_seen.clear(), g_waiting.clear();
    g_pieces.Clear();
    g_next_scan = 0;
    dt = 0;
  }
  if (!Watching() && g_dead.empty() && g_pieces.p.empty()) return;
  engine::ArmWorldComposite();
  g_now += dt;
  if (area && (g_now >= g_next_scan || !g_waiting.empty())) {
    Scan(area);
    g_next_scan = g_now + 0.1;
  }
  for (auto& [id, c] : g_dead) {  // out of sight when it broke up: the pieces lie there
    const float end = BreakAt(c.death, c.party);
    engine::SpriteInfo s;
    if (c.broken || end < 0 || Age(c) <= end + 0.5f) continue;
    c.broken = true, ++g_unseen;
    if (engine::GetSprite(id, &s)) Throw(c, float(s.x), float(s.y), true);
  }
  g_splashes.clear();
  g_pieces.Step(dt, &g_splashes);
  if (g_piece_blood)
    for (const Splash& s : g_splashes) g_piece_blood(s.owner, s.x, s.y, s.z, s.landed);
}

// --- pieces, puddles, smoke -------------------------------------------------------------------------------------
void DrawPieces(bool floor) {
  const auto mine = [&](const Piece& q) { return q.landed == floor; };
  if (std::none_of(g_pieces.p.begin(), g_pieces.p.end(), mine)) return;
  const uint64_t area = engine::WorldPassArea();
  if (!area || engine::SceneShown(area) < 0.04f || !SetUpGl()) return;
  if (!floor) engine::OcclusionWant();
  engine::EngineFlushBatch();
  auto& gl = g_gl;
  engine::GlState saved;
  engine::SaveGlState(gl, &saved);
  const int vw = saved.viewport[2], vh = saved.viewport[3];
  float st[4], ox, oy;
  engine::WorldMatrix(st);
  engine::WorldPassOffset(&ox, &oy);
  if (vw <= 0 || vh <= 0 || st[0] == 0 || st[1] == 0) return engine::RestoreGlState(gl, saved);
  const lighting::ViewMap vm = lighting::MakeViewMap(vw, vh, st, ox, oy);
  const int hd = g_hd_effects && g_atlas_tex[1] ? 1 : 0;
  const Atlas& at = g_atlas[hd];
  if (!g_atlas_tex[hd]) return engine::RestoreGlState(gl, saved);
  std::vector<uint32_t> bits(g_pieces.p.size(), 0);
  if (g_wall.Begin(area, vm, vw, vh)) {
    for (size_t i = 0; i < bits.size(); ++i) {
      const Piece& q = g_pieces.p[i];
      if (mine(q)) bits[i] = g_wall.Bits(q.x, q.y, q.x - 14, q.y - q.z - 14, q.x + 14, q.y - q.z + 14);
    }
    g_wall.Render(saved, vm);
  }
  for (unsigned cap : {kScissor, kDepth, kCull, kStencil, kAlphaTest}) gl.Disable(cap);
  gl.ColorMask(1, 1, 1, 0);
  gl.UseProgram(g_piece);
  gl.Uniform2f(p_target, float(vw), float(vh));
  gl.Uniform1i(p_tex, 0);
  gl.Uniform1i(p_walls, engine::kWallTexUnit);
  const bool occ = !floor && engine::OcclusionReady() && engine::OcclusionTex() != 0;
  gl.Uniform1i(p_occ, 1);
  gl.Uniform1i(p_occ_on, occ ? 1 : 0);
  if (occ) {
    gl.ActiveTexture(kTexture0 + 1);
    gl.BindTexture(kTex2D, engine::OcclusionTex());
  }
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(kOne, kOneMinusSrcAlpha, kOne, kOneMinusSrcAlpha);
  gl.ActiveTexture(kTexture0);
  for (size_t i = 0; i < bits.size(); ++i) {
    const Piece& q = g_pieces.p[i];
    if (!mine(q)) continue;
    float tint[3] = {1, 1, 1}, u[4], v[4], px[4], py[4];
    engine::SceneTint(area, int(q.x), int(q.y), tint);
    {
      const Atlas::Frame& f = at.frames[size_t(q.frame)];
      gl.BindTexture(kTex2D, g_atlas_tex[hd]);
      for (int k = 0; k < 4; ++k) {
        const bool r = k == 1 || k == 2, b = k >= 2;
        u[k] = float(f.x + (r ? f.w : 0)) / float(at.w), v[k] = float(f.y + (b ? f.h : 0)) / float(at.h);
        px[k] = ((r ? float(f.w) : 0.0f) - f.cx) / at.scale * q.scale, py[k] = ((b ? float(f.h) : 0.0f) - f.cy) / at.scale * q.scale;
      }
    }
    float w[4];
    engine::WallBitsVec(bits[i], w);
    gl.Uniform1f(p_owner, occ ? float(engine::CreatureDrawSlot(q.owner)) : -1.0f);
    gl.Uniform4f(p_bits, w[0], w[1], w[2], w[3]);
    gl.Color4f(std::min(1.0f, q.r * tint[0]), std::min(1.0f, q.g * tint[1]), std::min(1.0f, q.b * tint[2]), q.Alpha());
    const float c = std::cos(q.turn), s = std::sin(q.turn);
    gl.Begin(kQuads);
    for (int k = 0; k < 4; ++k) {
      float x, y;
      lighting::ToPhys(vm, q.x + px[k] * c - py[k] * s, q.y - q.z + px[k] * s + py[k] * c, &x, &y);
      gl.TexCoord2f(u[k], v[k]);
      gl.Vertex2f(x, y);
    }
    gl.End();
  }
  gl.Color4f(1, 1, 1, 1);
  engine::RestoreGlState(gl, saved);
}

float Ramp(float t, float a, float b) { return std::max(0.0f, std::min(1.0f, (t - a) / (b - a))); }

uint32_t Bgr(float r, float g, float b) {
  return static_cast<uint32_t>(r * 255) | static_cast<uint32_t>(g * 255) << 8 | static_cast<uint32_t>(b * 255) << 16;
}

// Acid leaves a puddle for a while; the burnt smoke a little, the melting steam.
void DrawPuffs(bool floor) {
  std::vector<engine::SoftPuff> out;
  const uint64_t area = engine::WorldPassArea();
  if (g_dead.empty() || !area || engine::SceneShown(area) < 0.04f) return;
  for (const auto& [id, c] : g_dead) {
    const float t = Age(c);
    const bool acid = c.death == Death::Acid;
    if (t > 16 || (!acid && (floor || c.death != Death::Burnt))) continue;
    engine::SpriteInfo s;
    if (!engine::GetSprite(id, &s) || (!s.renderable && engine::HiddenSprite(s, "death smoke"))) continue;
    const float x = float(s.x), y = float(s.y);
    const int slot = floor ? -1 : engine::CreatureDrawSlot(id);
    if (floor) {
      const float a = 0.8f * Ramp(t, 1.5f, 5) * (1 - Ramp(t, 9, 15));
      if (a <= 0) continue;
      for (int i = 0; i < 4; ++i) {
        const float th = 1.7f * float(i) + float(c.seed % 7), r = i ? 9.0f : 0.0f, grow = 0.5f + 0.5f * Ramp(t, 1, 4);
        out.push_back({x + std::cos(th) * r * 1.6f, y + std::sin(th) * r * 0.6f, (i ? 13.0f : 24.0f) * grow, (i ? 6.0f : 11.0f) * grow,
                       Bgr(i & 1 ? 0.17f : 0.12f, i & 1 ? 0.19f : 0.14f, 0.06f), 0.55f * a, float(i) * 3.1f + float(c.seed % 31), x, y});
      }
      continue;
    }
    const float from = acid ? 0.6f : 0.8f, to = acid ? 4.8f : 7.0f;
    for (int i = 0; i < 6; ++i) {  // each puff goes up again and again until the end
      const float span = 1.7f, at = t - from - span * float(i) / 6;
      if (at < 0) continue;
      const float n = std::floor(at / span), k = at / span - n, start = t - k * span;
      if (start > to) continue;
      const float h = std::fabs(std::sin(float(c.seed % 101) + 12.9f * float(i) + 78.2f * n)), fade = 1 - Ramp(start, from, to + 0.5f);
      const float a = (acid ? 0.16f : 0.26f) * std::sin(3.1416f * k) * (0.35f + 0.65f * fade);
      const float size = 6 + 11 * k;
      out.push_back({x + (h - 0.5f) * 44 + 5 * std::sin(k * 3 + float(i)), y - 4 - 34 * k, size, size * 0.9f,
                     acid ? Bgr(0.55f, 0.72f, 0.32f) : Bgr(0.20f, 0.19f, 0.18f), a, float(i) + 7 * n, x, y, slot});
    }
  }
  if (!out.empty() && !floor) engine::OcclusionWant();
  if (!out.empty()) engine::DrawSoftPuffs(out.data(), int(out.size()));
}

void DrawFloor() {
  if (!g_in) return;
  DrawPuffs(true);
  DrawPieces(true);
}
void DrawAir() {
  if (!g_in) return;
  DrawPieces(false);
  DrawPuffs(false);
}

// --- probes -----------------------------------------------------------------------------------------------------
// PSTF_Deaths([gibs[, stone[, elements]]]) -> gibs, stone, elements on, bodies with a look now, pieces, pieces on the floor, bodies drawn changed,
// hidden draws, broken up, broken up out of sight, hit points the last killing blow left, HD pieces in use.
int __cdecl LuaDeaths(engine::LuaState* L) {
  bool* const set[] = {&g_opt.gibs, &g_opt.stone, &g_opt.elements};
  for (int i = 0; i < 3; ++i)
    if (const double v = engine::LuaNumberArg(L, i + 1, -1); v >= 0) *set[i] = v != 0;
  const auto down = std::count_if(g_pieces.p.begin(), g_pieces.p.end(), [](const Piece& q) { return q.landed; });
  for (bool* b : set) engine::LuaPushNumber(L, *b ? 1 : 0);
  engine::LuaPushNumber(L, double(g_dead.size()));
  engine::LuaPushNumber(L, double(g_pieces.p.size()));
  engine::LuaPushNumber(L, double(down));
  for (uint64_t n : {g_shaded, g_hidden, g_broke, g_unseen}) engine::LuaPushNumber(L, double(n));
  engine::LuaPushNumber(L, g_last_kill_hp);
  engine::LuaPushNumber(L, g_hd_effects && g_atlas_tex[1] ? 1 : 0);
  engine::LuaPushNumber(L, engine::KeptPlaces());
  return 13;
}
// PSTF_DeathOf(id) -> name of its death ("none"), seconds of it, broken up, its mark in LOCALS.
int __cdecl LuaDeathOf(engine::LuaState* L) {
  const int32_t id = static_cast<int32_t>(engine::LuaNumberArg(L, 1, -1));
  const Corpse* c = Find(id);
  engine::LuaPushString(L, DeathName(c ? c->death : Death::None));
  engine::LuaPushNumber(L, c ? Age(*c) : -1);
  engine::LuaPushNumber(L, c && c->broken ? 1 : 0);
  engine::LuaPushNumber(L, ReadMark(id));
  return 4;
}

bool Install() {
  if (g_in) return true;
  std::vector<uint8_t> t = ReadBytes(std::string(DataDir()) + "\\assets\\gore\\hitmat.2da");
  gore::ParseHitmat(std::string(t.begin(), t.end()), &g_table);
  t = ReadBytes(std::string(DataDir()) + "\\assets\\gore\\hitarmor.tsv");
  gore::ParseArmorList(std::string(t.begin(), t.end()), &g_table);
  g_pieces.rng.s = static_cast<uint32_t>(plat::TickMs()) | 1u;
  if (!engine::InstallSpriteDrawHook() || !engine::InstallGlowGather() || !engine::InstallWorldPreDraw(&PreDraw) ||
      !engine::InstallWorldFloor(&DrawFloor) || !engine::InstallWorldComposite(&DrawAir, 41)) {
    Log("deaths: off, the engine's draw code differs");
    return false;
  }
  if (!engine::InstallKillListener(&OnKill)) return false;
  net::On(net::NetMsg::Death, &FarDeath);
  g_bloodless_death = &Bloodless;
  engine::SetBodyLook(&Want, &Begin, &DrawLook);
  engine::SetDrawPose(&Pose);
  engine::SetKeepPlace(&KeepsPlace);
  g_loading = std::async(std::launch::async, &LoadAtlases);
  dev::AddLuaFunction("PSTF_Deaths", &LuaDeaths);
  dev::AddLuaFunction("PSTF_DeathOf", &LuaDeathOf);
  g_in = true;
  Log("deaths: installed (gibs %d, petrify %d, elements %d)", g_opt.gibs, g_opt.stone, g_opt.elements);
  return true;
}

// core/hit_fx.h: a blow of cold (modules/statusfx).
bool IceChips(int32_t id, float power) {
  engine::SpriteInfo s;
  if (!Install() || !engine::GetSprite(id, &s)) return false;
  int x = s.x, y = s.y;
  engine::InterpDrawPos(id, &x, &y);
  const int h = engine::SpriteTextHeight(id);
  g_pieces.Chips(id, float(x), float(y), h > 0 ? float(h) : 70.0f, power);
  return true;
}

void Live(std::string_view id, int v) {
  if (v && !Install()) return LiveFailed();
  (id == "deaths.gibs" ? g_opt.gibs : id == "deaths.petrify" ? g_opt.stone : g_opt.elements) = v != 0;
  for (auto it = g_dead.begin(); it != g_dead.end();) {
    if (Allowed(it->second.death, g_opt)) {
      ++it;
      continue;
    }
    g_pieces.Release(it->first);
    it = g_dead.erase(it);
  }
  Log("deaths: %.*s = %d from the options panel", static_cast<int>(id.size()), id.data(), v);
}

}  // namespace

void InstallDeaths(const IniMap& ini) {
  g_opt.gibs = IniBool(ini, "deaths.gibs", true);
  g_opt.stone = IniBool(ini, "deaths.petrify", true);
  g_opt.elements = IniBool(ini, "deaths.elements", true);
  g_ice_chips = &IceChips;
  if (!Watching()) Log("deaths: disabled in ini");
  else if (!Install()) g_opt = {false, false, false};
  for (const char* id : {"deaths.gibs", "deaths.petrify", "deaths.elements"}) RegisterLive(id, &Live);
}

}  // namespace pstf::deaths
