-- SPDX-License-Identifier: GPL-2.0-or-later
-- Lighting Short clip "walk": Ignus floats through the Hive at night, the camera on him. His fire is a moving light:
-- the ground, walls and the people he passes light up, their shadows swing away from him. Halfway a wipe shows the
-- engine's own picture (mode 2 = vanilla) against ours. Notes: 'light_walk: title ...' mark the cut points.
H.id = 'light_walk'
local route1 = {{2480, 1900}, {2720, 1880}, {2640, 1700}}
local route2 = {{2120, 1640}, {1880, 1720}}
local route3 = {{2000, 1860}, {2250, 1820}}
H.run(function()
	H.waitMs(13000)
	L.setup()
	L.look(0)
	L.follow('ignus')
	H.waitMs(1500)
	L.title('walk')
	L.walk('ignus', route1)
	-- vanilla comes in from the left over him, holds, then goes back
	L.title('wipe')
	H.waitMs(300)
	L.walkTo('ignus', 2300, 1600)
	H.waitMs(300)
	L.walkTo('ignus', 2300, 1600)
	L.wipe(2, 0, 1, 2600)
	H.waitMs(1200)
	L.wipe(2, 1, 0, 2600)
	L.wipeOff()
	L.walk('ignus', route2)
	L.title('half')
	H.step(function() PSTF_LightSplit(0.5, 2) end)
	L.walk('ignus', route3)
	L.wipeOff()
	H.waitMs(1500)
end)
