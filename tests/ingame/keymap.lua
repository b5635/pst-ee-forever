-- Recommended key bindings (pst_forever_config --keymap): the engine loaded them from Baldur.lua.
-- Run after `pst_forever_config.exe --keymap`. Reads the UI's own keybindings table (BGEE.LUA,
-- column 6 = the key loadBindings set with Infinity_SetKey).
local want = {
  ['Scroll Up'] = 119, ['Scroll Left'] = 97, ['Scroll Down'] = 115, ['Scroll Right'] = 100,
  ['Mage Spells'] = 98, ['Character Stats'] = 114, ['Attack'] = 102, ['Toggle Always Run'] = 122,
}
local fails, used = {}, {}
for _, cat in pairs(keybindings) do
  for _, k in pairs(cat) do
    local v = tonumber(k[6]) or 0
    if want[k[3]] and v ~= want[k[3]] then table.insert(fails, k[3] .. '=' .. tostring(k[6])) end
    if v ~= 0 then
      if used[v] then table.insert(fails, 'key ' .. v .. ' on ' .. used[v] .. ' and ' .. k[3]) end
      used[v] = k[3]
    end
  end
end
if #fails == 0 then PSTF_Note('keymap: ok') else PSTF_Note('keymap: TEST FAIL ' .. table.concat(fails, ', ')) end
