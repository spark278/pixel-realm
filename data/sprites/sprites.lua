-- Sprite definitions. Paths are relative to data/sprites.
--   foot   = pixel that stands on the world point (for ground tiles: the top corner of the diamond)
--   frames = horizontal strip of animation frames, fps = playback speed
--   rect   = {x, y, w, h} to cut a sprite out of a bigger sheet (optional)
-- Edit a PNG or this file while the game runs: changes appear within a second.

-- Ground tiles: 64x32 iso diamonds. Grass, forest and sand decor from PixelLab (tools/art/pixellab_ground.py),
-- plain sand, rocky and water painted by tools/art/world_art.py
for v = 4, 7 do
  sprite{ id = "sand_" .. v, file = "ground/sand_" .. v .. ".png", foot = { 32, 0 } }  -- decor
end
for _, g in ipairs({ "forest", "sand", "rocky" }) do
  for v = 0, 3 do
    sprite{ id = g .. "_" .. v, file = "ground/" .. g .. "_" .. v .. ".png", foot = { 32, 0 } }
  end
end
for v = 0, 5 do
  sprite{ id = "grass_" .. v, file = "ground/grass_" .. v .. ".png", foot = { 32, 0 } }
end
for v = 0, 3 do
  sprite{ id = "water_" .. v, file = "ground/water_" .. v .. ".png", frames = 2, fps = 1.5, foot = { 32, 0 } }
end
-- Ground transitions (tools/art/ground_blend.py): a ground reaching onto a lower neighbour, per side and shape
for _, g in ipairs({ "sand", "rocky", "grass", "forest" }) do
  for d = 0, 7 do
    for v = 0, 2 do
      local id = g .. "_edge_" .. d .. "_" .. v
      sprite{ id = id, file = "ground/" .. id .. ".png", foot = { 32, 0 } }
    end
  end
end

-- World objects (tools/art/world_art.py): foot = where the trunk or base stands on the tile centre
sprite{ id = "tree_oak",   file = "objects/tree_oak.png",   foot = { 38, 104 } }  -- old painted oak, unused
-- Oaks from PixelLab, enlarged with Scale2x (tools/art/pixellab_objects.py), variants of the tree_oak object
sprite{ id = "tree_oak_0", file = "objects/tree_oak_0.png", foot = { 56, 119 } }
sprite{ id = "tree_oak_1", file = "objects/tree_oak_1.png", foot = { 64, 119 } }
sprite{ id = "tree_oak_2", file = "objects/tree_oak_2.png", foot = { 56, 119 } }
sprite{ id = "tree_oak_3", file = "objects/tree_oak_3.png", foot = { 58, 115 } }
sprite{ id = "tree_pine",  file = "objects/tree_pine.png",  foot = { 30, 116 } }  -- old painted pine, unused
-- Pines from PixelLab, enlarged with Scale2x (tools/art/pixellab_objects.py), variants of the tree_pine object
sprite{ id = "tree_pine_0", file = "objects/tree_pine_0.png", foot = { 38, 115 } }
sprite{ id = "tree_pine_1", file = "objects/tree_pine_1.png", foot = { 34, 111 } }
sprite{ id = "tree_pine_2", file = "objects/tree_pine_2.png", foot = { 38, 117 } }
-- Trees from PixelLab sheets as drawn, 128x128 cells (tools/art/pixellab_trees.py --install); the new oak and
-- pine are extra variants next to the old Scale2x ones for now
sprite{ id = "tree_oak_4", file = "objects/tree_oak_4.png", foot = { 63, 116 } }
sprite{ id = "tree_pine_3", file = "objects/tree_pine_3.png", foot = { 34, 118 } }
sprite{ id = "tree_birch_0", file = "objects/tree_birch_0.png", foot = { 30, 111 } }
sprite{ id = "tree_sapling_0", file = "objects/tree_sapling_0.png", foot = { 17, 46 } }
sprite{ id = "rock",       file = "objects/rock.png",       foot = { 24, 30 } }
sprite{ id = "berry_bush", file = "objects/berry_bush.png", foot = { 23, 31 } }  -- old painted bush, unused
-- Forest undergrowth from PixelLab sheets (tools/art/pixellab_undergrowth.py --install): all as drawn,
-- mushrooms from the first (small) sheet
sprite{ id = "stump_0", file = "objects/stump_0.png", foot = { 22, 43 } }
sprite{ id = "stump_1", file = "objects/stump_1.png", foot = { 16, 32 } }
sprite{ id = "bush_0", file = "objects/bush_0.png", foot = { 26, 40 } }
sprite{ id = "bush_1", file = "objects/bush_1.png", foot = { 24, 42 } }
sprite{ id = "bush_2", file = "objects/bush_2.png", foot = { 24, 43 } }
sprite{ id = "berry_bush_0", file = "objects/berry_bush_0.png", foot = { 24, 41 } }
sprite{ id = "berry_bush_1", file = "objects/berry_bush_1.png", foot = { 24, 41 } }
sprite{ id = "fern_0", file = "objects/fern_0.png", foot = { 8, 42 } }
sprite{ id = "fern_1", file = "objects/fern_1.png", foot = { 8, 43 } }
sprite{ id = "fern_2", file = "objects/fern_2.png", foot = { 30, 34 } }
sprite{ id = "mossrock_0", file = "objects/mossrock_0.png", foot = { 36, 40 } }
sprite{ id = "mossrock_1", file = "objects/mossrock_1.png", foot = { 26, 36 } }
sprite{ id = "mushroom_0", file = "objects/mushroom_0.png", foot = { 11, 17 } }
sprite{ id = "mushroom_1", file = "objects/mushroom_1.png", foot = { 11, 17 } }
sprite{ id = "mushroom_2", file = "objects/mushroom_2.png", foot = { 11, 16 } }
sprite{ id = "mushroom_3", file = "objects/mushroom_3.png", foot = { 10, 16 } }
sprite{ id = "amanita_0", file = "objects/amanita_0.png", foot = { 8, 17 } }
sprite{ id = "amanita_1", file = "objects/amanita_1.png", foot = { 8, 17 } }
sprite{ id = "amanita_2", file = "objects/amanita_2.png", foot = { 8, 17 } }
sprite{ id = "amanita_3", file = "objects/amanita_3.png", foot = { 8, 17 } }
sprite{ id = "wood_wall",  file = "objects/wood_wall.png",  foot = { 32, 48 } }
sprite{ id = "campfire",   file = "objects/campfire.png",   frames = 2, fps = 6, foot = { 22, 38 } }

-- Characters: frame 0 standing, 1 left step, 2 right step
sprite{ id = "player_front", file = "characters/player_front.png", frames = 3, foot = { 7, 21 } }
sprite{ id = "player_back",  file = "characters/player_back.png",  frames = 3, foot = { 7, 21 } }

-- Item icons (16x16)
for _, id in ipairs({ "wood", "stone", "berries", "stone_axe", "stone_pickaxe", "wood_wall", "campfire" }) do
  sprite{ id = "item_" .. id, file = "items/" .. id .. ".png", foot = { 8, 8 } }
end

-- UI
sprite{ id = "shadow",       file = "ui/shadow.png",       foot = { 16, 6 } }
sprite{ id = "tile_outline", file = "ui/tile_outline.png", foot = { 32, 0 } }
-- The "new hero" place on the heroes carousel: a hero-sized frame (tools/art/hero_slot_icon.py, medallion)
sprite{ id = "hero_slot",    file = "ui/hero_slot.png",    foot = { 25, 69 } }
-- Menu art from PixelLab (art_prototype/pixellab_ui/). Buttons and the panel are cut into nine by
-- client/menu_style.cpp straight from their PNGs; the arrows are plain sprites.
sprite{ id = "menu_arrow_left",  file = "ui/menu_arrow_left.png",  foot = { 0, 0 } }
sprite{ id = "menu_arrow_right", file = "ui/menu_arrow_right.png", foot = { 0, 0 } }

-- Main menu background: generated with ComfyUI (tools/ai_art.py), 672x384
sprite{ id = "menu_background", file = "ui/menu_background.png", foot = { 0, 0 } }
sprite{ id = "creator_background", file = "ui/creator_background.png", foot = { 0, 0 } }  -- tavern, painted by tools/art/tavern_background.py, 336x192
