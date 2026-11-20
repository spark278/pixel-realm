#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace px {

// Access to the game's data folder. Paths passed in are relative to the data root
// ("content/items.lua", "sprites/objects/rock.png"), so the same code works from the
// build folder, from an installed copy and from Android APK assets.
class Files {
public:
    using Reader = std::function<std::optional<std::string>(const std::string& fullPath)>;
    // Every file under a directory (full path in, paths relative to it out, with '/', any order).
    using Lister = std::function<std::vector<std::string>(const std::string& fullDir)>;

    static void setRoot(std::string root);
    static const std::string& root();
    static std::string fullPath(const std::string& rel);

    // Searches `start` and its parents for a data/ folder (one holding data/<marker> if a marker
    // is given) and returns that data folder.
    static std::optional<std::string> findDataRoot(const std::string& start, const std::string& marker = "");

    // The client swaps in an SDL based reader so files inside an APK can be read too.
    static void setReader(Reader reader);
    static std::optional<std::string> read(const std::string& rel);
    // Files outside the data folder (saves, settings); paths are UTF-8.
    // A UTF-8 path as the OS sees it, for streams (`std::ofstream out(Files::osPath(p))`): a plain
    // std::string path is read in the ANSI code page on Windows and breaks Cyrillic folder names.
    static std::filesystem::path osPath(const std::string& utf8);
    static std::optional<std::string> readAbsolute(const std::string& fullPath);
    static bool writeAbsolute(const std::string& fullPath, const std::string& data);
    static bool existsAbsolute(const std::string& fullPath);
    // Moves a file, replacing `to` if it exists.
    static bool renameAbsolute(const std::string& from, const std::string& to);
    static bool removeAbsolute(const std::string& fullPath);

    // Desktop only (used by hot reload and editors); returns 0 where not supported (APK assets).
    static int64_t modifiedTime(const std::string& rel);
    // Files under relDir (recursive) with the extension, as sorted paths relative to the data root.
    // The engine swaps in an SDL based lister, which also sees APK assets; an empty one restores std::filesystem.
    static void setLister(Lister lister);
    static std::vector<std::string> list(const std::string& relDir, const std::string& extension);
};

}  // namespace px
