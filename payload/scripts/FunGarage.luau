-- Fun Arrival 1.7.2. Uses VISE's script-thread vehicle filter.
-- Never call game natives, storage, logging or the event bus inside the filter.
local TRUCK = "0X65A46D35B8A9CFAD"
local CAR = "0x1E4C5B339626C217"
local state, filter, change
local age, retry, hold = 99, 0, 0
local function near(q, x, y, z, radius)
    local dx, dy = q.x - x, q.y - y
    return dx*dx + dy*dy <= radius*radius and math.abs(q.z - z) < 4.5
end

local function replace(q)
    local s = state
    if not s or age > 2 or q.source ~= "game_hook"
        or string.upper(q.model) ~= TRUCK or string.upper(q.original_model) ~= TRUCK then
        return nil
    end
    -- The story can submit its parked Ganado before the player ped exists.
    -- Only this recorded parking bay qualifies in that short window.
    local exactHome = near(q, -2395.406, -5663.823, 3.126, 2.4)
    if s.ready ~= 1 and not (s.preloaded == 1 and exactHome) then return nil end
    -- No "replace all" rule. Keep ambient trucks and other mods' requests intact.
    local scene = s.scene == 1 and near(q, s.x, s.y, s.z, 32)
    local driveway = near(q, -2350, -5536.60, 7.10, 10)
        or near(q, -2351.60, -5522.80, 8.40, 7)
        or near(q, -2395.406, -5663.823, 3.126, 6)
    if hold > 0 or (s.live == 1 and not scene) then return nil end
    local parked = s.last == 1 and near(q, s.cx, s.cy, s.cz, 5)
    local loading = s.starting == 1 and near(q, s.x, s.y, s.z, 9)
    if not (driveway or parked or loading or scene) then return nil end
    change = {q.x, q.y, q.z, scene}
    hold = 12
    return CAR
end

vise.events.on("fun:garage", function(s)
    if type(s) == "table" and s.v == 1 then
        state = s
        age = 0
    end
end)

vise.on_tick(function(dt)
    age = age + dt
    hold = math.max(0, hold - dt)
    retry = retry - dt
    if change then
        local p = change
        change = nil
        local location = string.format("%.0f %.0f %.0f", p[1]*100, p[2]*100, p[3]*100)
        vise.events.emit("fun:hellfire", location)
        vise.log("Fun Garage: requested Ganado -> Gauntlet Hellfire at cm " .. location ..
            (p[4] and " (scene)" or " (parking)"))
    end
    -- Do not enable spawn interception on benchmarks or without the companion ASI.
    if not filter and state and age < 2 and retry <= 0 then
        retry = 5
        if not vise.spawn or not vise.spawn.available() then
            vise.log("Fun Garage: waiting for the VISE vehicle filter")
            return
        end
        local token, reason = vise.spawn.on_vehicle(replace, 20)
        if type(token) == "number" then
            filter = token
            vise.log("Fun Garage: scoped vehicle filter online")
        else
            vise.log("Fun Garage: filter unavailable " .. tostring(reason))
        end
    end
end)
vise.on_unload(function()
    if filter then vise.spawn.remove(filter) end
end)
