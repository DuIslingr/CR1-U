#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX // (archive.h brings <windows.h>: its min / max macros would take std::min)
#endif
#include "platform/vita_import_archive.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <set>

#ifdef CR_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace vitaimport {
namespace {
constexpr uint64_t kMaxSave = 8u << 20;      // (a save is some KB: CR3's compressed JSON, the others' fixed records)
constexpr size_t kMaxSaves = 64;             // (four games' SAVEDATA00n0 .. 00n3 are 16, their iOS ones 12)
constexpr uint64_t kMaxArchive = 256u << 20; // (an export's archive is small; a game dump picked by mistake stops here)
// (the entries passed over - not saves -, as decoded: a solid 7z or RAR decodes each to reach the next, so a small archive
// could hold gigabytes of them before its save, the game thread unpacking them all. An export's others - sce_sys/, another
// game's saves - are some MB)
constexpr uint64_t kMaxSkipped = 256u << 20;
const std::string kFolderPrefix = ".vita-import-archive-";

// SAVEDATA####.bin
bool saveName(const std::string &n) {
    if (n.size() != 16 || n.compare(0, 8, "SAVEDATA") != 0 || n.compare(12, 4, ".bin") != 0)
        return false;
    return std::all_of(n.begin() + 8, n.begin() + 12, [](char c) { return c >= '0' && c <= '9'; });
}
// an iOS app's save (vita_import.hpp's iosName): each game's names are another's too, so each folder's are kept apart
bool iosSaveName(const std::string &n) {
    for (const char *game : {"cr1", "cr2", "cr3"})
        for (int k = game[2] == '3' ? 1 : 0; k <= (game[2] == '3' ? 3 : 2); ++k)
            if (n == iosName(game, k))
                return true;
    return false;
}
// a path that stays inside the archive's folder: not absolute, no drive, no ".."
bool inside(const std::string &name) {
    if (name.empty() || name[0] == '/' || name.find(':') != std::string::npos)
        return false;
    return ("/" + name + "/").find("/../") == std::string::npos;
}
} // namespace

std::vector<std::string> unpackSaves(const std::string &path, const std::string &to) {
#ifdef CR_HAVE_LIBARCHIVE
    std::unique_ptr<archive, decltype(&archive_read_free)> a(archive_read_new(), &archive_read_free);
    if (!a)
        throw Error("Cannot read the archive.");
    auto why = [&] {
        const char *s = archive_error_string(a.get());
        return std::string(s && *s ? s : "unknown error");
    };
    // (the formats an export comes in, none of libarchive's filters: some run an outside program when a library is missing)
    archive_read_support_format_zip(a.get());
    archive_read_support_format_7zip(a.get());
    archive_read_support_format_rar(a.get());
    archive_read_support_format_rar5(a.get());
#ifdef _WIN32
    const int opened = archive_read_open_filename_w(a.get(), fs::u8path(path).wstring().c_str(), 1 << 16);
#else
    const int opened = archive_read_open_filename(a.get(), path.c_str(), 1 << 16);
#endif
    if (opened != ARCHIVE_OK)
        throw Error("The archive can't be read: " + why());
    const fs::path out = fs::u8path(to);
    std::vector<std::string> names;
    std::set<std::string> seen;
    std::map<std::string, size_t> folders; // (an iOS save's folder in the archive: its number here)
    std::vector<char> buf(1 << 16);
    archive_entry *e = nullptr;
    int r;
    uint64_t skipped = 0, entries = 0;
    while ((r = archive_read_next_header(a.get(), &e)) == ARCHIVE_OK || r == ARCHIVE_WARN) {
        if (++entries > 10000)
            throw Error("The archive holds too many files for a save export.");
        const char *n = archive_entry_pathname_utf8(e);
        if (!n)
            n = archive_entry_pathname(e);
        std::string name = n ? n : "";
        std::replace(name.begin(), name.end(), '\\', '/');
        const std::string base = name.substr(name.rfind('/') + 1);
        const bool ios = iosSaveName(base);
        // (only a regular file - not a link, hard or symbolic, nor a folder - inside the archive's folder)
        if (!inside(name) || !(ios || saveName(base)) || archive_entry_filetype(e) != AE_IFREG || archive_entry_hardlink(e) ||
            archive_entry_symlink(e)) {
            // (counted by the size it says it is - what passing over it decodes, at most -; one that doesn't say: read through,
            // counted as it decodes)
            if (archive_entry_size_is_set(e)) {
                const la_int64_t size = archive_entry_size(e);
                if (size > 0 && (skipped += uint64_t(size)) > kMaxSkipped)
                    throw Error("The archive holds too much besides saves.");
                archive_read_data_skip(a.get());
            } else
                for (la_ssize_t got; (got = archive_read_data(a.get(), buf.data(), buf.size())) != 0;) {
                    if (got < 0)
                        throw Error("The archive can't be read: " + why());
                    if ((skipped += uint64_t(got)) > kMaxSkipped)
                        throw Error("The archive holds too much besides saves.");
                }
            continue;
        }
        if (!seen.insert(ios ? name : base).second)
            throw Error("The archive holds " + base + " twice.");
        if (seen.size() > kMaxSaves)
            throw Error("The archive holds too many saves.");
        if (archive_entry_size_is_set(e) && uint64_t(archive_entry_size(e)) > kMaxSave)
            throw Error(base + " is too large for a save.");
        fs::path folder = out;
        if (ios) { // (prepare looks for its game's in the folders of the one it is given)
            folder /= "ios" + std::to_string(folders.emplace(name.substr(0, name.size() - base.size()), folders.size() + 1).first->second);
            fs::create_directories(folder);
        }
        std::ofstream f(folder / base, std::ios::binary);
        if (!f)
            throw Error("Cannot write " + base + ".");
        uint64_t total = 0;
        for (la_ssize_t got; (got = archive_read_data(a.get(), buf.data(), buf.size())) != 0;) {
            if (got < 0)
                throw Error("The archive can't be read: " + base + ": " + why());
            if ((total += uint64_t(got)) > kMaxSave)
                throw Error(base + " is too large for a save.");
            if (!f.write(buf.data(), std::streamsize(got)))
                throw Error("Cannot write " + base + ".");
        }
        f.close();
        if (f.fail())
            throw Error("Cannot write " + base + ".");
        names.push_back(base);
    }
    if (r != ARCHIVE_EOF)
        throw Error("The archive can't be read: " + why());
    return names;
#else
    (void)path, (void)to;
    throw Error("This build can't open archives.");
#endif
}

Plan prepareArchive(const std::string &source, const std::string &scratch, const std::string &game) {
    if (scratch.empty())
        throw Error("No profile folder to unpack into.");
    const fs::path base = fs::u8path(scratch);
    fs::create_directories(base);
    // (the profile's import lock, held until this returns: another run's preparation - its folder, swept below as one
    // left by a run that was killed - is never in progress while this one sweeps)
    const ImportLock lock(base);
    if (!lock.held)
        throw Error(lock.busy ? "Another import into this profile is running." : "Cannot make a folder to unpack into.");
    { // (an import's folder left by one that was killed)
        std::error_code ec;
        std::vector<fs::path> stale;
        for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().filename().u8string().compare(0, kFolderPrefix.size(), kFolderPrefix) == 0)
                stale.push_back(it->path());
        for (const fs::path &p : stale)
            fs::remove_all(p, ec);
    }
    const fs::path folder = base / fs::u8path(kFolderPrefix + unique());
    if (!fs::create_directory(folder))
        throw Error("Cannot make a folder to unpack into.");
    struct Gone {
        fs::path p;
        ~Gone() {
            std::error_code ignored;
            fs::remove_all(p, ignored);
        }
    } gone{folder};
    std::error_code ignored; // (the profile's own folder; on a desktop its own user's alone)
    fs::permissions(folder, fs::perms::owner_all, fs::perm_options::replace, ignored);

    const fs::path packed = folder / "picked", saves = folder / "saves";
    {
        std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> in(SDL_IOFromFile(source.c_str(), "rb"), &SDL_CloseIO);
        if (!in)
            throw Error(std::string("Cannot read the archive: ") + SDL_GetError());
        const Sint64 size = SDL_GetIOSize(in.get());
        if (size > Sint64(kMaxArchive))
            throw Error("The archive is too large for saves.");
        std::ofstream o(packed, std::ios::binary);
        if (!o)
            throw Error("Cannot copy the archive.");
        std::vector<char> buf(1 << 16);
        uint64_t total = 0;
        for (size_t n; (n = SDL_ReadIO(in.get(), buf.data(), buf.size())) > 0;) {
            if ((total += n) > kMaxArchive)
                throw Error("The archive is too large for saves.");
            if (!o.write(buf.data(), std::streamsize(n)))
                throw Error("Cannot copy the archive.");
        }
        if (SDL_GetIOStatus(in.get()) == SDL_IO_STATUS_ERROR)
            throw Error(std::string("Cannot read the archive: ") + SDL_GetError());
        o.close();
        if (o.fail())
            throw Error("Cannot copy the archive.");
    }
    fs::create_directory(saves);
    if (unpackSaves(packed.u8string(), saves.u8string()).empty())
        throw Error("No Vita or iOS saves in the archive.");
    return prepare(saves.u8string(), game); // (none of this game's: its own error, as for a folder)
}
} // namespace vitaimport
