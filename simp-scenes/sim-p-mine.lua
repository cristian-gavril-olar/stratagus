-- SIM.P scene: 12 workers mining one gold mine; gold mined over 5 minutes.
-- Env: SIMP_FLAG=on|off. Prints SIMPMINE lines with the player's total gold.
local done = {}
local flagOn = (os.getenv("SIMP_FLAG") == "on")
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, flagOn)
  local ids = {}
  AddTrigger(function()
    local c = GameCycle
    if c >= 5 and not done["setup"] then
      done["setup"] = true
      for _, n in ipairs(GetUnits("any")) do RemoveUnit(n) end
      CreateUnit("unit-town-hall", 0, {76, 48})
      local mine = CreateUnit("unit-gold-mine", 15, {71, 52})
      SetResourcesHeld(mine, 50000)
      print("SIMPMINE setup mine=" .. tostring(mine))
      local k = 0
      for i = 0, 5 do
        for j = 0, 1 do
          k = k + 1
          ids[k] = CreateUnit("unit-peon", 0, {74 + j, 46 + i})
        end
      end
      RevealMap("explored")
      SetGameSpeed(30)
    end
    if c >= 10 and not done["order"] then
      done["order"] = true
      for i = 1, 12 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        OrderUnit(0, "unit-peon", {x, y}, {71, 52}, "resource")
      end
    end
    if c % 1000 == 0 and not done["g" .. c] then
      done["g" .. c] = true
      local held = 0
      for i = 1, 12 do held = held + (GetUnitVariable(ids[i], "ResourcesHeld") or 0) end
      print(string.format("SIMPMINE cycle=%d gold=%d held=%d FLAG=%s", c, Players[0].Resources[1], held, tostring(flagOn)))
    end
    if c >= 9000 and not done["end"] then
      done["end"] = true
      print(string.format("SIMPMINEEND cycle=%d gold=%d", c, Players[0].Resources[1]))
      OldActionVictory()
    end
    return false
  end, function() end)
  RunMap("maps/skirmish/(4)tournament-continent.smp", nil, nil, nil, false)
  os.exit(0)
end
Load("scripts/stratagus.lua")
