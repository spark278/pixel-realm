-- Controls of the hello example: bind(action, key, key, ...), SDL key names and gamepad names
-- (see engine/platform/input.h). The dev window's "Клавіші" tab changes them while the game runs.
bind("move_up",    "W", "Up", "PadUp", "LStickUp")
bind("move_down",  "S", "Down", "PadDown", "LStickDown")
bind("move_left",  "A", "Left", "PadLeft", "LStickLeft")
bind("move_right", "D", "Right", "PadRight", "LStickRight")
bind("jump",       "Space", "PadA")
bind("quit",       "Escape", "PadBack")
bind("dev_ui",     "F1")
bind("hitboxes",   "F2")
bind("console",    "`")
global("console", "dev_ui")
