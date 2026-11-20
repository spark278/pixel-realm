-- Items. icon = sprite id, food = hunger restored when eaten, places = object put down
-- with right click, tool = tool kind it gives while in the inventory, stack = max per slot.
item{ id = "wood",          name = "Деревина",        icon = "item_wood" }
item{ id = "stone",         name = "Камінь",          icon = "item_stone" }
item{ id = "berries",       name = "Ягоди",           icon = "item_berries", food = 12, use_sound = "eat" }
item{ id = "stone_axe",     name = "Кам'яна сокира",  icon = "item_stone_axe", stack = 1, tool = "axe" }
item{ id = "stone_pickaxe", name = "Кам'яна кирка",   icon = "item_stone_pickaxe", stack = 1, tool = "pickaxe" }
item{ id = "wood_wall",     name = "Дерев'яна стіна", icon = "item_wood_wall", places = "wood_wall" }
item{ id = "campfire",      name = "Вогнище",         icon = "item_campfire", places = "campfire" }
