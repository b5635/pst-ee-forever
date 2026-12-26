// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/shot.h"

#include <cstdint>
#include <cstdio>
#include <vector>

#include "platform/platform.h"

namespace pstf {
int g_last_read_fbo = 0;
namespace {
constexpr unsigned kGlViewport = 0x0BA2, kGlReadBuffer = 0x0C02;
constexpr unsigned kGlRgb = 0x1907, kGlUnsignedByte = 0x1401, kGlPackAlignment = 0x0D05;
#ifdef _WIN32
#define PSTF_GLAPI __stdcall
#else
#define PSTF_GLAPI
#endif
using GetIntegervFn = void(PSTF_GLAPI*)(unsigned, int*);
using ReadBufferFn = void(PSTF_GLAPI*)(unsigned);
using ReadPixelsFn = void(PSTF_GLAPI*)(int, int, int, int, unsigned, unsigned, void*);
using PixelStoreiFn = void(PSTF_GLAPI*)(unsigned, int);
using BindFbFn = void(PSTF_GLAPI*)(unsigned, unsigned);

void Put(std::vector<uint8_t>* out, uint32_t v, int bytes) {
  for (int i = 0; i < bytes; ++i) out->push_back(static_cast<uint8_t>(v >> (8 * i)));
}
}  // namespace

int GameClientWidth() { return plat::GlWindowWidth(); }

std::string SaveScreenshot(const std::string& path, bool full) {
  auto geti = reinterpret_cast<GetIntegervFn>(plat::GlProc("glGetIntegerv"));
  auto rbuf = reinterpret_cast<ReadBufferFn>(plat::GlProc("glReadBuffer"));
  auto read = reinterpret_cast<ReadPixelsFn>(plat::GlProc("glReadPixels"));
  auto store = reinterpret_cast<PixelStoreiFn>(plat::GlProc("glPixelStorei"));
  if (!geti || !rbuf || !read || !store) return "GL entry points missing";
  if (!plat::GlContextCurrent()) return "no current GL context on this thread";
  int vp[4] = {};
  geti(kGlViewport, vp);
  const int w = vp[2], h = vp[3];
  if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return "bad viewport";
  // The front buffer belongs to the default framebuffer: read from it even if an FBO is bound for reading
  // (restored after). The binding found is reported (a non-zero one means some pass leaked it).
  auto bindfb = reinterpret_cast<BindFbFn>(plat::GlProc("glBindFramebuffer"));
  int read_fbo = 0;
  geti(0x8CAA /*GL_READ_FRAMEBUFFER_BINDING*/, &read_fbo);
  g_last_read_fbo = read_fbo;
  if (bindfb && read_fbo) bindfb(0x8CA8 /*GL_READ_FRAMEBUFFER*/, 0);
  int old_read = 0;
  geti(kGlReadBuffer, &old_read);
  std::vector<uint8_t> px(static_cast<size_t>(w) * h * 3);
  store(kGlPackAlignment, 1);
  rbuf(plat::kGlShownBuffer);
  read(vp[0], vp[1], w, h, kGlRgb, kGlUnsignedByte, px.data());
  rbuf(static_cast<unsigned>(old_read));
  if (bindfb && read_fbo) bindfb(0x8CA8, static_cast<unsigned>(read_fbo));

  // Half size (2x2 box), bottom-up rows as BMP wants (GL rows are bottom-up too).
  const int k = full ? 1 : 2, ow = w / k, oh = h / k, stride = (ow * 3 + 3) & ~3;
  std::vector<uint8_t> out(static_cast<size_t>(stride) * oh);
  for (int y = 0; y < oh; ++y)
    for (int x = 0; x < ow; ++x)
      for (int c = 0; c < 3; ++c) {
        auto at = [&](int yy, int xx) { return px[(static_cast<size_t>(yy) * w + xx) * 3 + c]; };
        const int v = full ? at(y, x)
                           : (at(2 * y, 2 * x) + at(2 * y, 2 * x + 1) + at(2 * y + 1, 2 * x) + at(2 * y + 1, 2 * x + 1)) / 4;
        out[static_cast<size_t>(y) * stride + x * 3 + (2 - c)] = static_cast<uint8_t>(v);  // BGR
      }
  const uint32_t bytes = static_cast<uint32_t>(out.size()), head = 14 + 40;
  std::vector<uint8_t> h54;  // BITMAPFILEHEADER, then BITMAPINFOHEADER
  Put(&h54, 0x4D42, 2), Put(&h54, head + bytes, 4), Put(&h54, 0, 4), Put(&h54, head, 4);
  Put(&h54, 40, 4), Put(&h54, static_cast<uint32_t>(ow), 4), Put(&h54, static_cast<uint32_t>(oh), 4), Put(&h54, 1, 2), Put(&h54, 24, 2);
  Put(&h54, 0, 4), Put(&h54, bytes, 4);
  for (int i = 0; i < 4; ++i) Put(&h54, 0, 4);  // resolution, palette: none
  FILE* f = plat::OpenBinary(path);
  if (!f) return "cannot write " + path;
  fwrite(h54.data(), 1, h54.size(), f);
  fwrite(out.data(), 1, out.size(), f);
  fclose(f);
  return "";
}

}  // namespace pstf
