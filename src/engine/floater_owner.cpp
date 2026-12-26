// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/floater_owner.h"

#include "core/log.h"
#include "core/patch.h"
#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

using GetShareFn = uint8_t(__fastcall*)(int32_t id, uint64_t* out);
GetShareFn g_get_share = nullptr;
uint64_t g_skipped = 0;

uint8_t __fastcall OwnerDetour(int32_t id, uint64_t* out) {
  const uint8_t code = g_get_share(id, out);
  if (code != 0) return code;
  const uint64_t vtable = PlausiblePtr(*out) ? *reinterpret_cast<const uint64_t*>(*out) : 0;
  const uint8_t ours = FloaterOwnerCode(code, vtable, sym::kVaSpriteVtable);
  if (ours != code && g_skipped++ == 0)
    Log("floaters: text owned by object %X, not a creature: drawn without the creature check", static_cast<unsigned>(id));
  return ours;
}

}  // namespace

bool InstallFloaterOwnerFix() {
#ifdef PSTF_LINUX_GAME
  return false;  // CFloatMessage::Render asks for an owner id of -1 itself there (lin 5AE46C): the crash cannot happen
#endif
  if (g_get_share) return true;
  for (const auto& s : sym::kAll) {
    if (s.rva != sym::kRvaFloatMsgOwnerCall) continue;
    g_get_share = reinterpret_cast<GetShareFn>(RedirectCall(s, reinterpret_cast<void*>(&OwnerDetour)));
    break;
  }
  Log("floaters: owner check %s", g_get_share ? "installed" : "not installed (CFloatMessage::Render differs)");
  return g_get_share != nullptr;
}

uint64_t FloaterOwnersSkipped() { return g_skipped; }

}  // namespace pstf::engine
