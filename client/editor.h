#pragma once
#include <optional>
#include <vector>

#include "game.h"
#include "gfx/assets.h"

// In-game world editor (F2): paint ground, place or erase objects with a square brush,
// flood fill ground, pick what is under the cursor, undo with Ctrl+Z.
// Edits go straight into the world and are saved with it.
class Editor {
public:
    enum class Tool { Ground, Object, Erase, Fill, Pick };

    bool active = false;
    Tool tool = Tool::Ground;
    GroundId ground = 1;
    ObjectId object = 1;
    int brush = 1;
    float cameraSpeed = 14;  // tiles per second

    // Called every frame while active. `paint` = primary button held over the world.
    void update(Game& game, std::optional<px::Vec2i> tile, bool paint);
    void undo(Game& game);
    std::vector<px::Vec2i> brushTiles(px::Vec2i center) const;
    void drawPalette(Game& game, const px::Assets& assets);  // ImGui window
    size_t undoSteps() const { return undo_.size(); }

private:
    struct Change {
        px::Vec2i tile;
        GroundId ground;
        ObjectId object;
    };
    void record(Game& game, px::Vec2i t);
    void floodFill(Game& game, px::Vec2i start);

    bool stroke_ = false;
    std::vector<Change> current_;
    std::vector<std::vector<Change>> undo_;
};
