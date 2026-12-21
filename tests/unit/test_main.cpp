// SPDX-License-Identifier: GPL-2.0-or-later
// pstf_tests: every unit test. `pstf_tests --write-lang` instead writes data/lang/en_US/strings.tra (every player text
// in English, from the code: core/text.h) and exits.
#include <cstring>
#include <fstream>
#include <sstream>

#include "core/text.h"
#include "mini_test.h"

namespace {
int WriteLang() {
  std::ifstream in(PSTF_SOURCE_DIR "/data/pst_forever.ini", std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  pstf::SetIniSchema(ss.str());
  const std::string out = PSTF_SOURCE_DIR "/data/lang/en_US/strings.tra";
  std::ofstream f(out, std::ios::binary | std::ios::trunc);
  f << pstf::EnglishTemplate();
  if (!f.flush()) {
    std::printf("write-lang: cannot write %s (does data/lang/en_US exist?)\n", out.c_str());
    return 1;
  }
  std::printf("write-lang: %zu texts -> %s\n", pstf::AllTexts().size(), out.c_str());
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::strcmp(argv[1], "--write-lang") == 0) return WriteLang();
  for (const auto& c : mt::Registry()) c.fn();
  std::printf("unit: %zu cases, %d failures\n", mt::Registry().size(), mt::Failures());
  return mt::Failures() ? 1 : 0;
}
