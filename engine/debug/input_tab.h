#pragma once

namespace px {

class Input;

// The "Клавіші" tab of the dev window: every input action by context, a click on a key (or on +)
// waits for the new one. Every game gets it; a game's own key settings screen can use the same
// Input calls (capture, removeKey, resetKeys).
void drawInputTab(Input& input);

}  // namespace px
