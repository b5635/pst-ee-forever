// SPDX-License-Identifier: GPL-2.0-or-later
// statusfx: which state plays which effect, the effects' timing (ported NWN emitter numbers), where they
// draw, and which engine colour glows end.
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "mini_test.h"
#include "modules/statusfx/statusfx_logic.h"

using namespace pstf::statusfx;

namespace {
bool Near(double a, double b, double eps = 1e-3) { return std::fabs(a - b) <= eps; }
void Run(System& s, float seconds, float dt = 1.0f / 30) {
  for (float t = 0; t < seconds - 1e-4f; t += dt) s.Update(dt);
}
int CountCell(const System& s, int lo, int hi) {
  int n = 0;
  for (const Particle& q : s.p) n += q.cell >= lo && q.cell < hi;
  return n;
}
int CountStrip(const System& s, uint8_t strip) {
  int n = 0;
  for (const Particle& q : s.p) n += q.strip == strip;
  return n;
}
EffectInfo Eff(uint64_t key, int op, uint32_t type, const char* parent, const char* res = "", bool equipped = false) {
  EffectInfo e;
  e.key = key;
  e.opcode = op;
  e.type = type;
  e.parent = parent;
  e.res = res;
  e.equipped = equipped;
  return e;
}
bool Has(const std::vector<uint64_t>& v, uint64_t k) {
  for (uint64_t x : v)
    if (x == k) return true;
  return false;
}
}  // namespace

TEST_CASE("statusfx: effect names round trip") {
  for (int i = 0; i < static_cast<int>(Fx::Count); ++i) {
    Fx f;
    CHECK(FxFromName(FxName(static_cast<Fx>(i)), &f));
    CHECK(f == static_cast<Fx>(i));
  }
  Fx f;
  CHECK(FxFromName("MANTLE", &f) && f == Fx::Mantle);
  CHECK(!FxFromName("pulse", &f));
  CHECK(IsLoop(Fx::Fear) && IsLoop(Fx::StunLoop) && !IsLoop(Fx::Stun) && !IsLoop(Fx::Mantle));
  CHECK(IsLoop(Fx::Confuse) && !IsDamageFx(Fx::Confuse) && FxFromName("confuse", &f) && f == Fx::Confuse);
}

TEST_CASE("statusfx: BG2 rings are chosen from the STATE bits and death clears them") {
  Toggles on;
  Bg2Rings r = Bg2RingsFor(0, on, true);
  CHECK(!r.horror && !r.confusion);
  r = Bg2RingsFor(kStatePanic, on, true);
  CHECK(r.horror && !r.confusion);
  r = Bg2RingsFor(kStateConfused, on, true);
  CHECK(!r.horror && r.confusion);
  r = Bg2RingsFor(kStatePanic | kStateConfused, on, true);
  CHECK(r.horror && r.confusion);
  r = Bg2RingsFor(kStatePanic | kStateConfused, on, false);  // style off
  CHECK(!r.horror && !r.confusion);
  r = Bg2RingsFor(kStatePanic | kStateConfused | kStateDead, on, true);
  CHECK(!r.horror && !r.confusion);
  on.fear = false;
  r = Bg2RingsFor(kStatePanic | kStateConfused, on, true);
  CHECK(!r.horror && r.confusion);
  on.fear = true, on.confusion = false;
  r = Bg2RingsFor(kStatePanic | kStateConfused, on, true);
  CHECK(r.horror && !r.confusion);

  // While bg2 is on the module hands fear/confusion to the engine and sets these two watcher switches off:
  // no statusfx particles for those states. Poison is not part of the BG2 option and keeps its own acid.
  Toggles quiet;
  quiet.fear = quiet.confusion = false;
  System s;
  Watcher w;
  w.on = quiet;
  w.Step(1, kStatePanic, 0.0, &s);
  w.Step(2, kStateConfused, 0.0, &s);
  CHECK(!s.Active(Fx::Fear, 1) && !s.Active(Fx::Confuse, 2));
  w.on.poison = true;
  w.Step(3, kStatePoisoned, 0.0, &s);
  CHECK(s.Active(Fx::Acid, 3));
}

TEST_CASE("statusfx: states start, hold and stop their effects") {
  System s;  Watcher w;
  w.Step(7, kStatePanic, 0.0, &s);
  CHECK(s.Active(Fx::Fear, 7));
  w.Step(7, kStatePanic, 1.0, &s);
  CHECK(s.inst.size() == 1);  // a held loop is not started twice
  w.Step(7, 0, 2.0, &s);
  CHECK(!s.Active(Fx::Fear, 7));
  w.Step(8, kStateStunned, 0.0, &s);
  CHECK(s.Active(Fx::Stun, 8) && s.Active(Fx::StunLoop, 8));
  w.Step(8, kStateStunned | kStateDead, 0.5, &s);  // a dead creature shows nothing
  CHECK(!s.Active(Fx::StunLoop, 8));
}

TEST_CASE("statusfx: impacts without a loop repeat while the state lasts") {
  System s;
  Watcher w;
  w.repeat = 6;
  w.Step(3, kStateBlind | kStatePoisoned | kStateSilenced, 10.0, &s);
  CHECK(s.inst.size() == 3);
  s.Update(2.0f);  // impacts end by themselves
  CHECK(s.inst.empty());
  w.Step(3, kStateBlind | kStatePoisoned | kStateSilenced, 15.9, &s);
  CHECK(s.inst.empty());
  w.Step(3, kStateBlind | kStatePoisoned | kStateSilenced, 16.0, &s);
  CHECK(s.inst.size() == 3);
  CHECK(s.Active(Fx::Blind, 3) && s.Active(Fx::Acid, 3) && s.Active(Fx::Sonic, 3));
  Watcher once;
  once.repeat = 0;
  System s2;
  once.Step(3, kStateBlind, 0.0, &s2);
  s2.Update(2.0f);
  once.Step(3, kStateBlind, 100.0, &s2);
  CHECK(s2.inst.empty());
}

TEST_CASE("statusfx: ini toggles keep a state's effect off") {
  System s;
  Watcher w;
  w.on.fear = false;
  w.on.poison = false;
  w.Step(1, kStatePanic | kStatePoisoned, 0.0, &s);
  CHECK(s.inst.empty());
}

TEST_CASE("statusfx: stun impact = stars round the head and a lightning burst, gone in 2 s") {
  System s;
  s.Start(Fx::Stun, 5);
  Run(s, 0.5f);
  const int bolts = CountCell(s, kBolt, kBolt + 4), stars = CountCell(s, kGlint, kGlint + 4);
  CHECK(bolts > 20 && bolts < 50);  // 120/s living 0.3 s: ~36 at any moment
  CHECK(stars >= 4);
  std::vector<Quad> q;
  Anchor a;
  a.x = 500, a.y = 400, a.head_px = 70;
  s.Draw(5, a, &q);
  CHECK(!q.empty());
  const float ppm = PxPerMetre(70);
  CHECK(Near(ppm, 70 / (1.9 * kCosE), 1e-3));
  for (const Quad& d : q) {
    if (d.cell >= kBolt) continue;  // stars: on the 0.5 m circle at the head
    const float head = (kHeadM + 0.05f) * kCosE * ppm;
    CHECK(d.y >= a.y - head - 0.5f * kSinE * ppm - 0.5f && d.y <= a.y - head + 0.5f * kSinE * ppm + 0.5f);
    CHECK(std::fabs(d.x - a.x) <= 0.5f * ppm + 0.5f);
  }
  Run(s, 1.6f);
  CHECK(s.inst.empty());
  CHECK(s.p.empty());
}

TEST_CASE("statusfx: silence bursts once at 0.6 s: one white glint and five smoke puffs") {
  System s;
  s.Start(Fx::Sonic, 2);
  Run(s, 0.55f);  // 17 frames: 0.567 s
  CHECK(CountCell(s, kBurst, kBurst + 1) == 0);
  Run(s, 0.06f);
  CHECK(CountCell(s, kBurst, kBurst + 1) == 1);
  CHECK(CountStrip(s, kSmokeStrip) == 5);
  for (const Particle& q : s.p)
    if (q.cell == kBurst) CHECK(Near(q.r0, 1) && Near(q.g0, 1) && Near(q.b0, 1));
  Run(s, 0.3f);
  CHECK(CountCell(s, kBurst, kBurst + 1) == 0);
}

TEST_CASE("statusfx: spell mantle = 48 panes round the body, gone by 0.86 s") {
  System s;
  s.Start(Fx::Mantle, 9);
  s.Update(1.0f / 30);
  CHECK(CountCell(s, kShard, kShard + 1) == 48);
  CHECK(CountCell(s, kGlow, kGlow + 1) == 1);
  Run(s, 0.4f);
  std::vector<Quad> q;
  Anchor a;
  a.head_px = 70;
  s.Draw(9, a, &q);
  int panes = 0;
  for (const Quad& d : q) panes += d.cell == kShard;
  CHECK(panes == 48);  // all showing at 0.43 s
  Run(s, 0.45f);
  CHECK(CountCell(s, kShard, kShard + 1) == 0);
}

TEST_CASE("statusfx: flipbook cells lie inside the atlas and do not overlap") {
  for (int i = 1; i < kStripCount; ++i) {
    const StripDef& a = kStrips[i];
    const int ax1 = a.x + a.cols * a.w, ay1 = a.y + (a.n + a.cols - 1) / a.cols * a.h;
    CHECK(a.n > 1 && ax1 <= kVfxW && ay1 <= kVfxH);
    for (int j = i + 1; j < kStripCount; ++j) {
      const StripDef& b = kStrips[j];
      const int bx1 = b.x + b.cols * b.w, by1 = b.y + (b.n + b.cols - 1) / b.cols * b.h;
      CHECK(ax1 <= b.x || bx1 <= a.x || ay1 <= b.y || by1 <= a.y);
    }
  }
}

TEST_CASE("statusfx: fear = one skull that hangs over the head until the fear ends, then tears apart") {
  System s;
  s.Start(Fx::Fear, 4);
  Run(s, 0.1f);
  CHECK(CountStrip(s, kSkullStrip) == 1);
  Run(s, 20.0f);
  CHECK(CountStrip(s, kSkullStrip) == 1);
  std::vector<Quad> q;
  Anchor a;
  s.Draw(4, a, &q);
  for (size_t i = 1; i < q.size(); ++i) CHECK(q[i - 1].layer <= q[i].layer);
  auto skull = [&] {
    for (const Quad& d : q)
      if (d.strip == kSkullStrip) return d;
    return Quad{};
  };
  CHECK(skull().frame >= 3.9f && skull().frame <= 8.1f);  // whole, screaming
  CHECK(skull().y + skull().h * 0.3f < a.y - 70);         // its chin clear of the head
  // 60 % of the old 1.25 m skull (the NWN number read too big over a PST sprite)
  CHECK(Near(skull().h, 0.75f * PxPerMetre(a.head_px), 0.005f));
  for (const Quad& d : q)  // the shadow flame behind it too: nothing of fear draws at the old size
    if (d.strip == kFlameStrip || d.strip == kLickStrip) CHECK(d.h <= 2.2f * 0.6f * 1.15f * PxPerMetre(a.head_px) + 0.5f);
  CHECK(q.size() > 2 && q.back().additive && q.back().cell == kGlow);  // the eyes, over it
  s.Stop(Fx::Fear, 4);
  Run(s, 0.5f);
  q.clear();
  s.Draw(4, a, &q);
  CHECK(skull().frame > 12);
  Run(s, 0.5f);
  CHECK(CountStrip(s, kSkullStrip) == 0);
  Run(s, 2.0f);
  CHECK(s.p.empty());
  s.Start(Fx::Fear, 4);
  Run(s, 0.1f);
  s.Forget(4);
  CHECK(s.inst.empty() && s.p.empty());
}

TEST_CASE("statusfx: acid and poison run down from the chest and drip; nothing of them goes over the head") {
  for (Fx fx : {Fx::Corrode, Fx::Acid}) {
  System s;
  s.Start(fx, 1, 2.0f);
  int runs = 0, drops = 0, puddles = 0;
  std::vector<Quad> q;
  Anchor a;
  for (int i = 0; i < 150; ++i) {
    s.Update(1.0f / 30);
    for (const Particle& p : s.p) {
      CHECK(p.z <= 1.6f);
      if (p.mode == 6) {
        CHECK(p.z <= p.top_z && p.top_z >= 1.1f && p.top_z <= 1.45f);
        ++runs;
      }
      drops += p.cell == kDrop && p.mode == 4 && p.vz < 0;
      puddles += p.strip == kSplatStrip && p.mode == 2 && p.z == 0;
    }
    q.clear();
    s.Draw(1, a, &q);
    for (const Quad& d : q) CHECK(d.y - d.h * 0.5f >= a.y - a.head_px * 1.12f);
  }
  CHECK_MSG(runs > 20 && drops > 20 && puddles > 20, FxName(fx));
  CHECK(s.p.empty());
  }
}

TEST_CASE("statusfx: fire = a small burst, flames on their point, shimmer, no shock wave") {
  for (float power : {0.8f, 1.8f}) {
    System s;
    s.Start(Fx::Burn, 1, power);
    Run(s, 0.25f);
    CHECK(CountStrip(s, kBoomStrip) == 1);
    std::vector<Quad> q;
    std::vector<Warp> w;
    Anchor a;
    s.Draw(1, a, &q, &w);
    int haze = 0, shock = 0;
    for (const Warp& k : w) haze += k.kind == WarpKind::Haze, shock += k.kind == WarpKind::Shock;
    CHECK(haze == 1 && shock == 0);
    for (const Quad& d : q) CHECK(!d.mono && d.frame >= 0 && (d.strip == kNoStrip || d.frame < kStrips[d.strip].n));
  }
  System b;  // a standing flame's foot is its point
  Particle& p = b.p.emplace_back();
  p.owner = 1, p.strip = kFlameStrip, p.base = true, p.size0 = p.size1 = 1, p.life = 1;
  std::vector<Quad> q;
  Anchor a;
  b.Draw(1, a, &q);
  CHECK(q.size() == 1 && Near(q[0].y + q[0].h * 0.5f, a.y) && Near(q[0].w * 2, q[0].h));
}

TEST_CASE("statusfx: a fire hit is no bigger than the others and has more smoke than fire") {
  // area of what is drawn, summed over the effect (m2 s at power 1), fire and smoke apart
  auto shown = [](Fx fx, float* smoke) {
    float fire = 0;
    *smoke = 0;
    for (int run = 0; run < 20; ++run) {
      System s;
      s.rng.s += uint32_t(run) * 7919u;
      s.Start(fx, 1);
      for (int k = 0; k < 60; ++k) {
        s.Update(1.0f / 30);
        for (const Particle& p : s.p) {
          if (p.age < p.delay || p.warp != WarpKind::None || p.mode == 2) continue;
          const float t = std::min(1.0f, p.age / p.life), size = p.size0 + (p.size1 - p.size0) * t, a = p.a0 + (p.a1 - p.a0) * t;
          (p.strip == kSmokeStrip ? *smoke : fire) += size * size * a / 600.0f;
        }
      }
    }
    return fire;
  };
  float smoke, other;
  const float burn = shown(Fx::Burn, &smoke), blast = shown(Fx::Blast, &other);
  CHECK_MSG(smoke > burn && smoke < burn * 3.0f, std::to_string(burn) + " fire, " + std::to_string(smoke) + " smoke");
  CHECK(burn * 3.0f < blast);  // Ignus' Fire Blast keeps its size
}

TEST_CASE("statusfx: magic fire and cold play like the plain ones in other sprites and the same colours") {
  auto strips = [](Fx fx, float t) {
    System s;
    s.Start(fx, 1);
    Run(s, t);
    std::vector<int> n(kStripCount);
    for (const Particle& p : s.p) {
      ++n[p.strip];
      CHECK(!p.mono);
      if (fx == Fx::Spectral) CHECK(p.r0 >= p.b0);  // fire, never violet
      else if (fx == Fx::Rime) CHECK(p.g0 >= p.r0);  // ice, never violet
    }
    return n;
  };
  const std::vector<int> f = strips(Fx::Burn, 0.3f), mf = strips(Fx::Spectral, 0.3f);
  CHECK(f[kBoomStrip] == 1 && f[kFlameStrip] + f[kLickStrip] >= 2 && f[kOrbStrip] + f[kGlowFlameStrip] == 0);
  CHECK(mf[kOrbStrip] == 1 && mf[kGlowFlameStrip] >= 2 && mf[kBoomStrip] + mf[kFlameStrip] + mf[kLickStrip] + mf[kSmokeStrip] == 0);
  const std::vector<int> c = strips(Fx::Frost, 0.1f), mc = strips(Fx::Rime, 0.1f);
  CHECK(c[kChunkStrip] == 0 && mc[kChunkStrip] == 0);  // the lumps of ice are BG2's, drawn by modules/deaths
  HitLight a, b;
  CHECK(DamageLight(Fx::Frost, &a) && DamageLight(Fx::Rime, &b) && a.r == b.r && a.g == b.g && a.b == b.b);
}

TEST_CASE("statusfx: a hit is over in under 2 s, however heavy; no snowflakes in the cold") {
  for (int i = 0; i < static_cast<int>(Fx::Count); ++i) {
    const Fx fx = static_cast<Fx>(i);
    if (IsLoop(fx)) continue;  // loops hold while their state lasts
    System s;
    s.Start(fx, 1, 2.0f);
    for (int k = 0; k < 56; ++k) {  // 1.87 s
      s.Update(1.0f / 30);
      for (const Particle& p : s.p)
        if (p.strip == kNoStrip && p.warp == WarpKind::None) CHECK_MSG(p.cell != kFlake, FxName(fx));
    }
    if (IsDamageFx(fx) || fx == Fx::Acid) CHECK_MSG(s.p.empty(), FxName(fx));
    Run(s, 0.1f);
    CHECK_MSG(s.p.empty() && s.inst.empty(), FxName(fx));
  }
}

TEST_CASE("statusfx: spell distortion rows; one shock wave per explosion") {
  SpellWarps w;
  w.rows = ParseSpellWarps("# note\nBOOM\tshock\t200\t80\nFI??\thaze\t150\t90\nX\tfoo\t1\t1\nICE\tfrost\t0\t50\n");
  CHECK(w.rows.size() == 2 && w.rows[0].kind == WarpKind::Shock && Near(w.rows[0].size, 2) && Near(w.rows[0].strength, 0.8));
  std::vector<Warp> out;
  w.Step({{"FIRE", 100, 100, 40, 60}, {"FIREX", 0, 0, 9, 9}}, 1.0, &out);
  CHECK(out.size() == 1 && out[0].kind == WarpKind::Haze && Near(out[0].w, 60) && out[0].y < 100);
  for (int i = 0; i < 20; ++i) {  // 1 s of the same explosion, growing: one wave, over in 0.55 s
    out.clear();
    w.Step({{"BOOM", 300, 300, 10.0f + i, 10}}, 2.0 + i * 0.05, &out);
    CHECK(out.size() == (i < 11 ? 1u : 0u));
  }
  CHECK(w.shocks == 1);
  w.Step({}, 4.0, &out);
  w.Step({{"BOOM", 300, 300, 10, 10}, {"BOOM", 900, 300, 10, 10}}, 4.1, &out);
  CHECK(w.shocks == 3);
}

TEST_CASE("statusfx: glows of other spells end after 2 s, those of a replaced state at once") {
  GlowCutter c;
  c.cut_after = 2;
  std::vector<EffectInfo> effs = {
      Eff(1, 9, 4096, "SPWI402"),           // confusion's pulse: stays 2 s
      Eff(2, 9, 4096, "FDAG"), Eff(3, 25, 4096, "FDAG"),  // a poison weapon's green pulse: replaced
      Eff(4, 9, 4096, "SWORD", "", true),   // an equipped item's own glow: never
      Eff(5, 9, 6, "SPWI402"),              // still pending: not tracked
      Eff(6, 369, 6, "SPWI115", "S115BLND"), Eff(7, 74, 4096, "SPWI115"),  // blinding overlay: blanked
      Eff(8, 369, 6, "SPPR101", "SP11BLES"),  // Blessing's sparkle: left alone
      Eff(9, 369, 6, "SPWI120", kBlankBam), Eff(10, 74, 4096, "SPWI120")};
  CutPlan p = c.Plan(1, effs, 100.0);
  CHECK(Has(p.expire, 2) && !Has(p.expire, 1) && !Has(p.expire, 4) && !Has(p.expire, 5));
  CHECK(p.blank.size() == 1 && Has(p.blank, 6));
  p = c.Plan(1, effs, 101.9);
  CHECK(!Has(p.expire, 1));
  p = c.Plan(1, effs, 102.0);
  CHECK(Has(p.expire, 1));
  CHECK(c.Tracked() == 2);  // 1 and 2 (running glows only)
  effs.erase(effs.begin());
  c.Plan(1, effs, 103.0);
  CHECK(c.Tracked() == 1);  // gone from the creature: forgotten
  c.Forget(1);
  CHECK(c.Tracked() == 0);
}

TEST_CASE("statusfx: glow_seconds 0 leaves other glows alone; a state toggled off keeps its glow") {
  GlowCutter c;
  c.cut_after = 0;
  c.on.poison = false;
  const std::vector<EffectInfo> effs = {Eff(1, 9, 4096, "SPWI402"), Eff(2, 9, 4096, "FDAG"), Eff(3, 25, 4096, "FDAG")};
  const CutPlan p = c.Plan(1, effs, 0.0);
  CHECK(p.expire.empty());
  const CutPlan q = c.Plan(1, effs, 50.0);
  CHECK(q.expire.empty());
}

// --- confusion (issue #7) ----------------------------------------------------------------------------------
namespace {
int CountSwirl(const System& s, int32_t owner) {
  int n = 0;
  for (const Particle& q : s.p) n += q.swirl && q.owner == owner;
  return n;
}
}  // namespace

TEST_CASE("statusfx: confusion = rings over the head while the state lasts; no repeat starts; gone when it ends") {
  // tbc/conditions.h names Confused by STATE bit 0x80000000 (op 128): the watcher reads the same bit
  CHECK(kStateConfused == 0x80000000u);
  System s;
  Watcher w;
  w.Step(5, kStateConfused, 0.0, &s);
  CHECK(s.Active(Fx::Confuse, 5) && s.inst.size() == 1);
  for (int i = 1; i <= 60; ++i) {  // six seconds of scans, ten a second: one loop, never started again
    w.Step(5, kStateConfused, i * 0.1, &s);
    s.Update(0.1f);
  }
  CHECK(s.inst.size() == 1 && s.Active(Fx::Confuse, 5));
  CHECK(CountSwirl(s, 5) > 60);
  w.Step(5, 0, 6.1, &s);  // expired
  CHECK(!s.Active(Fx::Confuse, 5));
  Run(s, kShowFade + 0.05f);
  CHECK(s.p.empty() && s.inst.empty());  // nothing outlasts the state by more than the fade
  w.Step(5, 0, 7.0, &s);
  CHECK(s.inst.empty());  // and it does not come back by itself
}

TEST_CASE("statusfx: confusion removed early, the creature dead, others confused on their own") {
  System s;
  Watcher w;
  w.Step(1, kStateConfused, 0.0, &s);
  w.Step(2, kStateConfused, 0.0, &s);
  w.Step(3, 0, 0.0, &s);  // not confused: nothing
  Run(s, 1.0f);
  CHECK(s.Active(Fx::Confuse, 1) && s.Active(Fx::Confuse, 2) && !s.Active(Fx::Confuse, 3));
  CHECK(CountSwirl(s, 1) > 0 && CountSwirl(s, 2) > 0 && s.Count(3) == 0);
  w.Step(1, 0, 1.0, &s);  // Remove Curse / dispel: the bit drops early
  CHECK(!s.Active(Fx::Confuse, 1) && s.Active(Fx::Confuse, 2));
  w.Step(2, kStateConfused | kStateDead, 1.0, &s);  // dead: shows nothing
  CHECK(!s.Active(Fx::Confuse, 2));
  Run(s, kShowFade + 0.05f);
  CHECK(s.p.empty());
  // a creature confused and stunned at once keeps both, each its own
  w.Step(4, kStateConfused | kStateStunned, 2.0, &s);
  CHECK(s.Active(Fx::Confuse, 4) && s.Active(Fx::StunLoop, 4) && s.Active(Fx::Stun, 4));
  w.Step(4, kStateStunned, 3.0, &s);
  CHECK(!s.Active(Fx::Confuse, 4) && s.Active(Fx::StunLoop, 4));
}

TEST_CASE("statusfx: confusion off in the ini: no rings, the state untouched; the other states still play") {
  System s;
  Watcher w;
  w.on.confusion = false;
  w.Step(1, kStateConfused | kStatePanic, 0.0, &s);
  CHECK(!s.Active(Fx::Confuse, 1) && s.Active(Fx::Fear, 1));
  CHECK(w.Bits(1) == kStatePanic);  // the watcher only reads the bit; the engine's confusion is its own
  w.on.confusion = true;  // the options panel turns it on mid-state: it starts at the next scan
  w.Step(1, kStateConfused | kStatePanic, 0.1, &s);
  CHECK(s.Active(Fx::Confuse, 1) && s.Active(Fx::Fear, 1));
  w.on.confusion = false;  // and off again: stops
  w.Step(1, kStateConfused | kStatePanic, 0.2, &s);
  CHECK(!s.Active(Fx::Confuse, 1) && s.Active(Fx::Fear, 1));
}

TEST_CASE("statusfx: creatures gone from the area are forgotten with their effects") {
  System s;
  Watcher w;
  w.Step(1, kStateConfused, 0.0, &s);
  w.Step(2, kStateConfused, 0.0, &s);
  w.Step(3, kStatePanic, 0.0, &s);
  s.Start(Fx::Burn, 4);  // a hit on a creature the watcher never saw
  Run(s, 0.5f);
  CHECK(w.Keep({1, 2, 3, 4}, &s) == 0);
  CHECK(w.Keep({2}, &s) == 3);  // 1 and 3 destroyed, 4 left the object list
  CHECK(s.Count(1) == 0 && s.Count(3) == 0 && s.Count(4) == 0 && !s.Active(Fx::Confuse, 1) && !s.Active(Fx::Fear, 3));
  CHECK(s.Active(Fx::Confuse, 2) && s.Count(2) > 0 && w.Tracked() == 1);
  w.Step(1, kStateConfused, 1.0, &s);  // the same id back again (a respawn): starts fresh
  CHECK(s.Active(Fx::Confuse, 1));
  w.Clear();  // a new area: nothing carries over
  s.Clear();
  CHECK(w.Tracked() == 0 && s.inst.empty() && s.p.empty());
}

TEST_CASE("statusfx: confusion's rings sit over the head, open up, swirl and cross; its stars ride them") {
  // the rings: centred over the head, kSwirlR wide once open, a third of that at the start; each turns
  for (int k = 0; k < kSwirlRings; ++k) {
    float x, y, z;
    SwirlPoint(k, 0, 0, &x, &y, &z);
    CHECK(Near(std::sqrt(x * x + y * y + (z - kHeadM - kSwirlZ) * (z - kHeadM - kSwirlZ)), kSwirlR * 0.35f, 0.03));
    float lo = 1e9f, hi = -1e9f, r_max = 0;
    for (float t = 1.0f; t < 3.0f; t += 0.01f) {
      SwirlPoint(k, t, 0, &x, &y, &z);
      lo = std::min(lo, z), hi = std::max(hi, z);
      r_max = std::max(r_max, std::sqrt(x * x + y * y));
    }
    CHECK(lo > kHeadM - 0.25f && hi < kHeadM + kSwirlZ + kSwirlR + 0.05f);  // over the head, not round the body
    CHECK(hi - lo > 0.3f);                               // tilted: a swirl, not a level halo like the stun's
    CHECK(r_max < kSwirlR + 0.01f);                      // no wider than the head and shoulders
  }
  float a[3], b[3];  // two rings face different ways
  SwirlPoint(0, 2.0f, 0, &a[0], &a[1], &a[2]);
  SwirlPoint(1, 2.0f, 0, &b[0], &b[1], &b[2]);
  CHECK(std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1]) + std::fabs(a[2] - b[2]) > 0.05f);
  System s;
  s.Start(Fx::Confuse, 9);
  Run(s, 3.0f);
  int dashes = 0, stars = 0, violet = 0, sparkles = 0;
  for (const Particle& q : s.p) {
    CHECK(q.swirl && q.dim_back);
    if (q.mode == 7 && q.ring < 0) {
      ++dashes;
      CHECK(q.cell == kStreak && q.r0 > 0.9f && q.g0 > 0.9f && q.b0 < 0.5f);  // yellow-green at the ring's head
    } else if (q.ring >= 0 && q.frames == 1) {
      ++stars;
      violet += q.b0 > q.r0 && q.b0 > q.g0;
      float x, y, z;  // rides its ring
      SwirlPoint(q.ring, q.ring_t0 + q.age, q.ring_off, &x, &y, &z);
      CHECK(Near(x, q.x, 1e-4) && Near(y, q.y, 1e-4) && Near(z, q.z, 1e-4));
    } else if (q.ring >= 0) {
      ++sparkles;
    }
  }
  CHECK(dashes > 3 * 48 * 0.5);  // three lines, about two thirds of a turn each
  CHECK(stars >= 6 && violet >= 2 && sparkles >= 1);  // a star = two crossed points and a core
  // drawn: everything above the feet, round the head, the lines thin dashes along the swirl
  std::vector<Quad> qs;
  Anchor an;
  an.x = 500, an.y = 500, an.head_px = 70;
  s.Draw(9, an, &qs);
  CHECK(!qs.empty());
  const float ppm = PxPerMetre(70);
  for (const Quad& d : qs) {
    CHECK(d.additive && d.layer == 2);
    CHECK(d.y < an.y - (kHeadM - 0.6f) * kCosE * ppm);
    CHECK(std::fabs(d.x - an.x) < (kSwirlR + 0.45f) * ppm);
  }
  // distinct from the others: nothing of the stun (blue stars level round the head) or the fear skull
  System st;
  st.Start(Fx::StunLoop, 9);
  Run(st, 1.0f);
  for (const Particle& q : st.p) CHECK(q.ring < 0 && !q.swirl);
  for (const Particle& q : s.p) CHECK(q.strip == kNoStrip && q.cell != kBolt);
}

TEST_CASE("statusfx: confusion's pulsing glow ends at once while the rings are on; off, it keeps the 2 s") {
  // Confusion (SPWI402): op 128 and the spell's pulse (op 9) on the same parent
  const std::vector<EffectInfo> effs = {Eff(1, 9, 4096, "SPWI402"), Eff(2, 128, 4096, "SPWI402"),
                                        Eff(3, 9, 4096, "SPPR101")};  // another spell's glow
  GlowCutter c;
  c.cut_after = 2;
  CutPlan p = c.Plan(1, effs, 0.0);
  CHECK(Has(p.expire, 1) && !Has(p.expire, 2) && !Has(p.expire, 3));  // the pulse only, never the confusion
  p = c.Plan(1, effs, 2.0);
  CHECK(Has(p.expire, 3));  // the other glow: its 2 s, as before
  GlowCutter off;
  off.cut_after = 2;
  off.on.confusion = false;
  CHECK(ReplacedStateOpcode(128, c.on) && !ReplacedStateOpcode(128, off.on));
  p = off.Plan(1, effs, 0.0);
  CHECK(p.expire.empty());
  p = off.Plan(1, effs, 2.0);
  CHECK(Has(p.expire, 1) && Has(p.expire, 3) && !Has(p.expire, 2));
  // the other states' glows still go at once (poison weapon's pulse)
  const std::vector<EffectInfo> poison = {Eff(4, 9, 4096, "FDAG"), Eff(5, 25, 4096, "FDAG")};
  p = c.Plan(2, poison, 0.0);
  CHECK(Has(p.expire, 4));
}

TEST_CASE("statusfx: px per metre follows the creature's height, clamped") {
  CHECK(Near(PxPerMetre(0), PxPerMetre(70)));
  CHECK(Near(PxPerMetre(5), 18.0));
  CHECK(Near(PxPerMetre(1000), 80.0));
}

// --- damage hits -------------------------------------------------------------------------------------------
#include "core/flash_lights.h"

TEST_CASE("statusfx: damage type bits -> hit effects (none for weapons and plain magic)") {
  Fx f[8];
  CHECK(DamageFx(0x0, f) == 0);    // crushing
  CHECK(DamageFx(0x10, f) == 0);   // piercing
  CHECK(DamageFx(0x80, f) == 0);   // missile
  CHECK(DamageFx(0x100, f) == 0);  // slashing
  CHECK(DamageFx(0x40, f) == 0);   // magic
  CHECK(DamageFx(0x8, f) == 1 && f[0] == Fx::Burn);
  CHECK(DamageFx(0x200, f) == 1 && f[0] == Fx::Spectral);  // magic fire: its own flame, no plain fire
  CHECK(DamageFx(0x208, f) == 1 && f[0] == Fx::Spectral);
  CHECK(DamageFx(0x2, f) == 1 && f[0] == Fx::Frost);
  CHECK(DamageFx(0x400, f) == 1 && f[0] == Fx::Rime);      // magic cold
  CHECK(DamageFx(0x402, f) == 1 && f[0] == Fx::Rime);
  CHECK(DamageFx(0x4, f) == 1 && f[0] == Fx::Shock);
  CHECK(DamageFx(0x1, f) == 1 && f[0] == Fx::Corrode);
  CHECK(DamageFx(0x20, f) == 1 && f[0] == Fx::Toxin);
  CHECK(DamageFx(0x800, f) == 1 && f[0] == Fx::Daze);
  CHECK(DamageFx(0x8 | 0x4, f) == 2 && f[0] == Fx::Burn && f[1] == Fx::Shock);
  CHECK(DamageFx(0x8 | 0x40 | 0x100, f) == 1);  // the weapon and magic parts add nothing
  for (int i = static_cast<int>(Fx::Burn); i <= static_cast<int>(Fx::Flare); ++i) {
    HitLight hl;
    CHECK(IsDamageFx(static_cast<Fx>(i)) && DamageLight(static_cast<Fx>(i), &hl) && hl.radius > 0 && hl.decay > 0);
    CHECK(FxLength(static_cast<Fx>(i)) > 0.3f && !IsLoop(static_cast<Fx>(i)));
  }
  CHECK(!IsDamageFx(Fx::Mantle) && !IsDamageFx(Fx::Fear) && !IsDamageFx(Fx::Confuse));
}

TEST_CASE("statusfx: Icewind hit art maps fire/cold/electricity/acid, and keeps poison and stunning out") {
  CHECK(IwdHitFor(Fx::Burn) == IwdHit::Fire);
  CHECK(IwdHitFor(Fx::Spectral) == IwdHit::Fire);
  CHECK(IwdHitFor(Fx::Frost) == IwdHit::Cold);
  CHECK(IwdHitFor(Fx::Rime) == IwdHit::Cold);
  CHECK(IwdHitFor(Fx::Shock) == IwdHit::Electricity);
  CHECK(IwdHitFor(Fx::Corrode) == IwdHit::Acid);
  CHECK(IwdHitFor(Fx::Toxin) == IwdHit::None && IwdHitFor(Fx::Daze) == IwdHit::None);
  const IwdHitArt* fire = IwdHitArtOf(IwdHit::Fire);
  const IwdHitArt* cold = IwdHitArtOf(IwdHit::Cold);
  const IwdHitArt* elec = IwdHitArtOf(IwdHit::Electricity);
  const IwdHitArt* acid = IwdHitArtOf(IwdHit::Acid);
  CHECK(fire && cold && elec && acid);
  CHECK(fire->row == 0 && fire->effect == 1 && !std::strcmp(fire->vvc, "PFFIREH") && !std::strcmp(fire->linger, "PFFIREL") &&
        !std::strcmp(fire->sound, "PFFIRE"));
  CHECK(cold->row == 6 && cold->effect == 3 && !std::strcmp(cold->vvc, "PFCOLDH") && !std::strcmp(cold->linger, "PFCOLDL") &&
        !std::strcmp(cold->sound, "PFCOLD"));
  CHECK(elec->row == 5 && elec->effect == 2 && !std::strcmp(elec->vvc, "PFELECH") && !std::strcmp(elec->linger, "PFELECL") &&
        !std::strcmp(elec->sound, "PFELEC"));
  CHECK(acid->row == 8 && acid->effect == 4 && !std::strcmp(acid->vvc, "PFACIDH") && !acid->linger[0] && !std::strcmp(acid->sound, "PFACID"));
  CHECK(IwdHitArtOf(IwdHit::None) == nullptr);
}

TEST_CASE("statusfx: hit power: under 5 minor, 10 medium, 20 or more a lot") {
  CHECK(Near(DamagePower(0), 0.35) && Near(DamagePower(1), 0.35));
  CHECK(Near(DamagePower(5), 0.5) && DamagePower(4) < 0.5f);
  CHECK(Near(DamagePower(10), 1.0) && Near(PowerSize(1.0f), 1.0));
  CHECK(Near(DamagePower(15), 1.5));
  CHECK(Near(DamagePower(20), 2.0) && Near(DamagePower(90), 2.0));
  for (int i = 1; i < 20; ++i) CHECK(DamagePower(i) < DamagePower(i + 1));
}

TEST_CASE("statusfx: a fire hit at half strength has half the power and half the size") {
  for (float base : {1.0f, 1.5f}) {
    float power = 0, size = 0;
    HitStrength(base, 1.0f, &power, &size);
    CHECK(Near(power, base) && Near(size, 1.0f));
    HitStrength(base, 0.5f, &power, &size);
    CHECK(Near(power, base * 0.5f));
    CHECK(Near(PowerSize(power) * size, PowerSize(base) * 0.5f));
  }
}

TEST_CASE("statusfx: damage that comes together adds up; a much heavier sum bursts again") {
  System s;
  HitThrottle t;
  Fx st[8];
  CHECK(t.Hit(1, 0x8, 3, 1.0, &s, st) == 1);
  Run(s, 0.1f);
  CHECK(t.Hit(1, 0x8, 1, 1.1, &s, st) == 0 && s.inst[0].amount == 4);
  CHECK(t.Hit(1, 0x8, 16, 1.2, &s, st) == 1 && st[0] == Fx::Burn);  // 20 in all
  CHECK(s.inst.size() == 1 && Near(s.inst[0].power, 2.0));
  Run(s, 0.1f);
  CHECK(CountStrip(s, kBoomStrip) == 1);  // the 3 HP only licked, the 20 burst
}

TEST_CASE("statusfx: hits within the gap grow the running effect instead of stacking") {
  System s;
  HitThrottle t;
  Fx st[8];
  CHECK(t.Hit(7, 0x8, 4, 10.0, &s, st) == 1 && st[0] == Fx::Burn);
  CHECK(s.inst.size() == 1 && Near(s.inst[0].power, DamagePower(4)));
  CHECK(t.Hit(7, 0x8, 4, 10.2, &s, st) == 0);  // 0.2 s later: grows it
  CHECK(s.inst.size() == 1 && s.inst[0].power > DamagePower(4));
  CHECK(t.Hit(8, 0x8, 4, 10.2, &s, st) == 1);  // another creature: its own
  CHECK(t.Hit(7, 0x2, 4, 10.25, &s, st) == 1 && st[0] == Fx::Frost);  // another type: its own
  CHECK(t.Hit(7, 0x0, 9, 10.3, &s, st) == 0 && s.inst.size() == 3);   // a sword hit: nothing
  s.Update(1.0f);  // the burn is over
  CHECK(t.Hit(7, 0x8, 4, 11.3, &s, st) == 1);
}

TEST_CASE("statusfx: each hit effect emits, heavier hits more, and is done in time") {
  for (int i = static_cast<int>(Fx::Burn); i <= static_cast<int>(Fx::Flare); ++i) {
    const Fx fx = static_cast<Fx>(i);
    System lo, hi;
    lo.Start(fx, 1, 0.7f);
    hi.Start(fx, 1, 2.0f);
    size_t nlo = 0, nhi = 0;
    for (int k = 0; k < 45; ++k) {  // 1.5 s at 30 fps: count every particle born
      const size_t a = lo.p.size(), b = hi.p.size();
      lo.Update(1.0f / 30);
      hi.Update(1.0f / 30);
      nlo += lo.p.size() > a ? lo.p.size() - a : 0;
      nhi += hi.p.size() > b ? hi.p.size() - b : 0;
    }
    CHECK_MSG(nlo > 3, FxName(fx));
    CHECK_MSG(nhi > nlo, FxName(fx));
    CHECK_MSG(lo.inst.empty(), FxName(fx));  // a one-shot: its emitter is gone after its length
    Run(lo, 3.0f);
    CHECK_MSG(lo.p.empty(), FxName(fx));  // and every particle by 4 s
  }
}

TEST_CASE("statusfx: a cold hit throws no shards of its own; drops turn along their flight") {
  for (Fx fx : {Fx::Frost, Fx::Rime}) {
    System s;
    s.Start(fx, 1);
    for (int i = 0; i < 20; ++i) {
      s.Update(0.05f);
      for (const Particle& q : s.p) CHECK_MSG(q.cell < kIce || q.cell > kIce + 3 || q.strip != kNoStrip, FxName(fx));
    }
  }
  // drops and shards draw turned along their flight, a little taller than wide
  System s;
  Particle& q = s.p.emplace_back();
  q.owner = 1, q.mode = 4, q.vx = 1, q.vz = 0, q.size0 = q.size1 = 0.2f, q.life = 1, q.cell = kDrop;
  std::vector<Quad> out;
  Anchor a;
  s.Draw(1, a, &out);
  CHECK(out.size() == 1 && Near(out[0].rot, 3.14159265 / 2, 1e-3) && Near(out[0].h / out[0].w, 1.25));
}

TEST_CASE("statusfx: flash lights rise, fall and go") {
  pstf::FlashLight f;
  f.attack = 0.1f;
  f.decay = 0.5f;
  CHECK(pstf::FlashGain(f, -0.1) == 0.0f);
  CHECK(Near(pstf::FlashGain(f, 0.05), 0.5));
  CHECK(Near(pstf::FlashGain(f, 0.1), 1.0));
  CHECK(Near(pstf::FlashGain(f, 0.35), 0.25));  // half way down: (1 - 0.5)^2
  CHECK(pstf::FlashGain(f, 0.6) == 0.0f);
  f.flicker = 2;  // lightning strobes: some frames dim
  CHECK(pstf::FlashGain(f, 1.0 / 30 + 0.101) < 0.5f);
  pstf::g_flash_lights.clear();
  for (int i = 0; i < 30; ++i) {
    f.t0 = i;
    pstf::PushFlash(f);
  }
  CHECK(pstf::g_flash_lights.size() == pstf::kMaxFlashes && pstf::g_flash_lights.front().t0 == 6);
  CHECK(pstf::PruneFlashes(29.3) == 1);  // only the newest is still lit
  CHECK(pstf::PruneFlashes(40) == 0);
}

TEST_CASE("statusfx: paralysis pulse starts bright, breathes between a quarter and full") {
  CHECK(PulseAt(0) > 0.999f);
  CHECK(PulseAt(kPulseSeconds / 2) < 0.251f && PulseAt(kPulseSeconds / 2) > 0.249f);
  CHECK(PulseAt(kPulseSeconds) > 0.999f);
  CHECK(SameFeet(100, 200, 100, 200));
  CHECK(SameFeet(100, 170, 100, 200));   // floats
  CHECK(!SameFeet(100, 206, 100, 200));  // someone in front
  CHECK(!SameFeet(108, 200, 100, 200));
}
