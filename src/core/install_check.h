// SPDX-License-Identifier: GPL-2.0-or-later
// Install checks shared by the DLL and the options window: is Torment.exe the supported build, and
// is the lighting download (pst_forever-assets.zip) there. The rules are pure; the file reads are in
// install_check.cpp.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pstf {

enum class ExeKind : uint8_t { Supported, Unreadable, X86, Other };

constexpr uint16_t kPeMachineX86 = 0x014C;
constexpr uint16_t kPeMachineX64 = 0x8664;

// sha256 = lower-case hex ("" = could not read), machine = PE header Machine (0 = unknown).
ExeKind ClassifyExe(const std::string& sha256, uint16_t machine);

// Warnings for the options window, most serious first; empty = all fine. `eeex`: EEex is in the game folder
// (OtherLoaders), which patches the same engine functions (docs/EEEX_PLAN.md phase 3).
std::vector<std::string> InstallWarnings(ExeKind exe, bool lighting_on, size_t baked_areas, bool eeex = false);

// ---- file reads (Windows) ----

// Lower-case hex SHA-256 of a file, or "" on error.
std::string Sha256File(const wchar_t* path);
// PE header Machine of an exe, 0 when it is not one.
uint16_t PeMachine(const wchar_t* path);
// Area folders under dir (<game>\pst_forever\assets\lighting) that hold a lights.txt. The release
// zip ships only arealights.tsv there; pst_forever-assets.zip brings the area folders.
size_t CountBakedAreas(const std::wstring& dir);
// Files of EEex / InfinityLoader in the game folder: their names, "" = none.
std::string OtherLoaders(const std::wstring& game);

}  // namespace pstf
