-- The script of the hello example: only the engine's Lua API (engine/script/engine_api.h), no game code.
-- hello.exe runs it at the start (and again when the file changes) and calls on_coin(count) for every coin.
-- The console (` key) runs Lua in the same state: try  input.value("move_right")  or  settings.keys()

log.info("Hello from Lua: " .. #assets.sprites() .. " sprites, sounds: " .. table.concat(audio.sounds(), ", "))

local best = settings.get("hello.best_coins", 0)

function on_coin(count)
  if count > best then
    best = count
    settings.set("hello.best_coins", best)  -- kept in settings.lua when the game closes
  end
  if count % 5 == 0 then
    log.info("Coins: " .. count .. " (best " .. best .. ")")
  end
end
