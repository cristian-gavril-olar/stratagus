-- SIM.P scene: two groups of 12 crossing head on through a corridor.
-- Env: SIMP_FLAG=on|off. Prints SIMPCROSS cycle=... and SIMPCROSSEND with
-- SHARED (resting units sharing a tile) and SEPARATED (all past each other).
local done = {}
local flagOn = (os.getenv("SIMP_FLAG") == "on")
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, flagOn)
  local idsA, idsB = {}, {}
  AddTrigger(function()
    local c = GameCycle
    if c >= 5 and not done["setup"] then
      done["setup"] = true
      for _, n in ipairs(GetUnits("any")) do RemoveUnit(n) end
      -- corridor walls at x=45 and x=54, free strip between
      for y = 40, 59 do
        CreateUnit("unit-orc-wall", 0, {44, y})
        CreateUnit("unit-orc-wall", 0, {55, y})
      end
      local k = 0
      for i = 0, 11 do
        k = k + 1
        idsA[k] = CreateUnit("unit-peon", 0, {45, 40 + i})
        idsB[k] = CreateUnit("unit-peon", 0, {54, 40 + i})
      end
      RevealMap("explored")
      SetGameSpeed(30)
    end
    if c >= 10 and not done["order"] then
      done["order"] = true
      for i = 1, 12 do
        local x, y = GetUnitVariable(idsA[i], "PosX"), GetUnitVariable(idsA[i], "PosY")
        OrderUnit(0, "unit-peon", {x, y}, {54, y}, "move")
        local x2, y2 = GetUnitVariable(idsB[i], "PosX"), GetUnitVariable(idsB[i], "PosY")
        OrderUnit(0, "unit-peon", {x2, y2}, {45, y2}, "move")
      end
    end
    local function stats()
      local past, pos, shared = 0, {}, 0
      for i = 1, 12 do
        local x, y = GetUnitVariable(idsA[i], "PosX"), GetUnitVariable(idsA[i], "PosY")
        if x >= 54 then past = past + 1 end
        local key = x .. "," .. y
        if pos[key] then shared = shared + 1 end
        pos[key] = true
        local x2, y2 = GetUnitVariable(idsB[i], "PosX"), GetUnitVariable(idsB[i], "PosY")
        if x2 <= 45 then past = past + 1 end
        local key2 = x2 .. "," .. y2
        if pos[key2] then shared = shared + 1 end
        pos[key2] = true
      end
      return past, shared
    end
    if c % 100 == 0 and c > 0 and not done["h" .. c] then
      done["h" .. c] = true
      local past, shared = stats()
      local line = string.format("SIMPCROSS cycle=%d DONE=%d/24 SHARED=%d B:", c, past, shared)
      for i = 1, 12 do
        line = line .. string.format(" %d,%d", GetUnitVariable(idsB[i], "PosX"), GetUnitVariable(idsB[i], "PosY"))
      end
      print(line)
    end
    if c >= 1500 and not done["end"] then
      done["end"] = true
      local past, shared = stats()
      print(string.format("SIMPCROSSEND cycle=%d DONE=%d/24 SHARED=%d", c, past, shared))
      for i = 1, 12 do
        local x, y = GetUnitVariable(idsA[i], "PosX"), GetUnitVariable(idsA[i], "PosY")
        print(string.format("SIMPA id=%d pos=%d,%d", i, x, y))
        local x2, y2 = GetUnitVariable(idsB[i], "PosX"), GetUnitVariable(idsB[i], "PosY")
        print(string.format("SIMPB id=%d pos=%d,%d", i, x2, y2))
      end
      OldActionVictory()
    end
    return false
  end, function() end)
  RunMap("maps/skirmish/(4)tournament-continent.smp", nil, nil, nil, false)
  os.exit(0)
end
Load("scripts/stratagus.lua")
