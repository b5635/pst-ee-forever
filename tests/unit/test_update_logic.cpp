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
  const auto patch = ParseVersion("v0.7.3.1");
  CHECK(patch && (*patch)[0] == 0 && (*patch)[1] == 7 && (*patch)[2] == 3 && (*patch)[3] == 1);
  CHECK(!ParseVersion("dev"));
  CHECK(!ParseVersion("v0.1"));
  CHECK(!ParseVersion("v0.1.12x"));
  CHECK(!ParseVersion("v0.1.12."));
  CHECK(!ParseVersion("v0.1.12.3.4"));
  CHECK(!ParseVersion("58567b1"));  // describe --always with no tag
  CHECK(IsNewer("v0.1.13", "v0.1.12"));
  CHECK(IsNewer("v0.7.3.1", "v0.7.3"));
  CHECK(IsNewer("v0.7.4", "v0.7.3.1"));
  CHECK(!IsNewer("v0.7.3", "v0.7.3.1"));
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

TEST_CASE("update: the Linux window takes the Linux package, the Windows one never does") {
  CHECK(!ParseLatestRelease(kRelease, true));  // a release without one
  std::string s = kRelease;
  const std::string first = "{\"name\": \"something-else.zip\"";
  s.insert(s.find(first), "{\"name\": \"pst_forever-linux-v0.1.13.7z\", \"size\": 7, \"browser_download_url\": "
                          "\"https://github.com/b5635/pst-ee-forever/releases/download/v0.1.13/pst_forever-linux-v0.1.13.7z\"}, ");
  const auto l = ParseLatestRelease(s, true);
  CHECK(l && l->asset_name == "pst_forever-linux-v0.1.13.7z" && l->asset_size == 7);
  const auto w = ParseLatestRelease(s);
  CHECK(w && w->asset_name == "pst_forever-v0.1.13.zip");
}

TEST_CASE("update: release notes without their Markdown and install steps") {
  const auto n = ParseNotes(
      "## What's new in v0.2.10\r\n\r\nThree bugs are\r\nfixed.\r\n\r\n### Added\r\n"
      "- **Pick a [language](https://x.test/a).** Set `[text] language` or\n  leave it.\n"
      "- **Confusion shows** (issue #7). Rings.\n- Plain **one** here\n\n### Fixed\n- **Only a title.**\n"
      "\n---\n\n## Install\n- Unzip it\n");
  CHECK(n.size() == 7);
  CHECK(n[0].kind == NoteLine::Para);
  CHECK(n[0].text == "Three bugs are fixed.");
  CHECK(n[1].kind == NoteLine::Heading);
  CHECK(n[1].text == "Added");
  CHECK(n[2].kind == NoteLine::Item);
  CHECK(n[2].title == "Pick a language");
  CHECK(n[2].text == "Set [text] language or leave it.");  // an ini section in code is no link
  CHECK(n[3].title == "Confusion shows (issue #7)");
  CHECK(n[3].text == "Rings.");
  CHECK(n[4].title.empty());
  CHECK(n[4].text == "Plain one here");
  CHECK(n[5].text == "Fixed");
  CHECK(n[6].title == "Only a title");
  CHECK(n[6].text.empty());
  CHECK(ParseNotes("").empty());
  CHECK(ParseNotes("**never closed").size() == 1);
  CHECK(ParseNotes("- **never closed [a](b").size() == 1);
}

TEST_CASE("update: notes of every release that was skipped, newest first") {
  const char* list = R"([
    {"tag_name": "v0.2.9", "published_at": "2026-12-21T07:27:30Z", "body": "- **Nine.** x"},
    {"tag_name": "v0.2.10", "published_at": "2026-12-22T08:01:02Z", "body": "- **Ten a.** x\n- **Ten b.** y"},
    {"tag_name": "v0.2.11", "prerelease": true, "body": "- beta"},
    {"tag_name": "v0.2.12", "draft": true, "body": "- draft"},
    {"tag_name": "v0.3.0", "body": "- **After the one on offer.**"},
    {"tag_name": "v0.2.8", "body": "- **Have it.**"},
    {"tag_name": "v0.2.7", "body": "- **Old.**"}])";
  const auto r = ParseNewerNotes(list, "v0.2.8", "v0.2.10");
  CHECK(r.size() == 2);
  CHECK(r[0].tag == "v0.2.10");
  CHECK(r[0].date == "2026-12-22");
  CHECK(r[1].tag == "v0.2.9");
  size_t more = 9;
  auto p = NotesPreview(r, 2, &more);  // one left over: listed, not counted
  CHECK(p.size() == 3);
  CHECK(more == 0);
  CHECK(p[0] == "Ten a");
  CHECK(p[2] == "Nine");
  p = NotesPreview(r, 1, &more);
  CHECK(p.size() == 1);
  CHECK(more == 2);
  // the latest release's own answer (one object) works too
  const auto one = ParseNewerNotes(kRelease, "v0.1.12", "v0.1.13");
  CHECK(one.size() == 1);
  CHECK(one[0].lines.size() == 1);
  CHECK(ParseNewerNotes(kRelease, "v0.1.13", "v0.1.13").empty());
  CHECK(ParseNewerNotes("[{\"tag_name\": ", "v0.1.0", "v9.0.0").empty());
  CHECK(ParseNewerNotes("{\"message\": \"Not Found\"}", "v0.1.0", "v9.0.0").empty());
}

TEST_CASE("update: only the mod's own files go into the game folder") {
  CHECK(SafeInstallPath("pst_forever.dll"));
  CHECK(SafeInstallPath("VERSION.DLL"));
  CHECK(SafeInstallPath("pst_forever_config.exe"));
  CHECK(SafeInstallPath("pst_forever/config_media/blood.mp4"));
  CHECK(SafeInstallPath("pst_forever\\assets\\dice\\d20_numbers.bin"));
  CHECK(SafeInstallPath("override/PFACTOK.BAM"));
  CHECK(SafeInstallPath("libpst_forever.so"));
  CHECK(SafeInstallPath("pst_forever.sh"));
  CHECK(SafeInstallPath("pst_forever_config"));
  CHECK(!SafeInstallPath("Torment"));
  CHECK(!SafeInstallPath("start.sh"));
  CHECK(!SafeInstallPath("override/sub/x.bam"));
  CHECK(!SafeInstallPath("Torment.exe"));
  CHECK(!SafeInstallPath("README.txt"));
  CHECK(!SafeInstallPath("pst_forever/../Torment.exe"));
  CHECK(!SafeInstallPath("/pst_forever/x"));
  CHECK(!SafeInstallPath("C:/Windows/x.dll"));
  CHECK(!SafeInstallPath("pst_forever"));
  CHECK(!SafeInstallPath(""));
}
