// SPDX-License-Identifier: GPL-2.0-or-later
// Draws what floats in the air ([atmosphere] particles): dust, ash, sparks, sand, spores and wisps by area (particles.tsv) and embers over
// every fire that burns. Rules: particles_logic.h. Eye only. Called by the lighting composite, so it needs the lighting pack.
#pragma once
#include <string>
#include <vector>

#include "modules/atmosphere/atmosphere_module.h"
#include "modules/atmosphere/particles_logic.h"

namespace pstf::atmosphere {

void InstallParticles();  // reads the table, adds the probe
void ResetParticleCounts();  // each frame, also when nothing is drawn
void EnterParticles(const std::string& wed, uint16_t area_type);
// Over the lit picture, before the rain. `fires` = the animated ones burning now; the painted ones come from the table.
// Uses s.vm, the viewport, draw_fbo, height_tex/height, info_tex, air_tex and shown. Saves and puts back the GL state.
void DrawParticles(const engine::Gl& gl, const RainScene& s, const Air& air, const std::vector<Fire>& fires);

}  // namespace pstf::atmosphere
