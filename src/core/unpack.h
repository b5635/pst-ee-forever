// SPDX-License-Identifier: GPL-2.0-or-later
// Unpacks the streams in our own data files: zstd (what tools/packing.py writes) or zlib (older files), told apart by their
// first bytes. Pure logic, any thread.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pstf {

bool IsZstd(const uint8_t* data, size_t size);
// `expected` > 0: the exact size, anything else is refused. 0 (zstd only as far as 256 MB): the size the stream names.
// False on any error; `out` is then not to be used.
bool Unpack(const uint8_t* data, size_t size, std::vector<uint8_t>* out, size_t expected = 0);
// A whole file that may be one zstd stream (the lighting maps): unpacked in place, left alone when it is not packed.
bool UnpackFile(std::vector<uint8_t>* file);

}  // namespace pstf
