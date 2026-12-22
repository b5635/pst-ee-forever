// SPDX-License-Identifier: GPL-2.0-or-later
// What an old GL context can build, and who inflates HD pages under Wine (Nexus report, 2026-12-21: v0.2.8 on a Mac
// through Wine, "GL 2.1 Metal - 91.7", every shader "version '130' is not supported", the UI shader also "'half' :
// Reserved word", and four first-chance access violations in ntdll below the game's CUtil::Uncompress at the start).
#include "mini_test.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/gl_caps.h"
#include "modules/hires/page_preload.h"

TEST_CASE("gl caps: the GLSL version string as a number") {
  using pstf::GlslVersion;
  CHECK(GlslVersion("1.20") == 120);                    // macOS legacy context ("2.1 Metal - 91.7")
  CHECK(GlslVersion("1.30") == 130);
  CHECK(GlslVersion("4.60 NVIDIA") == 460);
  CHECK(GlslVersion("4.60 - Build 31.0.101.5186") == 460);
  CHECK(GlslVersion("1.2") == 120);
  CHECK(GlslVersion("OpenGL ES GLSL ES 3.00") == 300);
  CHECK(GlslVersion("") == 0 && GlslVersion(nullptr) == 0 && GlslVersion("none") == 0);
  CHECK(GlslVersion("1.20") < pstf::kOurGlsl && GlslVersion("1.30") >= pstf::kOurGlsl);
}

TEST_CASE("gl caps: under Wine the HD page workers inflate with our own zlib, never the game's") {
  using pstf::hires::ChoosePageInflater;
  using pstf::hires::PageInflater;
  CHECK(ChoosePageInflater(true, false) == PageInflater::kEngine);  // Windows: the game's zlib, twice as fast
  CHECK(ChoosePageInflater(true, true) == PageInflater::kOwn);      // Wine: the game's heap faults on our threads
  CHECK(ChoosePageInflater(false, false) == PageInflater::kNone);   // Demand's inflate not redirected: read only
  CHECK(ChoosePageInflater(false, true) == PageInflater::kNone);
  CHECK(std::string(pstf::hires::PageInflaterName(PageInflater::kOwn)).find("Wine") != std::string::npos);
}

namespace {
// The shader sources in a C++ file: every raw string that starts with #version.
std::vector<std::string> Shaders(const std::string& cpp) {
  std::vector<std::string> out;
  for (size_t at = cpp.find("R\"(#version"); at != std::string::npos; at = cpp.find("R\"(#version", at + 1)) {
    const size_t start = at + 3, end = cpp.find(")\"", start);
    if (end == std::string::npos) break;
    out.push_back(cpp.substr(start, end - start));
  }
  return out;
}
std::string WithoutComments(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s.compare(i, 2, "//") == 0) {
      while (i < s.size() && s[i] != '\n') ++i;
    } else if (s.compare(i, 2, "/*") == 0) {
      const size_t e = s.find("*/", i + 2);
      i = e == std::string::npos ? s.size() : e + 1;
      continue;
    }
    if (i < s.size()) o += s[i];
  }
  return o;
}
}  // namespace

TEST_CASE("gl caps: every shader is #version 130 and names nothing with a word GLSL reserves") {
  namespace fs = std::filesystem;
  int shaders = 0;
  for (const auto& e : fs::recursive_directory_iterator(fs::path(PSTF_SOURCE_DIR) / "src")) {
    const std::string ext = e.path().extension().string();
    if (!e.is_regular_file() || (ext != ".cpp" && ext != ".h")) continue;
    std::ifstream f(e.path(), std::ios::binary);
    const std::string cpp((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const std::string name = e.path().filename().string();
    for (const std::string& sh : Shaders(cpp)) {
      ++shaders;
      CHECK_MSG(sh.compare(0, 13, "#version 130\n") == 0, (name + ": not #version 130 (gl_caps.h kOurGlsl)").c_str());
      const std::string code = WithoutComments(sh);
      for (size_t i = 0; i < code.size();) {
        if (!(std::isalpha(static_cast<unsigned char>(code[i])) || code[i] == '_')) {
          ++i;
          continue;
        }
        size_t j = i;
        while (j < code.size() && (std::isalnum(static_cast<unsigned char>(code[j])) || code[j] == '_')) ++j;
        const std::string word = code.substr(i, j - i);
        for (const char* r : pstf::kGlslReserved) CHECK_MSG(word != r, (name + ": reserved word '" + word + "'").c_str());
        i = j;
      }
    }
  }
  CHECK(shaders >= 38);
}
