#include "platform/paths.hpp"
#include "platform/atomic_file.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <tuple>

namespace cr {

namespace {

constexpr const char* kProfile = "ChaosRingsHD"; // (the profile folder's name)

std::string withSlash(std::string p) {
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    return p;
}

bool isDir(const std::string& p) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(p.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

// A directory counts as game data if it has a known file from the original app.
bool looksLikeData(const std::string& dir) {
    SDL_PathInfo info;
    return SDL_GetPathInfo((dir + "sys.evt").c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

// whether a folder's name is a setup's for a copy it is making or has set aside (setup.hpp): <name>.part, <name>.old -
// any port's, tagged or not, a player's own set-aside copy among them - and <name>.cr1, a <name>.cr1.old an older sweep
// put back by its last extension alone (a suffix the setup keeps for itself: README's folder rules)
bool setupsName(const std::string& name) {
    std::string n = name;
    for (char& c : n) c = char(std::tolower(static_cast<unsigned char>(c)));
    const auto ends = [&](const char* tail) {
        const size_t k = std::strlen(tail);
        return n.size() > k && n.compare(n.size() - k, k, tail) == 0;
    };
    return ends(".part") || ends(".old") || ends(".cr1");
}

// the folders in `dir` (each with its separator), sorted - not the setup's own unfinished ones: <name>.cr1.part (an
// unpacking or copy under way, or cut short) and <name>.cr1.old (the copy it replaces, set aside till the new one is
// in) - nor any port's, nor an earlier build's (<name>.cr-setup.old, untagged ones), nor a <name>.cr1 left beside
// its <name>: setupsName
std::vector<std::string> subfolders(const std::string& dir) {
    std::vector<std::string> out;
    int count = 0;
    char** names = SDL_GlobDirectory(dir.c_str(), "*", 0, &count);
    for (int i = 0; names && i < count; ++i) {
        const std::string n = names[i];
        if (!setupsName(n) && isDir(dir + n)) out.push_back(withSlash(dir + n));
    }
    SDL_free(names);
    std::sort(out.begin(), out.end());
    return out;
}

// a game folder's iOS data: the folder itself, its dataHD/ (the iPad's) or data/ (the iPhone's)
std::string dataIn(const std::string& dir) {
    for (const char* sub : {"", "dataHD/", "data/"})
        if (looksLikeData(dir + sub)) return dir + sub;
    return {};
}

} // namespace

std::vector<std::string> gameFolders() {
    std::vector<std::string> out;
    if (const std::string launcher = launcherDataDir(); !launcher.empty()) { // (RecompLauncher's: its game/ alone - nothing beside the program)
        const std::string g = launcher + "game/";
        SDL_CreateDirectory(g.c_str());
        return {g};
    }
    auto add = [&](const std::string& p) {
        if (p.empty()) return;
        const std::string d = withSlash(p);
        if (std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
    };
#ifdef SDL_PLATFORM_ANDROID
    if (const char* ext = SDL_GetAndroidExternalStoragePath()) add(ext);
#else
    const char* basePath = SDL_GetBasePath();
    const std::string base = basePath ? basePath : "";
#ifdef SDL_PLATFORM_LINUX
    if (const char* image = SDL_getenv("APPIMAGE")) add(std::string(image).substr(0, std::string(image).rfind('/') + 1));
#endif
#ifdef SDL_PLATFORM_MACOS
    if (const size_t app = base.rfind(".app/"); app != std::string::npos) add(base.substr(0, base.rfind('/', app) + 1));
#endif
#ifdef SDL_PLATFORM_IOS
    // (an iPhone's or iPad's: the app's Documents - Info.plist's UIFileSharingEnabled shows it in the Files app,
    // "On My iPhone > Chaos Rings", and in Finder -, not the .app, which can't be written)
    if (const char* docs = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS)) add(docs);
#endif
    add(base);
    if (char* cwd = SDL_GetCurrentDirectory()) add(cwd), SDL_free(cwd);
    add(saveDir()); // (the user folder: where the first start's setup copies the game when the game folder can't be written)
    if (std::string(saveDirKind()) != "per-user") add(peekPerUserDir()); // (and the per-user folder: an earlier install's copy there)
#endif
    return out;
}

std::vector<std::string> releaseFolders(const char* kind) {
    std::vector<std::string> out;
    for (const std::string& g : gameFolders()) {
        const std::string top = g + kind + "/";
        if (!isDir(top)) continue;
        out.push_back(top);
        for (const std::string& a : subfolders(top)) {
            out.push_back(a);
            for (const std::string& b : subfolders(a)) out.push_back(b);
        }
    }
    return out;
}

bool leftoverFolder(const std::string& name) { return name.empty() || name[0] == '.' || setupsName(name); }

std::string findFanTranslation(const std::vector<std::string>& roots, bool& loose) {
    loose = false;
    for (const std::string& root : roots) {
        std::error_code ec;
        const std::filesystem::path r = std::filesystem::u8path(root);
        if (std::filesystem::is_regular_file(r, ec)) return loose = r.filename() == "sys.evt", root;
        std::vector<std::tuple<int, int, std::string>> hits; // (depth, archive?, path): the shallowest, files first, then by name
        std::filesystem::recursive_directory_iterator it(r, std::filesystem::directory_options::skip_permission_denied, ec), end;
        for (; it != end && !ec; it.increment(ec)) {
            if (it.depth() >= 5) it.disable_recursion_pending();
            const std::string f = it->path().filename().u8string();
            if (it->is_directory(ec)) { // (a setup's leftover - this port's or another's, a stale sys.evt in it -: not looked in)
                if (leftoverFolder(f)) it.disable_recursion_pending();
                continue;
            }
            if ((f == "sys.evt" || f == "cr1.psarc") && it->is_regular_file(ec)) { // (the root as given, then '/' - not Windows' '\\' between the parts below it, as the paths the rest of the game makes)
                const std::string base = root.empty() || root.back() == '/' || root.back() == '\\' ? root : root + "/";
                hits.push_back({it.depth(), f == "cr1.psarc", base + it->path().lexically_relative(r).generic_u8string()});
            }
        }
        std::sort(hits.begin(), hits.end());
        if (!hits.empty()) return loose = !std::get<1>(hits.front()), std::get<2>(hits.front());
    }
    return {};
}

std::string findDataDir(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--data") == 0) {
            const std::string d = withSlash(argv[i + 1]);
            return looksLikeData(d) ? d : dataIn(d);
        }
    }
    if (const char* env = SDL_getenv("CR_DATA")) {
        const std::string d = dataIn(withSlash(env));
        if (!d.empty()) return d;
    }
    for (const std::string& r : releaseFolders("ios"))
        if (const std::string d = dataIn(r); !d.empty()) return d;
    // (the user folder's ios/ - where the first start's setup unpacks an .ipa when the game folder can't be written -
    // and the per-user folder's, an earlier install's)
    for (const std::string& top : {saveDir() + "ios/", launcherDataDir().empty() ? peekPerUserDir() + "ios/" : saveDir() + "ios/"}) {
        if (isDir(top)) {
            std::vector<std::string> tries = {top};
            for (const std::string& a : subfolders(top)) {
                tries.push_back(a);
                for (const std::string& b : subfolders(a)) tries.push_back(b);
            }
            for (const std::string& t : tries)
                if (const std::string d = dataIn(t); !d.empty()) return d;
        }
    }
    // the older places: dataHD/ or data/ in a game folder, the .app there, an unpacked .ipa's Payload/
    for (const std::string& g : gameFolders()) {
        if (const std::string d = dataIn(g); !d.empty()) return d;
        std::vector<std::string> apps;
        for (const std::string& top : {g, g + "Payload/"})
            for (const std::string& s : subfolders(top))
                if (s.size() > 5 && s.compare(s.size() - 5, 5, ".app/") == 0) apps.push_back(s);
        for (const std::string& a : apps)
            if (const std::string d = dataIn(a); !d.empty()) return d;
    }
    return {};
}

std::string defaultDataDirHint() {
    const std::vector<std::string> g = gameFolders();
    return g.empty() ? std::string("ios/") : g.front() + "ios/";
}

std::string texturesFolder(const char* which) {
    const std::vector<std::string> g = gameFolders();
    return (g.empty() ? std::string() : g.front()) + "textures/" + which + "/";
}

std::string modelsFolder(const char* which) {
    const std::vector<std::string> g = gameFolders();
    return (g.empty() ? std::string() : g.front()) + "models/" + which + "/";
}

std::string launcherDataDir() {
    const char* d = SDL_getenv("RECOMPLAUNCHER_DATA");
    return d && *d ? withSlash(d) : std::string();
}

namespace {
UserDirChoice gChoice = UserDirChoice::Auto;
std::string gGiven;
const char* gKind = "per-user";
std::string gNote; // (what choosing it did: logged once the log is open - saveDirNote)

// `dir` made and a file written in it and removed again
bool writable(const std::string& dir) {
    SDL_CreateDirectory(dir.c_str());
    if (!isDir(dir)) return false;
    const std::string probe = dir + ".write-test";
    SDL_IOStream* f = SDL_IOFromFile(probe.c_str(), "wb");
    if (!f) return false;
    bool ok = SDL_WriteIO(f, "x", 1) == 1;
    ok = SDL_CloseIO(f) && ok; // (a write the close can't flush - a full disk - isn't one)
    SDL_RemovePath(probe.c_str());
    return ok;
}

bool isFile(const std::string& p) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(p.c_str(), &info) && info.type == SDL_PATHTYPE_FILE;
}

// the saves and settings of an earlier per-user install copied - never moved - into a portable folder that has
// none of its own yet (its first start): settings.ini and every .dat, each only where the portable folder lacks it.
// A copy cut short (a file that failed, the program stopped) leaves .copying-earlier there, naming the files it has
// not copied yet: the next start goes on with those alone - rather than take the settings.ini or save it did copy
// for its own -, each still only where the portable folder lacks it. Not the others: one copied and removed since
// (a save takes cont.dat away) isn't copied back; and Reset Data ends the copy (scene_fx) - the saves it removed
// stay removed. False: that record couldn't be written or read (or, the copy done, removed) - nothing copied without it, and the
// caller keeps to the per-user folder this start, as a copy no next start could finish or tell apart from the player's own
bool copyEarlierSaves(const std::string& to) {
    const std::string pending = to + ".copying-earlier";
    std::vector<std::string> names;
    int count = 0;
    if (isFile(pending)) {
        char* text = static_cast<char*>(SDL_LoadFile(pending.c_str(), nullptr));
        if (!text) return false; // (the record there but unreadable: kept, for a start that can read it - not taken for none left)
        for (const char *at = text, *e; *at; at = *e ? e + 1 : e) {
            e = std::strchr(at, '\n');
            if (!e) e = at + std::strlen(at);
            const std::string n(at, e);
            if (!n.empty() && n != ".." && n.find_first_of("/\\:") == std::string::npos) names.push_back(n); // (a name in the folder alone)
        }
        SDL_free(text);
    } else {
        if (isFile(to + "settings.ini")) return true;
        char** dats = SDL_GlobDirectory(to.c_str(), "*.dat", 0, &count);
        SDL_free(dats);
        if (count > 0) return true; // (saves of its own: not a first start)
    }
    const std::string from = peekPerUserDir();
    if (from == to) return SDL_RemovePath(pending.c_str()) || !isFile(pending);
    if (!isFile(pending)) {
        names = {"settings.ini"};
        char** found = SDL_GlobDirectory(from.c_str(), "*.dat", 0, &count);
        for (int i = 0; found && i < count; ++i) names.push_back(found[i]);
        SDL_free(found);
    }
    std::string todo; // (what is left to copy: in the earlier install, not in the portable folder)
    for (const std::string& n : names)
        if (isFile(from + n) && !isFile(to + n)) todo += n + "\n";
    // (named before a file is copied: a stop meanwhile goes on with them, each one copied by then there already. The
    // record replaced whole - a stop while it is written leaves the one before, not an empty one read as none left)
    auto mark = [&](const std::string& list) {
        if (list.empty()) return SDL_RemovePath(pending.c_str()) || !isFile(pending);
        return crstorage::replaceFile(pending, list);
    };
    if (!mark(todo)) return false;
    int copied = 0;
    std::string failed;
    for (size_t at = 0, e; (e = todo.find('\n', at)) != std::string::npos; at = e + 1) {
        const std::string n = todo.substr(at, e - at);
        const std::string part = to + n + ".part"; // (copied beside it, then renamed: no half-copied file taken for a whole one)
        if (SDL_CopyFile((from + n).c_str(), part.c_str()) && SDL_RenamePath(part.c_str(), (to + n).c_str())) ++copied;
        else failed += n + "\n", SDL_RemovePath(part.c_str());
    }
    if (copied) gNote += std::to_string(copied) + " file(s) copied from the earlier per-user install " + from + " (left there too)\n";
    return failed == todo || mark(failed);
}

// user/ beside the program: the program's folder (an AppImage's: the folder holding it; macOS: the one holding the .app)
std::string portableDir() {
    const char* basePath = SDL_GetBasePath();
    std::string base = basePath ? basePath : "";
#ifdef SDL_PLATFORM_LINUX
    if (const char* image = SDL_getenv("APPIMAGE"); image && *image) base = std::string(image).substr(0, std::string(image).rfind('/') + 1);
#endif
#ifdef SDL_PLATFORM_MACOS
    if (const size_t app = base.rfind(".app/"); app != std::string::npos) base = base.substr(0, base.rfind('/', app) + 1);
#endif
    return base.empty() ? std::string() : withSlash(base) + "user/";
}

bool gPerUserInUse = false; // (the per-user folder chosen as the save folder: never tidied away - peekPerUserDir)

// the per-user folder as the save folder: made where it isn't there (an earlier peekPerUserDir may have taken it away
// empty; a phone's SDL_GetPrefPath doesn't make it again), and kept from then on
std::string usePerUser() {
    const std::string d = perUserDir();
    SDL_CreateDirectory(d.c_str());
    gPerUserInUse = true;
    gKind = "per-user";
    return d;
}

std::string resolveSaveDir() {
    if (const std::string launcher = launcherDataDir(); !launcher.empty()) return gKind = "RecompLauncher", launcher;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    return usePerUser(); // (a phone's app folders)
#else
    if (gChoice == UserDirChoice::Given) {
        const std::string d = withSlash(gGiven);
        SDL_CreateDirectory(d.c_str());
        return gKind = "--user-dir", d;
    }
    if (gChoice == UserDirChoice::PerUser || gChoice == UserDirChoice::Developer) return usePerUser();
    const std::string p = portableDir();
    // (on its own the portable folder is taken where the program's folder is the player's: not an AppImage's
    // folder or beside a macOS .app - /Applications - unless user/ is there already)
    bool beside = true;
#ifdef SDL_PLATFORM_LINUX
    if (const char* image = SDL_getenv("APPIMAGE"); image && *image) beside = false;
#endif
#ifdef SDL_PLATFORM_MACOS
    beside = false;
#endif
    const bool want = gChoice == UserDirChoice::Portable || beside || isDir(p);
    const bool existed = isDir(p);
    if (want && !p.empty() && writable(p)) {
        if (copyEarlierSaves(p)) return gKind = "portable", p;
        // (the copy of the earlier saves couldn't be recorded: this start on the per-user folder, which has them; a
        // user/ this start made goes again - empty, it is all that SDL_RemovePath takes -, so the next is a first start)
        gNote += p + ": the copy of the earlier per-user saves couldn't be recorded - the per-user folder instead\n";
        if (!existed) SDL_RemovePath(p.c_str());
        return usePerUser();
    }
    if (gChoice == UserDirChoice::Portable) gNote += p + " can't be written - the per-user folder instead\n";
    return usePerUser();
#endif
}
} // namespace

void chooseUserDir(UserDirChoice choice, const std::string& folder) { gChoice = choice, gGiven = folder; }

std::string perUserDir() {
    char* pref = SDL_GetPrefPath("preservation", kProfile);
    std::string out = pref ? withSlash(pref) : std::string("./");
    SDL_free(pref);
    return out;
}

std::string peekPerUserDir() {
    const std::string d = perUserDir(); // (SDL_GetPrefPath makes it: taken away again when it's empty, and its parent -
    // never where it is the save folder: always on a phone, and on a desktop once chosen; an empty one there is a fresh
    // install's, its saves and settings still to come)
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    if (!gPerUserInUse && SDL_RemovePath(d.c_str())) {
        const std::string parent = d.substr(0, d.find_last_of("/\\", d.size() - 2) + 1);
        SDL_RemovePath(parent.c_str());
    }
#endif
    return d;
}

std::string saveDir() {
    static const std::string dir = resolveSaveDir();
    // (RecompLauncher's set later than the first call - never in a start, but in tests - still wins)
    if (const std::string launcher = launcherDataDir(); !launcher.empty()) return launcher;
    return dir;
}

const std::string& saveDirNote() {
    saveDir();
    return gNote;
}

const char* saveDirKind() {
    saveDir();
    return launcherDataDir().empty() ? gKind : "RecompLauncher";
}

} // namespace cr
