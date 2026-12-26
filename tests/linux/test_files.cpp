// SPDX-License-Identifier: GPL-2.0-or-later
// What only the Linux build has: file names in any letters, preview clips as Motion JPEG, the big party's own tables.
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <thread>

#include "core/media_reader.h"
#include "engine/party_layout.h"
#include "engine/symbols.h"
#include "mini_test.h"
#include "platform/files.h"

using namespace pstf;
namespace fs = std::filesystem;

namespace {
struct Folder {  // gone again with the test
  fs::path p = fs::temp_directory_path() / ("pstf_files_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() { fs::create_directories(p); }
  ~Folder() {
    std::error_code e;
    fs::remove_all(p, e);
  }
};
void Write(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }
std::string U32(uint32_t v) { return std::string(reinterpret_cast<const char*>(&v), 4); }
std::string Still() {  // any picture of the shipped previews
  for (const auto& f : fs::directory_iterator(fs::path(PSTF_SOURCE_DIR) / "data/config_media"))
    if (f.path().extension() == ".jpg") {
      std::ifstream in(f.path(), std::ios::binary);
      return {std::istreambuf_iterator<char>(in), {}};
    }
  return "";
}
// Waits for the clip's thread, two seconds at most.
template <class F>
bool Soon(F f) {
  for (int i = 0; i < 400 && !f(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  return f();
}
}  // namespace

TEST_CASE("linux: a file is found whatever letters its name is written in") {
  Folder dir;
  fs::create_directories(dir.p / "Override");
  Write(dir.p / "Override" / "Containr.2DA", "x");
  Write(dir.p / "Override" / "a.txt", "1");
  Write(dir.p / "Override" / "A.TXT", "2");
  const std::string base = dir.p.string();
  CHECK(plat::Local(base + "\\Override\\a.txt") == dir.p / "Override" / "a.txt");
  CHECK(plat::LocalAnyCase(base + "\\override\\CONTAINR.2da") == dir.p / "Override" / "Containr.2DA");
  CHECK(plat::LocalAnyCase(base + "\\Override\\A.TXT") == dir.p / "Override" / "A.TXT");  // as written wins
  CHECK(!plat::Exists(plat::LocalAnyCase(base + "\\override\\none.2da")));
  CHECK(!plat::Exists(base + "\\override\\CONTAINR.2da"));
}

TEST_CASE("linux: a preview clip plays") {
  const std::string jpg = Still();
  CHECK(jpg.size() > 100);
  Folder dir;
  Write(dir.p / "ok.mjpg", "PFMJ" + U32(100000) + U32(2) + U32(jpg.size()) + U32(jpg.size()) + jpg + jpg);
  media::Image still, shown;
  Write(dir.p / "still.jpg", jpg);
  CHECK(media::LoadImageFile((dir.p / "still.jpg").wstring(), &still));
  uint64_t serial = 0;
  {
    media::VideoStream v;
    CHECK(v.Open((dir.p / "ok.mp4").wstring()));  // asked for by the Windows name
    CHECK(Soon([&] { return v.Frames() >= 5; }));  // it starts again after the second picture
    CHECK(v.Latest(&shown, &serial) && serial >= 5);
    CHECK(!v.Failed() && shown.w == still.w && shown.h == still.h && shown.rgba == still.rgba);
  }
  CHECK(!media::VideoStream().Open((dir.p / "none.mp4").wstring()));
  // A damaged file stops the clip, never the game: wrong mark, no speed, more pictures than the file holds, a size past its end.
  const std::string bad[] = {"XXXX" + U32(15000) + U32(1) + U32(4) + "1234", "PFMJ" + U32(0) + U32(1) + U32(4) + "1234",
                             "PFMJ" + U32(15000) + U32(0xFFFFFFFF) + U32(4), "PFMJ" + U32(15000) + U32(1) + U32(0xFFFFFFF0) + jpg, "PF"};
  for (const std::string& b : bad) {
    Write(dir.p / "bad.mjpg", b);
    media::VideoStream v;
    CHECK(v.Open((dir.p / "bad.mp4").wstring()));
    CHECK(Soon([&] { return v.Failed(); }));
    CHECK(v.Frames() == 0);
  }
}

TEST_CASE("linux: the big party's tables") {
  using namespace sym::party;
  uint32_t bad = 0;
  const char* why = party::CheckTables(&bad);
  CHECK_MSG(!why, why ? why : "");
  CHECK(std::size(kSites) > 400);
  std::map<uint32_t, const Patch*> by;
  for (const Patch& p : kPatches) CHECK(by.emplace(p.rva, &p).second);
  // Written out by the compiler: the seventh place in join order is a read of its own (HandleInteraction 426107).
  const Patch* seventh = by[0x426107];
  uint32_t disp = 0;
  CHECK(seventh && seventh->len == 7);
  if (seventh) std::memcpy(&disp, seventh->new_bytes + 3, 4);
  CHECK(disp == kNewOrder + 6 * 4);
  // No instruction is both moved over and written new.
  for (const Site& s : kSites)
    for (const Patch& p : kPatches) CHECK(s.rva + s.len <= p.rva || p.rva + p.len <= s.rva);
}
