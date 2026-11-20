#include "core/files.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace px {

namespace stdfs = std::filesystem;

namespace {
// UTF-8 std::string <-> path, so Cyrillic folder names work on Windows.
stdfs::path toPath(const std::string& s) { return stdfs::path(reinterpret_cast<const char8_t*>(s.c_str())); }
std::string fromPath(const stdfs::path& p) {
    std::u8string u = p.generic_u8string();
    return std::string(u.begin(), u.end());
}

std::optional<std::string> readFile(const std::string& path) {
    std::ifstream in(toPath(path), std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::vector<std::string> listDir(const std::string& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    stdfs::path base = toPath(dir);
    for (auto it = stdfs::recursive_directory_iterator(base, ec); !ec && it != stdfs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file()) out.push_back(fromPath(stdfs::relative(it->path(), base)));
    return out;
}

std::string dataRoot = "data";
Files::Reader reader = readFile;
Files::Lister lister = listDir;
}  // namespace

void Files::setRoot(std::string root) {
    std::replace(root.begin(), root.end(), '\\', '/');
    while (!root.empty() && root.back() == '/') root.pop_back();
    dataRoot = std::move(root);
}

const std::string& Files::root() { return dataRoot; }

std::string Files::fullPath(const std::string& rel) { return dataRoot + "/" + rel; }

std::optional<std::string> Files::findDataRoot(const std::string& start, const std::string& marker) {
    std::error_code ec;
    stdfs::path dir = toPath(start);
    for (int depth = 0; depth < 6 && !dir.empty(); ++depth) {
        if (stdfs::is_directory(dir / "data" / toPath(marker), ec)) return fromPath(dir / "data");
        stdfs::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    return std::nullopt;
}

void Files::setReader(Reader r) { reader = std::move(r); }

std::optional<std::string> Files::read(const std::string& rel) { return reader(fullPath(rel)); }

std::filesystem::path Files::osPath(const std::string& utf8) { return toPath(utf8); }

std::optional<std::string> Files::readAbsolute(const std::string& path) { return readFile(path); }

bool Files::writeAbsolute(const std::string& path, const std::string& data) {
    std::ofstream out(toPath(path), std::ios::binary);
    out.write(data.data(), (std::streamsize)data.size());
    return bool(out);
}

bool Files::existsAbsolute(const std::string& path) {
    std::error_code ec;
    return stdfs::exists(toPath(path), ec);
}

bool Files::renameAbsolute(const std::string& from, const std::string& to) {
    std::error_code ec;
    stdfs::rename(toPath(from), toPath(to), ec);
    if (ec && stdfs::exists(toPath(to))) {  // some platforms refuse to replace a file
        ec.clear();
        stdfs::remove(toPath(to), ec);
        stdfs::rename(toPath(from), toPath(to), ec);
    }
    return !ec;
}

bool Files::removeAbsolute(const std::string& path) {
    std::error_code ec;
    return stdfs::remove(toPath(path), ec);
}

int64_t Files::modifiedTime(const std::string& rel) {
    std::error_code ec;
    auto t = stdfs::last_write_time(toPath(fullPath(rel)), ec);
    return ec ? 0 : (int64_t)t.time_since_epoch().count();
}

void Files::setLister(Lister l) { lister = l ? std::move(l) : Lister(listDir); }

std::vector<std::string> Files::list(const std::string& relDir, const std::string& extension) {
    std::vector<std::string> out;
    for (const std::string& f : lister(fullPath(relDir)))
        if (f.size() > extension.size() && f.ends_with(extension)) out.push_back(relDir + "/" + f);
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace px
