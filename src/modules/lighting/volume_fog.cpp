// SPDX-License-Identifier: GPL-2.0-or-later
#include "modules/lighting/volume_fog.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "core/log.h"
#include "core/perf.h"
#include "engine/gl_world.h"
#include "modules/lighting/volume_glsl.h"

namespace pstf::lighting {
namespace {
constexpr unsigned kTex2D = 0x0DE1, kTexture0 = 0x84C0, kFramebuffer = 0x8D40, kColorAttach0 = 0x8CE0, kFbComplete = 0x8CD5,
                   kRgba = 0x1908, kRgba16F = 0x881A, kFloat = 0x1406, kMinFilter = 0x2801, kMagFilter = 0x2800, kNearest = 0x2600,
                   kWrapS = 0x2802, kWrapT = 0x2803, kClampEdge = 0x812F, kBlend = 0x0BE2, kOneMinusSrcAlpha = 0x0303, kFuncAdd = 0x8006,
                   kQuads = 7, kVertexShader = 0x8B31, kFragmentShader = 0x8B30, kCompileStatus = 0x8B81, kLinkStatus = 0x8B82;

unsigned Compile(const engine::Gl& gl, unsigned kind, const char* src, const char* what) {
  const unsigned s = gl.CreateShader(kind);
  gl.ShaderSource(s, 1, &src, nullptr);
  gl.CompileShader(s);
  int ok = 0;
  gl.GetShaderiv(s, kCompileStatus, &ok);
  if (ok) return s;
  char buf[1024] = {};
  gl.GetShaderInfoLog(s, sizeof buf - 1, nullptr, buf);
  Log("lighting: volumetric fog: %s shader failed: %s", what, buf);
  gl.DeleteShader(s);
  return 0;
}
unsigned Link(const engine::Gl& gl, const char* fs, const char* what) {
  const unsigned v = Compile(gl, kVertexShader, kVolVs, what), f = Compile(gl, kFragmentShader, fs, what);
  if (!v || !f) return 0;
  const unsigned p = gl.CreateProgram();
  gl.AttachShader(p, v);
  gl.AttachShader(p, f);
  gl.LinkProgram(p);
  gl.DeleteShader(v);
  gl.DeleteShader(f);
  int ok = 0;
  gl.GetProgramiv(p, kLinkStatus, &ok);
  if (ok) return p;
  char buf[1024] = {};
  gl.GetProgramInfoLog(p, sizeof buf - 1, nullptr, buf);
  Log("lighting: volumetric fog: %s program failed: %s", what, buf);
  return 0;
}
void Quad(const engine::Gl& gl, float x0, float y0, float x1, float y1) {
  gl.Begin(kQuads);
  gl.Vertex2f(x0, y0);
  gl.Vertex2f(x1, y0);
  gl.Vertex2f(x1, y1);
  gl.Vertex2f(x0, y1);
  gl.End();
}
void Bind(const engine::Gl& gl, int unit, unsigned tex) {
  gl.ActiveTexture(kTexture0 + unsigned(unit));
  gl.BindTexture(kTex2D, tex);
}
// Units: 0..2 the layers, 3 height, 4 creatures, 5 coverage, 6 and 7 what else a pass reads; Show() needs three more (8..10).
enum : int { kD0, kD1, kD2, kHeight, kInfo, kCov, kExtra, kExtra2, kAir, kEmis, kFxm };
}  // namespace

int VolumeFog::Program::At(const engine::Gl& gl, const char* name) const {
  for (const auto& k : known)
    if (k.first == name) return k.second;  // the same literal, so the same pointer
  known.push_back({name, gl.GetUniformLocation(id, name)});
  return known.back().second;
}

bool VolumeFog::SetUp(const engine::Gl& gl) {
  if (ready_ || failed_) return ready_;
  perf::Scope timed("volumetric fog set-up (shaders)");
  failed_ = true;
  density_.id = Link(gl, kVolDensityFs, "layers");
  ambient_.id = Link(gl, kVolAmbientFs, "ambient");
  light_.id = Link(gl, kVolLightFs, "light");
  blur_.id = Link(gl, kVolBlurFs, "blur");
  show_.id = Link(gl, kVolShowFs, "show");
  if (!density_.id || !ambient_.id || !light_.id || !blur_.id || !show_.id) {
    Log("lighting: volumetric fog: off, the flat fog stays");
    return false;
  }
  auto texture = [&](unsigned* t) {
    gl.GenTextures(1, t);
    gl.BindTexture(kTex2D, *t);
    gl.TexParameteri(kTex2D, kMinFilter, kNearest);
    gl.TexParameteri(kTex2D, kMagFilter, kNearest);
    gl.TexParameteri(kTex2D, kWrapS, kClampEdge);
    gl.TexParameteri(kTex2D, kWrapT, kClampEdge);
  };
  gl.ActiveTexture(kTexture0);
  for (unsigned& t : dens_) texture(&t);
  for (unsigned& t : vol_) texture(&t);
  gl.GenFramebuffers(1, &dens_fbo_);
  gl.GenFramebuffers(2, vol_fbo_);
  for (const Program* p : {&density_, &show_, &light_}) {
    gl.UseProgram(p->id);
    for (int i = 0; i <= kSlices; ++i) {
      const std::string at = "[" + std::to_string(i) + "]";
      gl.Uniform1f(gl.GetUniformLocation(p->id, ("u_edge" + at).c_str()), SliceEdge(i));
      gl.Uniform1f(gl.GetUniformLocation(p->id, ("u_fall" + at).c_str()), atmosphere::FogFall(SliceEdge(i)));
    }
  }
  failed_ = false;
  return ready_ = true;
}

bool VolumeFog::Targets(const engine::Gl& gl, int vw, int vh) {
  const int scale = VolumeScale(vw, vh), w = (vw + scale - 1) / scale, h = (vh + scale - 1) / scale;
  scale_ = scale;
  if (w == w_ && h == h_) return true;
  gl.ActiveTexture(kTexture0);
  auto size = [&](unsigned t) {
    gl.BindTexture(kTex2D, t);
    gl.TexImage2D(kTex2D, 0, kRgba16F, w, h, 0, kRgba, kFloat, nullptr);
  };
  bool ok = true;
  gl.BindFramebuffer(kFramebuffer, dens_fbo_);
  unsigned all[3];
  for (int i = 0; i < 3; ++i) {
    size(dens_[i]);
    all[i] = kColorAttach0 + unsigned(i);
    gl.FramebufferTexture2D(kFramebuffer, all[i], kTex2D, dens_[i], 0);
  }
  gl.DrawBuffers(3, all);  // kept by this framebuffer object
  ok = gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
  for (int i = 0; i < 2; ++i) {
    size(vol_[i]);
    gl.BindFramebuffer(kFramebuffer, vol_fbo_[i]);
    gl.FramebufferTexture2D(kFramebuffer, kColorAttach0, kTex2D, vol_[i], 0);
    ok = ok && gl.CheckFramebufferStatus(kFramebuffer) == kFbComplete;
  }
  if (!ok) {
    Log("lighting: volumetric fog: off, a buffer of %dx%d can't be drawn to; the flat fog stays", w, h);
    ready_ = false;
    failed_ = true;
    return false;
  }
  w_ = w;
  h_ = h;
  Log("lighting: volumetric fog: %dx%d for a view of %dx%d, %d layers", w, h, vw, vh, kSlices);
  return true;
}

void VolumeFog::Common(const engine::Gl& gl, const Program& p, const VolumeScene& s) const {
  gl.Uniform1f(p.At(gl, "u_scale"), float(scale_));
  gl.Uniform4f(p.At(gl, "u_map"), s.vm.ax, s.vm.ay, s.vm.bx, s.vm.by);
  gl.Uniform2f(p.At(gl, "u_vpOrigin"), float(s.vx), float(s.vy));
  gl.Uniform2f(p.At(gl, "u_vpSize"), float(s.vw), float(s.vh));
  gl.Uniform1i(p.At(gl, "u_height"), kHeight);
  gl.Uniform1i(p.At(gl, "u_hasHeight"), s.height_tex ? 1 : 0);
  gl.Uniform1f(p.At(gl, "u_texel"), float(std::max(1, s.height_texel)));
  gl.Uniform1i(p.At(gl, "u_wallH"), s.wall_heights >= 0 ? s.wall_heights : int(kHeight));
  gl.Uniform1i(p.At(gl, "u_wallHOn"), s.wall_heights >= 0 ? 1 : 0);
  gl.Uniform1i(p.At(gl, "u_info"), kInfo);
  gl.Uniform1i(p.At(gl, "u_sprites"), s.info_tex ? 1 : 0);
  gl.Uniform1i(p.At(gl, "u_cov"), kCov);
  gl.Uniform1i(p.At(gl, "u_covValid"), s.cov_tex ? 1 : 0);
  Bind(gl, kHeight, s.height_tex);
  Bind(gl, kInfo, s.info_tex);
  Bind(gl, kCov, s.cov_tex);
}

bool VolumeFog::Build(const engine::Gl& gl, const VolumeScene& s) {
  lights_ = shadowed_ = 0;
  if (!SetUp(gl) || !Targets(gl, s.vw, s.vh)) return false;
  const float fw = float(w_), fh = float(h_);
  gl.Disable(kBlend);
  gl.ColorMask(1, 1, 1, 1);
  gl.Viewport(0, 0, w_, h_);
  // the layers
  gl.BindFramebuffer(kFramebuffer, dens_fbo_);
  gl.UseProgram(density_.id);
  gl.Uniform2f(density_.At(gl, "u_target"), fw, fh);
  Common(gl, density_, s);
  gl.Uniform2f(density_.At(gl, "u_air"), s.air.fog, s.air.haze);
  gl.Uniform1f(density_.At(gl, "u_airTime"), float(s.air.time));
  gl.Uniform1f(density_.At(gl, "u_airWind"), s.air.wind);
  Quad(gl, 0, 0, fw, fh);
  auto layers = [&](const Program& p) {
    gl.Uniform1i(p.At(gl, "u_d0"), kD0);
    gl.Uniform1i(p.At(gl, "u_d1"), kD1);
    gl.Uniform1i(p.At(gl, "u_d2"), kD2);
    for (int i = 0; i < 3; ++i) Bind(gl, i, dens_[i]);
  };
  // the area's own light
  gl.BindFramebuffer(kFramebuffer, vol_fbo_[0]);
  gl.UseProgram(ambient_.id);
  gl.Uniform2f(ambient_.At(gl, "u_target"), fw, fh);
  layers(ambient_);
  gl.Uniform3f(ambient_.At(gl, "u_ambient"), s.ambient.r, s.ambient.g, s.ambient.b);
  gl.Uniform3f(ambient_.At(gl, "u_airTint"), s.air.tint.r, s.air.tint.g, s.air.tint.b);
  Quad(gl, 0, 0, fw, fh);
  if (!s.lights || s.lights->empty() || s.air.volume_light <= 0) return true;
  // the lamps and spells
  gl.UseProgram(light_.id);
  gl.Uniform2f(light_.At(gl, "u_target"), fw, fh);
  Common(gl, light_, s);
  layers(light_);
  gl.Uniform3f(light_.At(gl, "u_airTint"), s.air.tint.r, s.air.tint.g, s.air.tint.b);
  gl.Uniform1i(light_.At(gl, "u_steps"), s.steps);
  gl.Uniform1f(light_.At(gl, "u_postK"), s.post_k);
  gl.Uniform1i(light_.At(gl, "u_walls"), kExtra);
  Bind(gl, kExtra, s.light_walls_tex);
  gl.Enable(kBlend);
  gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
  gl.BlendFuncSeparate(1, 1, 0, 1);  // the share of the pixel stays as it is
  static const char* const kPost[kMostPosts] = {"u_post[0]", "u_post[1]", "u_post[2]", "u_post[3]", "u_post[4]", "u_post[5]", "u_post[6]", "u_post[7]"};
  static const char* const kWall[8] = {"u_wallW[0]", "u_wallW[1]", "u_wallW[2]", "u_wallW[3]", "u_wallW[4]", "u_wallW[5]", "u_wallW[6]", "u_wallW[7]"};
  std::vector<std::pair<float, const Post*>> near;
  for (const VolumeLight& l : *s.lights) {
    Rect r;
    if (!FootprintInBuffer(s.vm, l.at, float(scale_), w_, h_, &r)) continue;
    near.clear();
    for (const Post& p : s.posts) {
      const float dx = p.x - l.at.x, dy = (p.y - l.at.y) / kFloorSlant, d = dx * dx + dy * dy;
      if (d < l.at.radius * l.at.radius && !InTheLight(p, l.at.x, l.at.y)) near.push_back({d, &p});
    }
    std::sort(near.begin(), near.end());
    const int n = std::min(int(near.size()), kMostPosts);
    for (int i = 0; i < n; ++i) {
      const Post& p = *near[size_t(i)].second;
      gl.Uniform4f(light_.At(gl, kPost[i]), p.x, p.y, p.radius, p.height);
    }
    gl.Uniform1i(light_.At(gl, "u_posts"), n);
    const bool walled = s.light_walls_tex && l.wall_bits;
    gl.Uniform1i(light_.At(gl, "u_wallOn"), walled ? 1 : 0);
    for (int i = 0; walled && i < 8; ++i)
      gl.Uniform4f(light_.At(gl, kWall[i]), l.wall[i * 4], l.wall[i * 4 + 1], l.wall[i * 4 + 2], l.wall[i * 4 + 3]);
    gl.Uniform4f(light_.At(gl, "u_lightPos"), l.at.x, l.at.y, l.at.z, l.at.radius);
    const float k = s.air.volume_light;
    gl.Uniform3f(light_.At(gl, "u_lightColor"), l.colour.r * k, l.colour.g * k, l.colour.b * k);
    Quad(gl, r.x0, r.y0, r.x1, r.y1);
    ++lights_;
    if (n) ++shadowed_;
  }
  gl.Disable(kBlend);
  if (!lights_) return true;
  gl.UseProgram(blur_.id);
  gl.Uniform2f(blur_.At(gl, "u_target"), fw, fh);
  gl.Uniform1i(blur_.At(gl, "u_src"), kD0);
  gl.Uniform1i(blur_.At(gl, "u_d2"), kD2);
  Bind(gl, kD2, dens_[2]);
  for (int i = 0; i < 2; ++i) {
    gl.BindFramebuffer(kFramebuffer, vol_fbo_[1 - i]);
    Bind(gl, kD0, vol_[i]);
    gl.Uniform2f(blur_.At(gl, "u_dir"), i ? 0.0f : 1.0f, i ? 1.0f : 0.0f);
    Quad(gl, 0, 0, fw, fh);
  }
  return true;
}

void VolumeFog::Show(const engine::Gl& gl, const VolumeScene& s, unsigned fbo, float side0, float side1, bool measure) {
  if (!ready_) return;
  gl.BindFramebuffer(kFramebuffer, fbo);
  gl.Viewport(s.vx, s.vy, s.vw, s.vh);
  gl.UseProgram(show_.id);
  gl.Uniform2f(show_.At(gl, "u_target"), float(s.vw), float(s.vh));
  Common(gl, show_, s);
  gl.Uniform1i(show_.At(gl, "u_src"), kD0);
  gl.Uniform1i(show_.At(gl, "u_d2"), kD2);
  gl.Uniform1i(show_.At(gl, "u_airLight"), kAir);
  gl.Uniform1i(show_.At(gl, "u_emis"), kEmis);
  gl.Uniform1i(show_.At(gl, "u_emisValid"), s.emis_tex ? 1 : 0);
  gl.Uniform1i(show_.At(gl, "u_fxm"), kFxm);
  gl.Uniform1i(show_.At(gl, "u_fxmValid"), s.fxm_tex ? 1 : 0);
  gl.Uniform2f(show_.At(gl, "u_side"), side0, side1);
  gl.Uniform1i(show_.At(gl, "u_measure"), measure ? 1 : 0);
  Bind(gl, kD0, vol_[0]);
  Bind(gl, kD2, dens_[2]);
  Bind(gl, kAir, s.air_tex);
  Bind(gl, kEmis, s.emis_tex);
  Bind(gl, kFxm, s.fxm_tex);
  if (measure) {
    gl.Disable(kBlend);
    gl.ColorMask(1, 0, 0, 0);
  } else {
    gl.Enable(kBlend);
    gl.BlendEquationSeparate(kFuncAdd, kFuncAdd);
    gl.BlendFuncSeparate(1, kOneMinusSrcAlpha, 0, 1);  // premultiplied; the picture keeps its alpha
  }
  Quad(gl, 0, 0, float(s.vw), float(s.vh));
  gl.Disable(kBlend);
  gl.ColorMask(1, 1, 1, 1);
  gl.ActiveTexture(kTexture0);
}

}  // namespace pstf::lighting
