// SPDX-License-Identifier: GPL-2.0-or-later
// The options window's update check: tags to versions, GitHub's latest-release answer to the mod zip, and which unpacked
// paths may be written into the game folder.
#include "core/update_logic.h"
#include "mini_test.h"

using namespace pstf;

namespace {
bool Is(const char* s, int a, int b, int c) {
  const auto v = ParseVersion(s);
  return v && (*v)[0] == a && (*v)[1] == b && (*v)[2] == c;
}
}  // namespace

TEST_CASE("update: versions from tags and git describe") {
  CHECK(Is("v0.1.12", 0, 1, 12));
  CHECK(Is("0.2.0", 0, 2, 0));
  CHECK(Is("v0.1.12-3-gabc123-dirty", 0, 1, 12));
  CHECK(!ParseVersion("dev"));
  CHECK(!ParseVersion("v0.1"));
  CHECK(!ParseVersion("v0.1.12x"));
  CHECK(!ParseVersion("58567b1"));  // describe --always with no tag
  CHECK(IsNewer("v0.1.13", "v0.1.12"));
  CHECK(IsNewer("v0.2.0", "v0.1.99"));
  CHECK(IsNewer("v0.1.10", "v0.1.9"));  // numbers, not text
  CHECK(!IsNewer("v0.1.12", "v0.1.12-3-gabc"));  // a build past the tag is not older than it
  CHECK(!IsNewer("v0.1.11", "v0.1.12"));
  CHECK(!IsNewer("v0.1.13", "dev"));  // an unknown build never offers an update
}

namespace {
const char* kRelease = R"({
  "html_url": "https://github.com/b5635/pst-ee-forever/releases/tag/v0.1.13",
  "tag_name": "v0.1.13", "draft": false, "prerelease": false, "name": "v0.1.13 \u2014 \"quoted\"",
  "body": "line\nline \ud83d\ude00",
  "assets": [
    {"name": "something-else.zip", "browser_download_url": "https://github.com/b5635/x/else.zip", "size": 5},
    {"name": "pst_forever-v0.1.13.zip", "size": 12345678,
     "digest": "sha256:9F86D081884C7D659A2FEAA0C55AD015A3BF4F1B2B0B822CD15D6C15B0F00A08",
     "browser_download_url": "https://github.com/b5635/pst-ee-forever/releases/download/v0.1.13/pst_forever-v0.1.13.zip"}
  ]
})";
}

TEST_CASE("update: the latest release read down to the mod zip") {
  const auto r = ParseLatestRelease(kRelease);
  CHECK(r.has_value());
  CHECK(r->tag == "v0.1.13");
  CHECK(r->page == "https://github.com/b5635/pst-ee-forever/releases/tag/v0.1.13");
  CHECK(r->asset_name == "pst_forever-v0.1.13.zip");
  CHECK(r->asset_url == "https://github.com/b5635/pst-ee-forever/releases/download/v0.1.13/pst_forever-v0.1.13.zip");
  CHECK(r->asset_size == 12345678);
  CHECK(r->sha256 == "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08");

  std::string s = kRelease;
  CHECK(!ParseLatestRelease(std::string(s).replace(s.find("\"prerelease\": false"), 19, "\"prerelease\": true")));
  CHECK(!ParseLatestRelease(std::string(s).replace(s.find("pst_forever-v0.1.13.zip\", \"size\""), 23, "pst_forever-v0.1.12.zip")));
  // a download from anywhere but GitHub is refused
  const std::string other = std::string(s).replace(s.find("https://github.com/b5635/pst-ee-forever/releases/download"), 18,
                                                   "https://evil.test/");
  CHECK(!ParseLatestRelease(other));
  CHECK(!ParseLatestRelease("{\"message\": \"Not Found\"}"));
  CHECK(!ParseLatestRelease("{\"tag_name\": \"v1.0.0\", \"assets\": [ {\"name\": "));  // cut off
  CHECK(!ParseLatestRelease("not json"));
}

TEST_CASE("update: only the mod's own files go into the game folder") {
  CHECK(SafeInstallPath("pst_forever.dll"));
  CHECK(SafeInstallPath("VERSION.DLL"));
  CHECK(SafeInstallPath("pst_forever_config.exe"));
  CHECK(SafeInstallPath("pst_forever/config_media/blood.mp4"));
  CHECK(SafeInstallPath("pst_forever\\assets\\dice\\d20_numbers.bin"));
  CHECK(SafeInstallPath("override/PFACTOK.BAM"));
  CHECK(!SafeInstallPath("override/sub/x.bam"));
  CHECK(!SafeInstallPath("Torment.exe"));
  CHECK(!SafeInstallPath("README.txt"));
  CHECK(!SafeInstallPath("pst_forever/../Torment.exe"));
  CHECK(!SafeInstallPath("/pst_forever/x"));
  CHECK(!SafeInstallPath("C:/Windows/x.dll"));
  CHECK(!SafeInstallPath("pst_forever"));
  CHECK(!SafeInstallPath(""));
}
