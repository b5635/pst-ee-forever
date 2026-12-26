// SPDX-License-Identifier: GPL-2.0-or-later
// What the Linux game reads without a system library: pictures (core/jpeg.h), sounds (core/wav.h), key numbers (core/keys.h).
// The pixel values are what Pillow reads from the same files.
#include <cstdlib>
#include <fstream>
#include <iterator>

#include "core/jpeg.h"
#include "core/keys.h"
#include "core/wav.h"
#include "mini_test.h"

using namespace pstf;

namespace {
std::vector<uint8_t> File(const char* rel) {
  std::ifstream f(std::string(PSTF_SOURCE_DIR) + "/" + rel, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
bool Near(const Pixels& p, int x, int y, int r, int g, int b, int a, int off) {
  const uint8_t* c = p.rgba.data() + 4 * (size_t(y) * size_t(p.w) + size_t(x));
  return std::abs(c[0] - r) <= off && std::abs(c[1] - g) <= off && std::abs(c[2] - b) <= off && c[3] == a;
}
std::vector<uint8_t> Wav(uint16_t tag, uint16_t channels, uint16_t bits, uint32_t rate, uint32_t said, size_t real) {
  std::vector<uint8_t> f;
  auto put = [&](const void* p, size_t n) { f.insert(f.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); };
  const uint32_t zero = 0, sixteen = 16, three = 3;
  const uint16_t frame = uint16_t(channels * bits / 8);
  put("RIFF", 4), put(&zero, 4), put("WAVE", 4);
  put("LIST", 4), put(&three, 4), put("abc\0", 4);  // an odd chunk has a byte of padding
  put("fmt ", 4), put(&sixteen, 4), put(&tag, 2), put(&channels, 2), put(&rate, 4), put(&zero, 4), put(&frame, 2), put(&bits, 2);
  put("data", 4), put(&said, 4);
  f.resize(f.size() + real, 1);
  return f;
}
}  // namespace

TEST_CASE("plain files: a preview JPEG") {
  const auto f = File("data/config_media/anim_lights_after.jpg");
  Pixels p;
  CHECK(DecodeJpeg(f.data(), f.size(), &p));
  CHECK(p.w == 1280 && p.h == 720 && p.rgba.size() == 1280u * 720u * 4u);
  // the colour half of a JPEG is smaller than the picture and every reader enlarges it its own way
  CHECK(Near(p, 0, 0, 32, 11, 6, 255, 8));
  CHECK(Near(p, 100, 100, 28, 20, 17, 255, 8));
  CHECK(Near(p, 640, 360, 91, 71, 44, 255, 8));
  CHECK(Near(p, 1279, 719, 105, 97, 74, 255, 8));
  CHECK(!DecodeJpeg(f.data(), 20, &p));
  CHECK(!DecodeJpeg(f.data() + 2, f.size() - 2, &p));
  CHECK(!DecodeJpeg(nullptr, 0, &p));
}

TEST_CASE("plain files: the options window's PNG") {
  const auto f = File("data/ui/options_ui.png");
  Pixels p;
  CHECK(DecodePng(f.data(), f.size(), &p));
  CHECK(p.w == 1024 && p.h == 512);
  CHECK(Near(p, 0, 0, 0, 0, 0, 0, 0));
  CHECK(Near(p, 100, 100, 37, 29, 20, 255, 0));
  CHECK(Near(p, 512, 256, 70, 56, 213, 255, 0));
  CHECK(!DecodePng(f.data(), f.size() / 2, &p));
  CHECK(!DecodePng(f.data(), 7, &p));
}

TEST_CASE("plain files: a PCM WAV") {
  WavPcm w;
  auto f = Wav(1, 2, 16, 44100, 10, 10);
  CHECK(ParseWav(f, &w));
  CHECK(w.channels == 2 && w.bits == 16 && w.rate == 44100);
  CHECK(w.size == 8);  // whole frames of 4 bytes
  CHECK(w.data == f.data() + f.size() - 10);
  f = Wav(1, 1, 8, 22050, 1000, 6);  // says more than there is
  CHECK(ParseWav(f, &w) && w.size == 6);
  CHECK(!ParseWav(Wav(2, 1, 16, 22050, 8, 8), &w));  // ADPCM
  CHECK(!ParseWav(Wav(1, 6, 16, 22050, 24, 24), &w));
  CHECK(!ParseWav(Wav(1, 1, 16, 22050, 0, 0), &w));
  CHECK(!ParseWav({'R', 'I', 'F', 'F'}, &w));
  CHECK(ParseWav(File("sounds/check_success.wav"), &w));
}

TEST_CASE("plain files: Windows key numbers as SDL scan codes") {
  CHECK(ScanCodesOfVk('A')[0] == 4 && ScanCodesOfVk('Z')[0] == 29);
  CHECK(ScanCodesOfVk('1')[0] == 30 && ScanCodesOfVk('0')[0] == 39);
  CHECK(ScanCodesOfVk(0x70)[0] == 58 && ScanCodesOfVk(0x7B)[0] == 69);  // F1, F12
  CHECK(ScanCodesOfVk(0x24)[0] == 74);                                 // Home, the default mode_key
  CHECK(ScanCodesOfVk(0x11)[0] == 224 && ScanCodesOfVk(0x11)[1] == 228);  // either Ctrl
  CHECK(ScanCodesOfVk(0)[0] == 0 && ScanCodesOfVk(0xFF)[0] == 0);
}
