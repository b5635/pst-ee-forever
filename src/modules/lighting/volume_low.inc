// SPDX-License-Identifier: GPL-2.0-or-later
// GLSL shared by the volumetric fog's shaders: how much fog is left in front of a viewport px, as the composite works it out.
// Needs fogFall, bodyFogFall and the height, wall, sprite and coverage samplers.
R"(
float bodyHeight(vec2 p) {  // px above the feet of the creature drawn at p; creatures with no depth file: knees. -1 = no creature
  if (u_covValid == 0) return -1.0;
  ivec2 c = ivec2(floor(p + u_vpOrigin)), z = textureSize(u_cov, 0);
  if (c.x >= z.x || c.y >= z.y || texelFetch(u_cov, c, 0).a <= 0.5) return -1.0;
  vec4 si = u_sprites == 1 ? texelFetch(u_info, ivec2(floor(p)), 0) : vec4(-1.0);
  return si.g >= 0.0 && si.g < 2047.5 ? max(si.r, 0.0) : 30.0;
}
float bodyLow(vec2 p) {
  float h = bodyHeight(p);
  return h < 0.0 ? -1.0 : bodyFogFall(h);
}
// The k-th of n points on a small disc round the px (5 area px): the fog is averaged, never the height.
float floorFall(vec2 p, vec2 m, int k, int n) {
  float a = float(k) * 2.399963;
  vec2 o = vec2(cos(a), sin(a)) * 5.0 * sqrt((float(k) + 0.5) / float(n));
  float h = 0.0;
  if (u_hasHeight == 1) {
    ivec2 t = clamp(ivec2(floor((m + o) / max(u_texel, 1.0))), ivec2(0), textureSize(u_height, 0) - ivec2(1));
    h = texelFetch(u_height, t, 0).r;
  }
  if (u_wallHOn == 1) {
    vec4 w = texelFetch(u_wallH, ivec2(floor(clamp(p + o / u_map.xy, vec2(0.0), u_vpSize - 1.0) + u_vpOrigin)), 0);
    h = max(h, w.r * 255.0 * step(0.5, w.a));
  }
  return fogFall(h);
}
)"
