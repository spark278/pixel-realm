-- Character creator options. Parts are PNG frame strips in characters/parts (drawn in marker
-- colours; the male and the female from PixelLab by tools/art/pixellab_hero.py); the game recolours them with the palettes below.
-- Ramps are { highlight, base, shadow, deep shadow }; eyes take one colour and the game builds
-- the ramp. Order matters: saves store the index.
-- Edit while the game runs: the character updates at once.

outline = "#141018"

bodies = {
  { id = "male",   name = "Чоловік", default_name = "Мандрівник",  hair = { "undercut", "pompadour", "flowing", "manbun", "tail", "locs", "afro", "viking", "bald" },
    builds = { "normal", "lean", "athletic", "heavy", "muscular" } },
  { id = "female", name = "Жінка",   default_name = "Мандрівниця", hair = { "long", "ponytail", "bob", "pixie", "bun", "braid", "twintails", "curly", "wavy", "hime", "spacebuns", "sidebraid", "dreads" },
    builds = { "normal", "slim", "athletic", "curvy", "strong" } },
}

-- Builds: the first in a body's list uses <body>_body_<view>.png and <body>_underwear_<view>.png, the
-- others <body>_body_<build>_<view>.png and <body>_underwear_<build>_<view>.png (tools/art/pixellab_hero.py
-- reshapes the figure for each). A body without "builds" has one.
builds = { normal = "Звичайна", slim = "Струнка", lean = "Худорлява", athletic = "Спортивна",
           curvy = "Пишна", strong = "Сильна", heavy = "Кремезна", muscular = "М'язиста" }

hair_styles = {
  undercut = "Андеркат", pompadour = "Помпадур", flowing = "Розпущене", manbun = "Гулька",
  tail = "Хвіст", locs = "Дреди", afro = "Афро", viking = "Вікінг", bald = "Лиса",
  long = "Довге", ponytail = "Хвіст", bob = "Каре",
  pixie = "Піксі", bun = "Пучок", braid = "Коса", twintails = "Хвостики",
  curly = "Кучері", wavy = "Хвилясте", hime = "Хіме", spacebuns = "Два пучки",
  sidebraid = "Коса набік", dreads = "Дреди",
}

skin = {
  { name = "Світла",    colors = { "#fde6cf", "#f6d2b0", "#dfa483", "#b0705a" } },
  { name = "Бліда",     colors = { "#fff1e8", "#fbe2d4", "#e6b8a6", "#b68478" } },
  { name = "Смаглява",  colors = { "#f5d1a6", "#e2b083", "#bf855c", "#8e5a3c" } },
  { name = "Засмагла",  colors = { "#e0a87a", "#c98e5f", "#a2663f", "#74432a" } },
  { name = "Темна",     colors = { "#a8714c", "#8d5a3b", "#6a3f28", "#47271a" } },
}

hair_colors = {
  { name = "Чорне",      colors = { "#6a6070", "#3a3236", "#2a2328", "#16121a" } },
  { name = "Каштанове",  colors = { "#a86a3e", "#7a4a2a", "#5a341c", "#3a2010" } },
  { name = "Русяве",     colors = { "#dcb27a", "#b88a52", "#8e6436", "#5e4020" } },
  { name = "Біляве",     colors = { "#f8e7a8", "#e8c46a", "#b98a3e", "#7a5428" } },
  { name = "Руде",       colors = { "#ff9a5a", "#d8662e", "#a2421c", "#6a2810" } },
  { name = "Сиве",       colors = { "#e4e4e8", "#b4b4ba", "#86868e", "#5a5a64" } },
  { name = "Біле",       colors = { "#ffffff", "#e8eaee", "#bcc2cc", "#8a92a0" } },
  { name = "Синє",       colors = { "#8aaaf8", "#5a7fe0", "#3a56b0", "#22337a" } },
  { name = "Фіолетове",  colors = { "#7d5a8a", "#4e3a5e", "#33263f", "#1d1626" } },
  { name = "Рожеве",     colors = { "#ffc0d8", "#f08cb4", "#c45e8c", "#8a3a62" } },
}

eye_colors = {
  { name = "Карі",        color = "#8a5228" },
  { name = "Блакитні",    color = "#4a90e8" },
  { name = "Зелені",      color = "#3ea84e" },
  { name = "Сірі",        color = "#8a98a6" },
  { name = "Бурштинові",  color = "#e09a24" },
  { name = "Фіолетові",   color = "#9a5ad8" },
  { name = "Червоні",     color = "#d23a3a" },
}

underwear_colors = {
  { name = "Білі",     colors = { "#ffffff", "#e6e2d8", "#bdb5a5", "#8a8274" } },
  { name = "Сірі",     colors = { "#b8b8bc", "#9a9a9e", "#74747a", "#4e4e56" } },
  { name = "Сині",     colors = { "#6a8ac8", "#4a6aa8", "#344e84", "#22345c" } },
  { name = "Червоні",  colors = { "#d4645a", "#b4443a", "#862e26", "#5a1c18" } },
  { name = "Зелені",   colors = { "#7aaa6a", "#5a8a4a", "#406634", "#2a4422" } },
  { name = "Чорні",    colors = { "#54545c", "#3a3a40", "#26262c", "#16161a" } },
}
