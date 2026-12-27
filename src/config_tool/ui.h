// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>

#include <string>
#include <vector>

namespace ui {

// Outer window size in 96-dpi pixels for a new window (0 = default); --size W,H, for pictures of big layouts.
extern int g_size_w, g_size_h;
// --open ID (with --shot): the details view of that feature is open in the picture. --adv: every page's Advanced part is open.
extern std::string g_open_feature;
extern bool g_open_adv;
// --bench FILE: run the window for g_bench_ms (no picture), then write what the videos and paints cost to FILE.
extern std::wstring g_bench;
extern int g_bench_ms;
// --start-choice: the game's first start with the mod (core/start_choice.h): how to play, then the game goes on.
extern bool g_start_choice;

// The options window. `shot` = save a picture of it and return (page = category id or "", theme = light|dark|"",
// scroll = pixels). Returns the exit code.
int Run(HINSTANCE inst, int show, const std::wstring& shot, const std::string& page, const std::string& theme,
        int scroll, const std::string& search, const std::vector<POINT>& clicks = {});

}  // namespace ui
