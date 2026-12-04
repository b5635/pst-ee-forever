// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/unpack.h"

#include <cstring>
#include <memory>

#include "core/inflate.h"
#include "zstd.h"

namespace pstf {
namespace {
constexpr unsigned long long kMaxUnpacked = 256ull << 20;
struct FreeCtx {
  void operator()(ZSTD_DCtx* c) const { ZSTD_freeDCtx(c); }
};
}  // namespace

bool IsZstd(const uint8_t* data, size_t size) {
  static const uint8_t kMagic[4] = {0x28, 0xB5, 0x2F, 0xFD};
  return data && size >= 4 && std::memcmp(data, kMagic, 4) == 0;
}

bool Unpack(const uint8_t* data, size_t size, std::vector<uint8_t>* out, size_t expected) {
  if (!IsZstd(data, size)) return ZlibInflate(data, size, out, expected);
  const unsigned long long n = ZSTD_getFrameContentSize(data, size);
  if (n == ZSTD_CONTENTSIZE_UNKNOWN || n == ZSTD_CONTENTSIZE_ERROR || n > kMaxUnpacked || (expected && n != expected)) return false;
  static thread_local std::unique_ptr<ZSTD_DCtx, FreeCtx> ctx;  // kept: making one costs about as much as a small frame
  if (!ctx) ctx.reset(ZSTD_createDCtx());
  if (!ctx) return false;
  out->resize(size_t(n));
  const size_t got = ZSTD_decompressDCtx(ctx.get(), out->data(), out->size(), data, size);
  return !ZSTD_isError(got) && got == size_t(n);
}

bool UnpackFile(std::vector<uint8_t>* file) {
  if (!IsZstd(file->data(), file->size())) return true;
  std::vector<uint8_t> raw;
  if (!Unpack(file->data(), file->size(), &raw)) return false;
  *file = std::move(raw);
  return true;
}

}  // namespace pstf
