-- SIM.P scene: 18 units through a one-tile gap in a wall.
-- Env: SIMP_FLAG=on|off  (user game setting bit 0)
-- Prints: SIMPGAP cycle=<c> PASS=<n>/18 ... and SIMPGAPEND
local done = {}
local flagOn = (os.getenv("SIMP_FLAG") == "on")
local units = {}
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, flagOn)
  local GAP = 48
  local ids = {}
  AddTrigger(function()
    local c = GameCycle
    if c >= 5 and not done["setup"] then
      done["setup"] = true
      for _, n in ipairs(GetUnits("any")) do RemoveUnit(n) end
      -- wall with a one-tile gap at y = 48
      for y = 40, 59 do
        if y ~= GAP then CreateUnit("unit-orc-wall", 0, {50, y}) end
      end
      -- 18 units in a block left of the wall
      local k = 0
      for y = 41, 58 do
        for x = 46, 47 do
          k = k + 1
          ids[k] = CreateUnit("unit-peon", 0, {x, y})
        end
      end
      SetDiplomacy(0, "allied", 0)
      RevealMap("explored")
      SetGameSpeed(30)
    end
    if c >= 10 and not done["order"] then
      done["order"] = true
      for i = 1, 18 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        OrderUnit(0, "unit-peon", {x, y}, {53, y}, "move")
      end
    end
    if c % 100 == 0 and c > 0 and not done["h" .. c] then
      done["h" .. c] = true
      local past = 0
      local pos = {}
      local shared = 0
      for i = 1, 18 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        if x >= 51 then past = past + 1 end
        local key = x .. "," .. y
        if pos[key] then shared = shared + 1 end
        pos[key] = true
      end
      print(string.format("SIMPGAP cycle=%d PASS=%d/18 SHARED=%d FLAG=%s", c, past, shared, tostring(flagOn)))
    end
    if c >= 1200 and not done["end"] then
      done["end"] = true
      local past, pos, shared = 0, {}, 0
      for i = 1, 18 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        if x >= 51 then past = past + 1 end
        local key = x .. "," .. y
        if pos[key] then shared = shared + 1 end
        pos[key] = true
      end
      print(string.format("SIMPGAPEND cycle=%d PASS=%d/18 SHARED=%d hash=%d", c, past, shared, SyncHashValue()))
      local seen = {}
      for i = 1, 18 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        local key = x .. "," .. y
        if seen[key] then print(string.format("SIMPDUP id=%d at %s also id=%s", i, key, tostring(seen[key]))) else seen[key] = i end
        print(string.format("SIMPPOS id=%d pos=%s", i, key))
      end
      OldActionVictory()
    end
    return false
  end, function() end)
  RunMap("maps/skirmish/(4)tournament-continent.smp", nil, nil, nil, false)
  os.exit(0)
end
Load("scripts/stratagus.lua")
