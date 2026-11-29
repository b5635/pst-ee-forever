// SPDX-License-Identifier: GPL-2.0-or-later
// Per-frame tick on the game thread: runs after CChitin::SynchronousUpdate, once per main-loop
// iteration (redirected call in CBaldurChitin::SynchronousUpdate, see symbols.h "frame tick").
#pragma once
#include <cstdint>

namespace pstf {

using TickFn = void (*)(uint64_t frame);

// Installs the hook on first use. False if the manifest bytes differ (then no tick ever runs).
// on_fault: run once (guarded) when fn faults and is turned off, so the module can leave the game as real time
// would have it (tbc ends its fight: nobody stays held by a handler that no longer runs).
bool AddTickHandler(TickFn fn, const char* name = "?", TickFn on_fault = nullptr);

}  // namespace pstf
