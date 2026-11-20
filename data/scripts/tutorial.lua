-- First-time hints. Shows how scripts react to game events and keep state:
-- everything put into the global `store` table is saved with the world.

store.hints = store.hints or {}

local function hint(key, text)
  if store.hints[key] then return end
  store.hints[key] = true
  game.message(text, "message")
end

on("start", function()
  store.hints = store.hints or {}
  if not store.hints.intro then
    -- The hero wakes up with nothing but underwear: the survival begins.
    store.hints.intro = true
    local p = game.player()
    local woke = p.body == "female" and "прокинулась" or "прокинувся"
    game.message(p.name .. ", ти " .. woke .. " в лісі майже ні з чим. Час виживати!", "message")
    store.intro_timer = 0
  else
    hint("start", "Підійди до дерева і затисни ЛКМ")
  end
end)

-- A few seconds after the wake-up line, the first practical hint.
on("tick", function(dt)
  if not store.intro_timer then return end
  store.intro_timer = store.intro_timer + dt
  if store.intro_timer > 5 then
    store.intro_timer = nil
    hint("start", "Підійди до дерева і затисни ЛКМ")
  end
end)

on("item_added", function(id)
  if id == "wood" and game.count("wood") >= 3 then hint("craft", "Натисни C — відкриється крафт") end
  if id == "berries" then hint("eat", "Вибери ягоди (1-8) і натисни ПКМ, щоб поїсти") end
end)

on("crafted", function(id)
  if id == "campfire" then hint("campfire", "Постав вогнище ПКМ — воно світить уночі") end
end)

on("day", function(day)
  game.message("Настав день " .. day, "message")
end)

on("player_died", function()
  game.message("Ти помер від голоду...", "message")
end)
