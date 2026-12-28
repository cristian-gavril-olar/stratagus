-- SIM.P scene: stop mid-pass, hold position, deterministic repeat.
-- Env: SIMP_FLAG=on|off, SIMP_SEED suffix for output naming only.
-- Checks:
--  1. stopped units stop and no resting unit ends on a shared tile
--  2. a stand-ground unit is never displaced, even while passed
-- Prints SIMPSTOP lines and SIMPSTOPEND.
local done = {}
local flagOn = (os.getenv("SIMP_FLAG") == "on")
CustomStartup = function()
  SetTitleScreens({})
  GameSettings:SetUserGameSetting(0, flagOn)
  local ids = {}
  local holder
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
  AddTrigger(function()
    local c = GameCycle
    if c >= 5 and not done["setup"] then
      done["setup"] = true
      for _, n in ipairs(GetUnits("any")) do RemoveUnit(n) end
      for y = 40, 59 do
        CreateUnit("unit-orc-wall", 0, {44, y})
        CreateUnit("unit-orc-wall", 0, {58, y})
      end
      -- the holder stands ground in the middle of the corridor
      holder = CreateUnit("unit-peon", 0, {50, 45})
      OrderUnit(0, "unit-peon", {50, 45}, {50, 45}, "stand-ground")
      local k = 0
      for i = 0, 7 do
        k = k + 1
        ids[k] = CreateUnit("unit-peon", 0, {45, 40 + i})
      end
      RevealMap("explored")
      SetGameSpeed(30)
    end
    if c >= 10 and not done["order"] then
      done["order"] = true
      for i = 1, 8 do
        local x, y = GetUnitVariable(ids[i], "PosX"), GetUnitVariable(ids[i], "PosY")
        OrderUnit(0, "unit-peon", {x, y}, {57, y}, "move")
      end
    end
    if c >= 150 and not done["stop"] then
      done["stop"] = true
      -- stop two units while passing (mid-corridor)
      OrderUnit(0, "unit-peon", {48, 43}, {49, 44}, "stop")
      print("SIMPSTOP issued at cycle=" .. c)
    end
    if c % 100 == 0 and c > 0 and not done["h" .. c] then
      done["h" .. c] = true
      local hx, hy = GetUnitVariable(holder, "PosX"), GetUnitVariable(holder, "PosY")
      print(string.format("SIMPSTOP cycle=%d SHARED=%d holder=%d,%d", c, stats(), hx, hy))
    end
    if c >= 1000 and not done["end"] then
      done["end"] = true
      local hx, hy = GetUnitVariable(holder, "PosX"), GetUnitVariable(holder, "PosY")
      local moved = (hx ~= 50 or hy ~= 45)
      print(string.format("SIMPSTOPEN cycle=%d SHARED=%d holder=%d,%d holderMoved=%s", c, stats(), hx, hy, tostring(moved)))
      -- save the game mid-state for the load check
      SaveGame("simp-save.gz")
      OldActionVictory()
    end
    return false
  end, function() end)
  RunMap("maps/skirmish/(4)tournament-continent.smp", nil, nil, nil, false)
  os.exit(0)
end
Load("scripts/stratagus.lua")
