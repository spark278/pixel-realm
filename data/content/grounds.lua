-- Ground types. `sprites` are picked at random per tile, `decor` replaces them with `decor_chance`.
-- `blend`: a ground reaches a little onto a neighbouring ground of a lower blend with a ragged edge
-- (its overlays <id>_edge_<side>_<variant>, tools/art/ground_blend.py); 0 or none: it never does.
ground{ id = "water",  name = "Вода", walkable = false, sprites = { "water_0", "water_1", "water_2", "water_3" } }
ground{ id = "sand",   name = "Пісок", blend = 1, sprites = { "sand_0", "sand_1", "sand_2", "sand_3" }, decor = { "sand_4", "sand_5", "sand_6", "sand_7" }, decor_chance = 0.15 }
ground{ id = "grass",  name = "Трава", blend = 3, sprites = { "grass_0", "grass_4", "grass_5" }, decor = { "grass_1", "grass_2", "grass_3" }, decor_chance = 0.22 }
ground{ id = "forest", name = "Лісова підстилка", blend = 4, sprites = { "forest_0", "forest_1", "forest_2", "forest_3" } }
ground{ id = "rocky",  name = "Кам'янистий ґрунт", blend = 2, sprites = { "rocky_0", "rocky_1" }, decor = { "rocky_2", "rocky_3" }, decor_chance = 0.2 }
