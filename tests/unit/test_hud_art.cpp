// SPDX-License-Identifier: GPL-2.0-or-later
// Turn strip and hover-card art (tools/make_hud_bams.py): the menu uses the BAMs, the BAMs are in data/override.
#include <cstdio>
#include <string>

#include "mini_test.h"
#include "modules/tbc/hud.h"

namespace {
bool Has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }
long FileSize(const std::string& rel) {
  FILE* f = std::fopen((std::string(PSTF_SOURCE_DIR) + "/" + rel).c_str(), "rb");
  if (!f) return -1;
  std::fseek(f, 0, SEEK_END);
  const long n = std::ftell(f);
  std::fclose(f);
  return n;
}
}  // namespace

TEST_CASE("hud art: action gems + hourglass replace the square pip") {
  const std::string m = pstf::tbc::BuildHudMenu(true, 6);
  CHECK(!Has(m, "pstfActionPip"));
  CHECK(Has(m, "bam \"PFACTOK\""));
  CHECK(Has(m, "bam \"PFACTNO\""));
  CHECK(Has(m, "bam \"PFACTHG\"\n\t\tframe lua \"pstfHourglassFrame()\""));
  CHECK(Has(m, "function pstfHourglassFrame() return math.floor(Infinity_GetClockTicks() / 85) % 24 end"));
  CHECK(Has(m, "text lua \"pstfActionText()\""));  // the text stays
}

TEST_CASE("hud art: textured bars, one fill frame per 2 %") {
  const std::string m = pstf::tbc::BuildHudMenu(true, 6);
  CHECK(Has(m, "bam \"PFHPFIL\"\n\t\tframe lua \"pstfHovHpFrame()\""));
  CHECK(Has(m, "bam \"PFMVFIL\"\n\t\tframe lua \"pstfMoveFrame()\""));
  CHECK(Has(m, "bam \"PFHPBAR\"\n\t\tframe 1"));
  CHECK(!Has(m, "pstfHoverKnobL"));
  CHECK(Has(m, "local f = math.floor(math.max(0, math.min(1, v / max)) * 50 + 0.5)"));
  for (const char* b : {"PFACTOK", "PFACTNO", "PFACTHG", "PFHPBAR", "PFHPFIL", "PFMVBAR", "PFMVFIL"})
    CHECK_MSG(FileSize(std::string("data/override/") + b + ".BAM") > 100, b);
}
