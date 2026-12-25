-- The camera jumps to a part of the Hive nobody has seen while another program holds the area's HD pages open for reading, as a
-- second game on this PC does. Run by tools\mp\test_shared_file.ps1.
local n = 0
function pstfTestTick()
	n = n + 1
	if n == 200 then
		PSTF_Note('shared_file: move')
		C:Eval('MoveViewPoint([1400.1200],INSTANT)')
	end
	if n == 320 then PSTF_Note('shared_file: ok') end
end
