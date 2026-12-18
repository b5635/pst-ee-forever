// SPDX-License-Identifier: GPL-2.0-or-later
// The lock rolls' Lua chunk (pure text: compiled by tests/unit/test_lua_syntax.cpp).
#include "modules/locks/locks_menu.h"

namespace pstf::locks {
namespace {

const char* kLua = R"LUA(
function pstfLockOpen(c)
	c.roll = function() return PSTF_LockRoll() end
	c.done = function() PSTF_LockDone() end
	c.back = function() PSTF_LockBack() end
	c.alive = function() return PSTF_LockAlive() end
	c.pause = true
	if not pstfDrOpen(c) then PSTF_LockBack() end
end
)LUA";

}  // namespace

std::string LockRollLua() { return "`\n" + std::string(kLua) + "\n`\n"; }

}  // namespace pstf::locks
