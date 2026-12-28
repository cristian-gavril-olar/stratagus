-- SIM.P scene: load the mid-pass save from the stop scene and keep running.
-- Prints SIMPLOAD lines; checks the loaded game runs on and no resting
-- unit shares a tile.
local done = {}
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, true) -- the save also carries the flag
  local function stats()
    local pos, shared = {}, 0
    for _, n in ipairs(GetUnits(0)) do
      local x, y = GetUnitVariable(n, "PosX"), GetUnitVariable(n, "PosY")
      local key = x .. "," .. y
      if pos[key] then shared = shared + 1 end
      pos[key] = true
    end
    return shared
  end
  StartSavedGame("/tmp/simp-load-user/wc2/save/simp-save.gz.gz")
  AddTrigger(function()
    local c = GameCycle
    if c % 200 == 0 and not done["h" .. c] then
      done["h" .. c] = true
      print(string.format("SIMPLOAD cycle=%d SHARED=%d hash=%d", c, stats(), SyncHashValue()))
    end
    if c >= 800 then
      print(string.format("SIMPLOADEND cycle=%d SHARED=%d", c, stats()))
      OldActionVictory()
    end
    return false
  end, function() end)
  os.exit(0) -- not reached while the game runs; the trigger ends it
end
Load("scripts/stratagus.lua")
