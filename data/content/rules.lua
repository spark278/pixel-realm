-- Game rules: every tweakable number. Saved changes apply to the running game at once.
rules{
  day_seconds = 360,        -- real seconds per in-game day
  start_time = 0.3,         -- 0 = midnight, 0.5 = noon
  player_speed = 3.2,       -- tiles per second
  reach = 2.2,              -- how far the player can hit / build, in tiles
  hunger_rate = 0.25,       -- food points lost per second
  starve_damage = 1.0,      -- health lost per second when food is 0
  regen_rate = 0.5,         -- health restored per second ...
  regen_above_hunger = 50,  -- ... while food is above this
  hit_cooldown = 0.4,
  use_cooldown = 0.25,
  tool_damage = 2,          -- damage with the right tool (bare hands: 1)
  spawn_ground = "grass",
}
