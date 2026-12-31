// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/game_options.h"

#include <cstdint>
#include <string>

#include "core/log.h"
#include "engine/lua.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {

struct Field {
  const char* id;
  const char* section;
  const char* key;
  uint32_t off;  // in CInfGame (symbols.h)
};

constexpr Field kFields[] = {
    {"lua:Game Options/Allow Spacebar In Dialog", "Game Options", "Allow Spacebar In Dialog", sym::kOffGameSpacebarDialog},
    {"lua:Game Options/Disable Foot Steps During Combat", "Game Options", "Disable Foot Steps During Combat",
     sym::kOffGameNoCombatSteps},
};

const Field* Find(std::string_view id) {
  for (const Field& f : kFields)
    if (id == f.id) return &f;
  return nullptr;
}

uint64_t Game() {
  const uint64_t c = *reinterpret_cast<const volatile uint64_t*>(sym::kVaBaldurChitin);
  return c ? *reinterpret_cast<const volatile uint64_t*>(c + sym::kOffChitinGame) : 0;
}

}  // namespace

bool GetGameOption(std::string_view id, int* value) {
  const Field* f = Find(id);
  const uint64_t g = Game();
  if (!f || !g) return false;
  *value = *reinterpret_cast<const volatile int32_t*>(g + f->off);
  return true;
}

bool SetGameOption(std::string_view id, int value) {
  const Field* f = Find(id);
  const uint64_t g = Game();
  if (!f || !g) return false;
  *reinterpret_cast<volatile int32_t*>(g + f->off) = value;
  const std::string code = std::string("Infinity_SetINIValue(") + LuaQuote(f->section) + ", " + LuaQuote(f->key) + ", " +
                           LuaQuote(std::to_string(value)) + ")";
  const std::string err = LuaDoString(code.c_str());
  if (!err.empty()) Log("options: %s set in the game, Baldur.lua not updated: %s", f->id, err.c_str());
  return true;
}

}  // namespace pstf::engine
