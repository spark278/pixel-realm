-- Controls: bind(action, key, key, ...). Key names are SDL names: "W", "Space", "Left Shift",
-- "F5", "Keypad +", "MouseLeft", "MouseRight", "MouseMiddle", "WheelUp", "WheelDown", "Touch",
-- gamepad: "PadA", "PadB", "PadX", "PadY", "PadLB", "PadRB", "PadLT", "PadRT", "PadStart", "PadBack",
-- "PadUp"... (d-pad), "LStickUp"... / "RStickUp"... (sticks). label(action, text): its name in the key settings.
-- context(name[, parent]): the actions after it only work in that context (the scene on top picks it).
-- Players change keys in Settings -> Controls; their keys go to settings.lua and win over this file.

-- Everywhere
bind("close",      "Escape", "PadB", "PadStart")  label("close", "Назад / пауза")
bind("screenshot", "F12")                         label("screenshot", "Скріншот")
bind("console",    "`")                           label("console", "Консоль")  -- the key left of 1: ё / ~ / '

-- Menus (main menu, pause, settings): keyboard and gamepad navigation
context("menu")
bind("menu_up",     "W", "Up", "PadUp", "LStickUp")                label("menu_up", "Меню: вгору")
bind("menu_down",   "S", "Down", "PadDown", "LStickDown")          label("menu_down", "Меню: вниз")
bind("menu_left",   "A", "Left", "PadLeft", "LStickLeft")          label("menu_left", "Меню: ліворуч")
bind("menu_right",  "D", "Right", "PadRight", "LStickRight")       label("menu_right", "Меню: праворуч")
bind("menu_select", "Return", "Space", "Keypad Enter", "PadA")     label("menu_select", "Меню: вибрати")

-- In the world
context("game")
bind("move_up",    "W", "Up", "PadUp", "LStickUp")           label("move_up", "Вгору")
bind("move_down",  "S", "Down", "PadDown", "LStickDown")     label("move_down", "Вниз")
bind("move_left",  "A", "Left", "PadLeft", "LStickLeft")     label("move_left", "Ліворуч")
bind("move_right", "D", "Right", "PadRight", "LStickRight")  label("move_right", "Праворуч")
bind("primary",    "MouseLeft")                              label("primary", "Добувати / бити")
bind("secondary",  "MouseRight")                             label("secondary", "Їсти / будувати")
for i = 1, 8 do bind("slot_" .. i, tostring(i)) label("slot_" .. i, "Комірка " .. i) end
bind("slot_next",  "WheelDown", "PadRB")                     label("slot_next", "Наступна комірка")
bind("slot_prev",  "WheelUp", "PadLB")                       label("slot_prev", "Попередня комірка")
bind("craft",      "C", "PadY")                              label("craft", "Крафт")
bind("zoom_in",    "=", "Keypad +")                          label("zoom_in", "Наблизити")
bind("zoom_out",   "-", "Keypad -")                          label("zoom_out", "Віддалити")
bind("save",       "F5")                                     label("save", "Зберегти")
bind("help",       "H", "PadBack")                           label("help", "Підказка")
bind("editor",     "F2")                                     label("editor", "Редактор світу")

-- The world editor (F2): everything of "game" works too
context("editor", "game")
bind("undo",       "Z")                                      label("undo", "Скасувати (з Ctrl)")

-- These work even while a dev tools window has keyboard focus.
context()
global("console", "editor", "screenshot")
