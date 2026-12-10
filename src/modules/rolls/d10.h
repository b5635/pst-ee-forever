// SPDX-License-Identifier: GPL-2.0-or-later
// A real-time d10 (pentagonal trapezohedron), pure: geometry, face numbers and rest poses, in die3d.h's
// conventions (unit circumradius, pose rows = screen x, y, z in model space, viewer at +z, y up).
//
// Shape: poles N (0, 0, h) and S (0, 0, -h), an upper ring A_k at 72k degrees (height z0) and a lower ring
// B_k at 72k + 36 (height -z0). The kites N A_k B_k A_k+1 are flat when h = z0 (1 + cos 36) / (1 - cos 36).
// The solid is centrally symmetric, so every face has a parallel opposite face: a d10 rests with one kite
// flat on top. Numbers 1..10 (PST rolls 1d10 for initiative), opposite faces sum to 11, each number reads
// with its top towards the face's pole.
#pragma once
#include <array>
#include <cmath>

#include "modules/rolls/die3d.h"

namespace pstf::rolls::d10 {

using die3d::Cross;
using die3d::Dot;
using die3d::Len;
using die3d::M3;
using die3d::Norm;
using die3d::V3;

constexpr int kFaces = 10, kVerts = 12;
constexpr double kRingZ = 0.1056;  // ring height for a die about as tall as it is wide (pole height ~1.0)

struct Mesh {
  std::array<V3, kVerts> v;
  std::array<std::array<int, 4>, kFaces> f;  // pole, then round the kite, wound outward; f[i][2] = the far tip
  std::array<int, kFaces> num;
};

inline const Mesh& D10() {
  static const Mesh m = [] {
    Mesh m;
    const double pi = 3.141592653589793, c36 = std::cos(pi / 5);
    const double z0 = kRingZ, h = z0 * (1 + c36) / (1 - c36);
    V3 raw[kVerts];
    raw[0] = {0, 0, h};
    raw[1] = {0, 0, -h};
    for (int k = 0; k < 5; ++k) {
      raw[2 + k] = {std::cos(2 * pi * k / 5), std::sin(2 * pi * k / 5), z0};
      raw[7 + k] = {std::cos(2 * pi * k / 5 + pi / 5), std::sin(2 * pi * k / 5 + pi / 5), -z0};
    }
    double rmax = 0;
    for (const V3& p : raw) rmax = std::fmax(rmax, Len(p));
    for (int i = 0; i < kVerts; ++i) m.v[i] = raw[i] * (1.0 / rmax);
    for (int k = 0; k < 5; ++k) {
      const int a0 = 2 + k, a1 = 2 + (k + 1) % 5, b0 = 7 + k, b1 = 7 + (k + 1) % 5;
      m.f[k] = {0, a0, b0, a1};      // upper kite: N, A_k, B_k (far tip), A_k+1
      m.f[5 + k] = {1, b0, a1, b1};  // lower kite: S, B_k, A_k+1 (far tip), B_k+1
    }
    for (auto& f : m.f) {  // outward: the normal points away from the centre
      const V3 n = Cross(m.v[f[1]] - m.v[f[0]], m.v[f[3]] - m.v[f[0]]);
      const V3 c = (m.v[f[0]] + m.v[f[1]] + m.v[f[2]] + m.v[f[3]]) * 0.25;
      if (Dot(n, c) < 0) std::swap(f[1], f[3]);
    }
    // upper kites take the odd numbers round the top, as a real d10 mixes high and low; each opposite kite 11 - n
    const int top[5] = {1, 7, 3, 9, 5};
    m.num.fill(0);
    for (int k = 0; k < 5; ++k) {
      m.num[k] = top[k];
      const V3 c = (m.v[m.f[k][0]] + m.v[m.f[k][1]] + m.v[m.f[k][2]] + m.v[m.f[k][3]]) * 0.25;
      int opp = 5;
      double best = 1e9;
      for (int j = 5; j < 10; ++j) {
        const V3 d = (m.v[m.f[j][0]] + m.v[m.f[j][1]] + m.v[m.f[j][2]] + m.v[m.f[j][3]]) * 0.25;
        if (Len(d + c) < best) best = Len(d + c), opp = j;
      }
      m.num[opp] = 11 - top[k];
    }
    return m;
  }();
  return m;
}

inline V3 FaceCentre(int f) {
  const Mesh& m = D10();
  return (m.v[m.f[f][0]] + m.v[m.f[f][1]] + m.v[m.f[f][2]] + m.v[m.f[f][3]]) * 0.25;
}
inline V3 FaceNormal(int f) {
  const Mesh& m = D10();
  return Norm(Cross(m.v[m.f[f][1]] - m.v[m.f[f][0]], m.v[m.f[f][3]] - m.v[m.f[f][0]]));
}
inline int FaceOf(int number) {
  const Mesh& m = D10();
  for (int i = 0; i < kFaces; ++i)
    if (m.num[i] == number) return i;
  return -1;
}
// Where a face's number sits (its centre) and which way its top points, in model space: on the line from
// the pole to the far tip, kNumberAt of the way down; up = towards the pole.
constexpr double kNumberAt = 0.56;
inline V3 NumberCentre(int f) {
  const Mesh& m = D10();
  return m.v[m.f[f][0]] + (m.v[m.f[f][2]] - m.v[m.f[f][0]]) * kNumberAt;
}
inline double FaceLength(int f) {  // pole to far tip
  const Mesh& m = D10();
  return Len(m.v[m.f[f][2]] - m.v[m.f[f][0]]);
}

// The pose that turns face f flat to the viewer, its pole straight up.
inline M3 RotToFront(int f) {
  const Mesh& m = D10();
  const V3 z = FaceNormal(f);
  V3 up = m.v[m.f[f][0]] - m.v[m.f[f][2]];
  up = up - z * Dot(up, z);
  const V3 y = Norm(up);
  const V3 x = Cross(y, z);
  return {{x, y, z}};
}
// Resting with `number` (1..10) on top; anything else rests on the 10.
inline M3 RestPose(int number) {
  const int f = (number >= 1 && number <= 10) ? FaceOf(number) : FaceOf(10);
  return die3d::Mul(die3d::Tilt(0.10, -0.06), RotToFront(f));
}
inline int FrontFace(const M3& R) {
  int best = 0;
  double bz = -2;
  for (int i = 0; i < kFaces; ++i) {
    const double z = die3d::Mul(R, FaceNormal(i)).z;
    if (z > bz) bz = z, best = i;
  }
  return best;
}

}  // namespace pstf::rolls::d10
