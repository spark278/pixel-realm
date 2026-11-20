-- Sounds. A random file and a random pitch in `pitch` are chosen on each play.
-- WAV and OGG are supported; paths are relative to data/sounds. music = true for looping tracks.
sound{ id = "chop",        files = { "chop_1.wav", "chop_2.wav" }, volume = 0.7, pitch = { 0.9, 1.1 } }
sound{ id = "tree_fall",   files = { "tree_fall.wav" }, volume = 0.8, pitch = { 0.9, 1.05 } }
sound{ id = "stone_hit",   files = { "stone_hit_1.wav", "stone_hit_2.wav" }, volume = 0.6, pitch = { 0.9, 1.15 } }
sound{ id = "stone_break", files = { "stone_break.wav" }, volume = 0.8, pitch = { 0.9, 1.1 } }
sound{ id = "rustle",      files = { "rustle.wav" }, volume = 0.6, pitch = { 0.85, 1.2 } }
sound{ id = "pickup",      files = { "pickup.wav" }, volume = 0.5, pitch = { 0.95, 1.1 } }
sound{ id = "place",       files = { "place.wav" }, volume = 0.7, pitch = { 0.9, 1.1 } }
sound{ id = "eat",         files = { "eat.wav" }, volume = 0.7, pitch = { 0.9, 1.15 } }
sound{ id = "craft",       files = { "craft.wav" }, volume = 0.6 }
sound{ id = "message",     files = { "message.wav" }, volume = 0.4 }
sound{ id = "ui_click",    files = { "ui_click.wav" }, volume = 0.4 }
sound{ id = "ui_hover",    files = { "ui_hover.wav" }, volume = 0.5 }
sound{ id = "menu_ambience", files = { "menu_ambience.wav" }, volume = 0.6, music = true }  -- old placeholder (wind and drone)
sound{ id = "menu_music",  files = { "menu_music.ogg" }, volume = 0.6, music = true }      -- 4-hymn-orchestral-build.mp3 via tools/audio/make_loop.py
