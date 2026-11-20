-- World generation. Every tile gets a height and a moisture value (0..1) from noise;
-- the FIRST biome whose ranges contain both wins, so keep the catch-all biome last.
-- Short form: objects = { {object, chance per tile}, ... }, the chance spread evenly.
-- Layers place objects in passes, a later layer only on tiles still free:
--   objects      = { {object, weight}, ... }
--   density      = chance per tile; clearing = the chance in clearings, patches = their size in tiles
--                  (groves and clearings come from a noise; without `clearing` the chance is the same everywhere)
--   spacing      = no two objects of the layer closer than this many tiles (up to 4)
--   groups       = the kinds grow in groups about this many tiles across, instead of mixed at random
--   edge         = the chance fades in from the biome's edge over this much noise (~0.05 is a few tiles)
--   rim          = the opposite: only near the biome's edge, fading out over this much noise
--   near, near_density = within `near` tiles of an earlier layer's object the chance is near_density
-- After editing, the console command `regen` rebuilds every chunk you have not changed.
rules{ height_scale = 48, moisture_scale = 64 }

biome{ id = "ocean",  ground = "water",  height = { 0, 0.38 } }
biome{ id = "beach",  ground = "sand",   height = { 0.38, 0.42 }, objects = { { "rock", 0.015 } } }
biome{ id = "hills",  ground = "rocky",  height = { 0.68, 1.01 }, objects = { { "rock", 0.16 }, { "tree_pine", 0.03 } } }
biome{ id = "forest", ground = "forest", moisture = { 0.54, 1.01 }, layers = {
  -- Trees: dense groves and light clearings, never trunk to trunk, oaks, birches and pines in groups, thin at the edge
  { objects = { { "tree_oak", 1 }, { "tree_birch", 0.7 }, { "tree_pine", 1 } }, density = 0.5, clearing = 0.03, patches = 14,
    spacing = 1.5, groups = 20, edge = 0.04 },
  -- Young trees along the edge
  { objects = { { "tree_sapling", 1 } }, density = 0.14, rim = 0.04, spacing = 1.5 },
  -- Bushes, stumps and moss rocks between the trees
  { objects = { { "bush", 4 }, { "berry_bush", 1 }, { "stump", 1 }, { "mossrock", 1 } }, density = 0.05, spacing = 2 },
  -- Ferns and mushrooms at the trees' feet, ferns in patches
  { objects = { { "fern", 5 }, { "mushroom", 1 }, { "amanita", 0.5 } }, density = 0.02, near = 1.5, near_density = 0.22, groups = 6 },
} }
biome{ id = "meadow", ground = "grass",
       objects = { { "tree_oak", 0.035 }, { "berry_bush", 0.025 }, { "rock", 0.01 } } }
