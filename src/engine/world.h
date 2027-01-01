// SPDX-License-Identifier: GPL-2.0-or-later
// Engine adapter: world clock, round length, engine mode. Game thread only.
// Evidence for every address/offset: src/engine/symbols.h ("combat-round length", "world clock").
#pragma once
#include <cstdint>

namespace pstf::engine {

bool WorldApiAvailable();  // all manifest bytes behind these reads match in memory

uint32_t RoundLengthTicks();  // CGameAnimationType::ROUND_LENGTH (51 in PST:EE after LoadOptions)
int EngineMode();             // CChitin::ENGINE_MODE (3 = PST:EE)

// CInfGame::m_worldTime. False if no game object yet (main menu before a game exists).
bool WorldTime(uint32_t* ticks, bool* running);
// Stops the world clock (and with it every creature) without the tick CTimerWorld::StopTime takes off it. The engine starts it
// again itself as the world screen comes back (CGameArea::OnActivation, lin 1B7250). True: it was running.
bool HoldWorldTime();
// The engine's real-time tick counter (CInfGame +0xCE14, 15 a second): PST's SetGlobalTimer counts on it.
bool RealTime(uint32_t* ticks);

}  // namespace pstf::engine
