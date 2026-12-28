-- SIM.P diagnostic: 18 units converge on one point (no behaviour change).
-- Env: SIMP_FLAG=on|off. All units get the same target tile; at the end the
-- scene reports how many arrived close, the largest distance from the point
-- and how many resting units share a tile.
local done = {}
local flagOn = (os.getenv("SIMP_FLAG") == "on")
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, flagOn)
  local ids = {}
  local TARGET = {60, 48}
  local function stats()
    local maxd, arrived, pos, shared = 0, 0, {}, 0
    for i = 1, 18 do
      local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
      local d = math.max(math.abs(x - TARGET[1]), math.abs(y - TARGET[2]))
      if d > maxd then maxd = d end
      if d <= 2 then arrived = arrived + 1 end
      local key = x .. "," .. y
      if pos[key] then shared = shared + 1 end
      pos[key] = true
    end
    return maxd, arrived, shared
  end
  AddTrigger(function()
    local c = GameCycle
    if c >= 5 and not done["setup"] then
      done["setup"] = true
      for _, n in ipairs(GetUnits("any")) do RemoveUnit(n) end
      local k = 0
      for y = 38, 56 do
        for x = 40, 41 do
          k = k + 1
          ids[k] = CreateUnit("unit-peon", 0, {x, y})
        end
      end
      RevealMap("explored")
      SetGameSpeed(30)
    end
    if c >= 10 and not done["order"] then
      done["order"] = true
      for i = 1, 18 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        OrderUnit(0, "unit-peon", {x, y}, {TARGET[1], TARGET[2]}, "move")
      end
    end
    if c % 300 == 0 and c > 0 and not done["h" .. c] then
      done["h" .. c] = true
      local maxd, arrived, shared = stats()
      print(string.format("SIMPGROUP cycle=%d NEAR=%d/18 MAXD=%d SHARED=%d", c, arrived, maxd, shared))
    end
    if c >= 1800 and not done["end"] then
      done["end"] = true
      local maxd, arrived, shared = stats()
      print(string.format("SIMPGROUPEND cycle=%d NEAR=%d/18 MAXD=%d SHARED=%d FLAG=%s",
        c, arrived, maxd, shared, tostring(flagOn)))
      OldActionVictory()
    end
    return false
  end, function() end)
  RunMap("maps/skirmish/(4)tournament-continent.smp", nil, nil, nil, false)
  os.exit(0)
end
Load("scripts/stratagus.lua")
