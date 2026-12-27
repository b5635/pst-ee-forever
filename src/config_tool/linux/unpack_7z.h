// SPDX-License-Identifier: GPL-2.0-or-later
// The Linux release is a .7z (tools/linux/package.sh). The options window unpacks it itself, with the LZMA SDK's
// decoder (third_party/lzma), so a player needs no 7-Zip program: GNU tar, which every Linux has, can't read 7z.
#pragma once

#include <string>

namespace pstf::sevenzip {

// The file starts with 7z's signature.
bool Is7z(const std::string& file);

// Unpacks every file and folder of `archive` into `dir` (which exists). The Unix permissions 7-Zip stores on Linux
// (the executable bit of pst_forever.sh and pst_forever_config) are set again; files without them get 0644.
// Links are left out. false = a name that would leave `dir` (absolute, or a ".." part), a damaged or unsupported
// archive, or a file that could not be written; `err` says which (English).
bool Unpack(const std::string& archive, const std::string& dir, std::string* err);

}  // namespace pstf::sevenzip
