# Промти PixelLab для інтерфейсу (2026-11-12)

Гравець генерує, кладе сюди PNG під іменами нижче, я нарізаю й вбудовую.

## Загальне для всіх
- Фон прозорий, без тексту (текст гра малює сама, українською).
- Зображення без перспективи: прямо спереду, плаский UI.
- Палітра як у меню зараз (`client/menu_style.cpp`): чорнило #0A0605, темна плита #18110E / #2C1C12, бронза #7A5630, світла бронза #A87C48, темне золото #AA5C24, золото #ECAC48, світле золото #FFE496.
- Еталон стилю: `art_prototype/hero_slot/medallion.png` (якщо PixelLab дає style/reference image, підставити його).

Префікс до кожного промта:
`dark fantasy game UI, crisp pixel art, flat front view, bronze and gold ornament on a very dark brown-black base, warm firelight from the top-left, 1px near-black outline, limited palette, no text, transparent background,`

| Файл | Розмір | Промт (після префікса) |
|---|---|---|
| `button.png` | 96x24 | `wide horizontal menu button, dark iron-and-wood slab with a thin bronze frame, small gold diamond studs at both ends, plain empty center for text, simple corners that can be 9-sliced` |
| `button_hover.png` | 96x24 | те саме + `highlighted state: frame turns bright gold, faint warm ember glow inside` |
| `button_disabled.png` | 96x24 | те саме + `disabled state: dull grey-brown, no glow, worn` |
| `panel.png` | 64x64 | `window panel frame for a menu, dark slab with bronze border, gold rivets in the four corners, plain flat dark center, ornament only on edges and corners (9-slice friendly)` |
| `arrow_left.png`, `arrow_right.png` | 16x16 | `small square button with a gold arrow pointing left` / `...pointing right`, bronze frame |
| `field.png` | 48x16 | `sunken dark inset field for text input, thin bronze rim, plain flat center` |
| `slot.png` | 24x24 | `inventory hotbar slot, square dark recessed cell with bronze frame, plain center` |
| `slot_selected.png` | 24x24 | те саме + `selected: bright gold frame with soft ember glow` |
| `bar_frame.png` | 64x12 | `horizontal status bar frame, bronze rim, empty dark interior, small rivets at ends` |
| `icon_health.png` | 12x12 | `red heart icon` |
| `icon_hunger.png` | 12x12 | `roasted meat drumstick icon` |
| `joystick_base.png` | 48x48 | `round virtual joystick base for touch screens, bronze ring, dark translucent center` |
| `joystick_knob.png` | 24x24 | `round joystick knob, polished bronze with gold highlight` |
| `touch_button.png` | 32x32 | `round touch action button, bronze ring, dark face, plain center` |

## Отримано
- 2026-11-12, `sheet1/`: розрізано `tools/art/split_ui_sheet.py` на button, button_hover, button_disabled (106x34), panel (90x94), arrow_left/right (28x30), joystick_base (78x86), joystick_knob (28x29), health_bar (224x21, серце + рамка + заливка разом). Немає: field, slot, slot_selected, icon_hunger, touch_button. Кнопки 34 px заввишки, а в грі 22: вирішити з гравцем (вищі кнопки чи менші картинки). Вбудовано 2026-11-12: кнопки (3 стани), панель, стрілки (гравець вибрав кнопки 34 px). Джойстик і смужка здоров'я ще ні.
