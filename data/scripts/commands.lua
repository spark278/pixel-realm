-- Console commands (open the console with `/ё; Tab completes). Add your own with
--   command(name, help, function(args...) ... end)
-- Arguments arrive as numbers when they look like numbers, otherwise as strings.

command("help", "список команд", function()
  local names = {}
  for name in pairs(commands) do names[#names + 1] = name end
  table.sort(names)
  for _, name in ipairs(names) do print(name .. " — " .. commands[name].help) end
  print("Також можна писати будь-який Lua: game.player(), world.object(3, 4), ...")
end)

command("give", "give <предмет> [кількість] — видати предмет", function(id, count)
  local added = game.give(id, count or 1)
  print("Видано " .. added .. " × " .. game.item_name(id))
end)

command("items", "список усіх предметів", function()
  for _, id in ipairs(game.items()) do print(id .. " — " .. game.item_name(id)) end
end)

command("tp", "tp <x> <y> — телепорт", function(x, y)
  game.teleport(x + 0.5, y + 0.5)
end)

command("time", "time <година 0..24> — змінити час доби", function(hour)
  game.set_time((hour % 24) / 24)
end)

command("heal", "повне здоров'я і ситість", function()
  game.set_health(100)
  game.set_hunger(100)
end)

command("where", "де я стою", function()
  local p = game.player()
  local x, y = math.floor(p.x), math.floor(p.y)
  print(string.format("x=%d y=%d  ґрунт=%s  об'єкт=%s", x, y, world.ground(x, y), tostring(world.object(x, y))))
end)
