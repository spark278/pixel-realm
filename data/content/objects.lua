-- Things standing on tiles. hp = hits to break, tool = tool kind that hits harder,
-- drop_count = {min, max}, sprite defaults to the id (or the first of `sprites`, variants picked per tile). Sounds refer to data/sounds/sounds.lua.
-- Drawing only: jitter = random shift off the tile centre (tiles, up to 0.45), mirror = flip half of them.
-- Mirror only what has no clear light from one side, or the light comes from the wrong side.
local function variants(id, n)
  local t = {}
  for v = 0, n - 1 do t[#t + 1] = id .. "_" .. v end
  return t
end

object{ id = "tree_oak", name = "Дуб", hp = 4, solid = true, drop = "wood", drop_count = { 2, 3 }, tool = "axe",
        sprites = variants("tree_oak", 5), jitter = 0.15,
        hit_sound = "chop", break_sound = "tree_fall" }
object{ id = "tree_pine", name = "Сосна", hp = 5, solid = true, drop = "wood", drop_count = { 3, 4 }, tool = "axe",
        sprites = variants("tree_pine", 4), jitter = 0.15,
        hit_sound = "chop", break_sound = "tree_fall" }
object{ id = "tree_birch", name = "Береза", hp = 4, solid = true, drop = "wood", drop_count = { 2, 3 }, tool = "axe",
        sprites = variants("tree_birch", 1), jitter = 0.15, mirror = true,
        hit_sound = "chop", break_sound = "tree_fall" }
object{ id = "tree_sapling", name = "Молоде деревце", hp = 2, drop = "wood", drop_count = { 1, 1 }, tool = "axe",
        sprites = variants("tree_sapling", 1), jitter = 0.2, mirror = true,
        hit_sound = "chop", break_sound = "rustle" }
object{ id = "rock", name = "Камінь", hp = 5, solid = true, drop = "stone", drop_count = { 2, 3 }, tool = "pickaxe",
        hit_sound = "stone_hit", break_sound = "stone_break" }
object{ id = "berry_bush", name = "Кущ ягід", hp = 1, drop = "berries", drop_count = { 2, 3 },
        sprites = variants("berry_bush", 2), jitter = 0.2, mirror = true,
        hit_sound = "rustle", break_sound = "rustle" }
object{ id = "wood_wall", name = "Дерев'яна стіна", hp = 3, solid = true, drop = "wood_wall", tool = "axe",
        hit_sound = "chop", break_sound = "stone_break" }
object{ id = "campfire", name = "Вогнище", hp = 2, solid = true, drop = "campfire",
        light = { radius = 5.5, color = { 255, 165, 80 } }, hit_sound = "stone_hit", break_sound = "stone_break" }

-- Forest undergrowth (PixelLab sheets, tools/art/pixellab_undergrowth.py)
object{ id = "stump", name = "Пень", hp = 3, solid = true, drop = "wood", drop_count = { 1, 2 }, tool = "axe",
        sprites = variants("stump", 2), jitter = 0.15,
        hit_sound = "chop", break_sound = "tree_fall" }
object{ id = "bush", name = "Кущ", hp = 1, sprites = variants("bush", 3), jitter = 0.2, mirror = true,
        hit_sound = "rustle", break_sound = "rustle" }
object{ id = "fern", name = "Папороть", hp = 1, sprites = variants("fern", 3), jitter = 0.3, mirror = true,
        hit_sound = "rustle", break_sound = "rustle" }
object{ id = "mushroom", name = "Гриби", hp = 1, sprites = variants("mushroom", 4), jitter = 0.3, mirror = true,
        hit_sound = "rustle", break_sound = "rustle" }
object{ id = "amanita", name = "Мухомор", hp = 1, sprites = variants("amanita", 4), jitter = 0.3, mirror = true,
        hit_sound = "rustle", break_sound = "rustle" }
object{ id = "mossrock", name = "Камінь з мохом", hp = 4, solid = true, drop = "stone", drop_count = { 1, 2 }, tool = "pickaxe",
        sprites = variants("mossrock", 2), jitter = 0.15,
        hit_sound = "stone_hit", break_sound = "stone_break" }
