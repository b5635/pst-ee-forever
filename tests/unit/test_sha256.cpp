// SPDX-License-Identifier: GPL-2.0-or-later
// core/sha256.h against the FIPS 180-4 examples.
#include "core/sha256.h"
#include "mini_test.h"

namespace {
std::string Hash(const std::string& s) {
  pstf::Sha256 h;
  h.Add(s.data(), s.size());
  return h.Hex();
}
}  // namespace

TEST_CASE("sha256: known hashes") {
  CHECK(Hash("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(Hash("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  CHECK(Hash(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("sha256: in pieces is the same as at once") {
  const std::string s(200, 'x');
  for (size_t cut = 0; cut <= s.size(); cut += 7) {
    pstf::Sha256 h;
    h.Add(s.data(), cut);
    h.Add(s.data() + cut, s.size() - cut);
    CHECK(h.Hex() == Hash(s));
  }
}
