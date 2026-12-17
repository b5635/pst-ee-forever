// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: portraits 7 and 8 in the save and load lists. Each save folder already has PORTRT6/7.BMP with a big
// party (engine/party.cpp); the engine's CSaveGameSlot has room for PORTRT0..5 only, so we keep the other two ourselves
// and add them to the row's Lua table. Evidence: src/engine/symbols.h ("save list portraits").
#pragma once

namespace pstf::engine {

// The rows of gameSaves.files get portrait6, hasPortrait6, portrait7, hasPortrait7. False: bytes differ (nothing patched).
bool InstallSavePortraits();

}  // namespace pstf::engine
