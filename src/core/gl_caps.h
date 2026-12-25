// SPDX-License-Identifier: GPL-2.0-or-later
// What the GL context can build, from its own strings (pure). Every shader of this mod is GLSL 1.30 (`#version 130`,
// OpenGL 3.0). A context below that builds none of them: macOS gives the game only OpenGL 2.1 ("2.1 Metal - 91.7",
// GLSL 1.20), also through Wine/CrossOver/Whisky, so lighting, status effects, blood, HD creatures and effects and our
// drawn panels are all off there (Nexus report, 2026-12-21: "version '130' is not supported" from every shader).
#pragma once
#include <cstddef>

namespace pstf {

constexpr int kOurGlsl = 130;  // the `#version` every shader of ours starts with

// glGetString(GL_SHADING_LANGUAGE_VERSION) as major * 100 + minor: "1.20" -> 120, "4.60 NVIDIA" -> 460,
// "1.30 - Build 31.0" -> 130, "OpenGL ES GLSL ES 3.00" -> 300. 0 = null or no number in it.
inline int GlslVersion(const char* s) {
  if (!s) return 0;
  while (*s && (*s < '0' || *s > '9')) ++s;
  if (!*s) return 0;
  int major = 0;
  while (*s >= '0' && *s <= '9') major = major * 10 + (*s++ - '0');
  int minor = 0;
  if (*s == '.') {
    ++s;
    int digits = 0;
    while (*s >= '0' && *s <= '9' && digits < 2) minor = minor * 10 + (*s++ - '0'), ++digits;
    if (digits == 1) minor *= 10;  // "1.2" is 1.20
  }
  return major * 100 + minor;
}

// Words GLSL 1.30 reserves for later use: a shader that names something with one of them is an error ("'half' :
// Reserved word."). Lax drivers (NVIDIA) let it through, so it only fails on stricter ones; the unit tests scan every
// shader for them (test_gl_caps.cpp).
inline constexpr const char* kGlslReserved[] = {
    "asm",      "class",    "union",    "enum",    "typedef",  "template", "this",     "packed",  "goto",
    "inline",   "noinline", "volatile", "public",  "static",   "extern",   "external", "interface", "long",
    "short",    "double",   "half",     "fixed",   "unsigned", "superp",   "input",    "output",  "hvec2",
    "hvec3",    "hvec4",    "dvec2",    "dvec3",   "dvec4",    "fvec2",    "fvec3",    "fvec4",   "sampler3DRect",
    "filter",   "image1D",  "image2D",  "image3D", "imageCube", "iimage1D", "iimage2D", "iimage3D", "iimageCube",
    "uimage1D", "uimage2D", "uimage3D", "uimageCube", "image1DArray", "image2DArray", "iimage1DArray",
    "iimage2DArray", "uimage1DArray", "uimage2DArray", "image1DShadow", "image2DShadow", "image1DArrayShadow",
    "image2DArrayShadow", "imageBuffer", "iimageBuffer", "uimageBuffer", "sizeof", "cast", "namespace", "using",
    "row_major"};

}  // namespace pstf
