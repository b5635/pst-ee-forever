// SPDX-License-Identifier: GPL-2.0-or-later
// The one hook on CGameObjectArray::Add: object numbers that don't run out (object_ids_logic.h), a count of who makes objects,
// and the listener of the spells on other players' screens (far_spells.cpp).
#pragma once
#include <cstdint>
#include <string>

namespace pstf::engine {

bool InstallObjectIds();  // always, both games; true = the hook is in
bool ObjectIdsHooked();

using ObjectAddedFn = void (*)(int32_t id, uint64_t object);
void SetObjectAddedListener(ObjectAddedFn fn);

// Probe PSTF_ObjectIds: on 0/1 (-1 = leave). number / top >= 0: the engine's counter and the array's end moved up to there, as
// after a long session (only upwards).
std::string ObjectIdsProbe(int on, int number, int top);

}  // namespace pstf::engine
