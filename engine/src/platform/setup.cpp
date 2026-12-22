#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX // (archive.h brings <windows.h>: its min / max macros would take std::min)
#endif
#include "platform/setup.hpp"
#include "platform/paths.hpp"
#include "platform/dialogs.hpp"
#include "platform/ui_text.hpp"
#include "platform/atomic_file.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#include <system_error>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#ifdef CR_HAVE_VITA_DECRYPT
#include "assets/vita_pfs.hpp"
#include "crypto/crypto.hpp"
#endif
#ifdef CR_HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#if defined(CR_HAVE_ZLIB)
#include <zlib.h>
#endif

namespace cr {

namespace {

using uitext::tr;
using uitext::trf;

std::string withSlash(std::string p) {
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    return p;
}
bool isDir(const std::string& p) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(p.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}
std::string parentOf(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? std::string() : p.substr(0, s + 1);
}
std::string baseName(std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}
bool endsWith(const std::string& s, const char* tail) {
    const size_t n = std::strlen(tail);
    if (s.size() < n) return false;
    for (size_t k = 0; k < n; ++k)
        if (std::tolower(static_cast<unsigned char>(s[s.size() - n + k])) != tail[k]) return false;
    return true;
}

bool exists(const std::string& p) { return SDL_GetPathInfo(p.c_str(), nullptr); }
// whether a <dir>.cr1.unpacked list (its "name size\n" lines) has `line` as a whole line - not the tail of another's
// ("a.zip 100" isn't "xa.zip 100")
bool listed(const std::string& list, const std::string& line) { return ("\n" + list).find("\n" + line) != std::string::npos; }
// an .ipa's Payload/<name>.app name - the archive's own words - as one folder's name: none that Windows reads as a
// path of its own (a backslash, a drive's ':') nor one that climbs out ("..")
bool safeAppName(const std::string& n) {
    return !n.empty() && n.find_first_of("\\:") == std::string::npos && n.find("..") == std::string::npos;
}
std::filesystem::path fsPath(const std::string& s) { // (UTF-8, as SDL's paths are)
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}

// A phone (Android): no folder dialog - a folder is copied in over USB, then found where it was
// put -, and the picker's files are content:// URIs, copied into the game folder before they're
// read. (CRU_SETUP_PHONE: a test's, on a PC)
bool phone() {
#ifdef SDL_PLATFORM_ANDROID
    return true;
#else
    static const bool on = SDL_getenv("CRU_SETUP_PHONE") != nullptr;
    return on;
#endif
}

// the folder and what's under it, gone (the port's own unpacking, when it turns out not the game). A link in it -
// or the folder itself a link - goes as a link: what it points to stays
void removeTree(const std::string& dir) {
    std::string d = dir;
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) d.pop_back(); // (a trailing slash would follow a link)
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::u8path(d), ec);
}

// A rename (SDL_RenamePath's: MoveFileExW, MOVEFILE_REPLACE_EXISTING on Windows). On Windows a folder can't be renamed
// while something else has a file in it open, nor a name taken that a removal left pending: an antivirus scanning the
// files just copied into it, the search indexer, a backup - ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION or
// ERROR_LOCK_VIOLATION for a moment. Those are tried again for about 1.3 s (10 ms, doubling) before the rename counts
// as failed - not where an existing folder is in the way, which waiting doesn't change. (CR1-U's windows-dlss CI: every
// Vita setup of one vita-shared run refused, its freshly copied PCSG00457.part not renamed to PCSG00457.) A failure is
// logged with the system's reason
bool renamePath(const std::string& from, const std::string& to) {
#ifdef _WIN32
    const std::wstring wf = fsPath(from).wstring(), wt = fsPath(to).wstring();
    DWORD err = 0;
    for (DWORD wait = 10;; wait *= 2) {
        if (MoveFileExW(wf.c_str(), wt.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) break;
        std::error_code ec;
        if (wait > 640 || std::filesystem::is_directory(std::filesystem::symlink_status(fsPath(to), ec))) break; // (a folder there: no use)
        Sleep(wait);
    }
    const std::string why = std::system_category().message(int(err));
    SDL_SetError("Couldn't rename path: %s", why.c_str());
    SDL_Log("setup: %s can't be renamed %s: %s (error %lu)", from.c_str(), to.c_str(), why.c_str(), static_cast<unsigned long>(err));
    return false;
#else
    if (SDL_RenamePath(from.c_str(), to.c_str())) return true;
    SDL_Log("setup: %s can't be renamed %s: %s", from.c_str(), to.c_str(), SDL_GetError());
    return false;
#endif
}

// ---- the port's own names in the shared folders (setup.hpp, kOwnTag)

// ".cr1.<role>": a hidden one's whole name (".cr1.unpack"), a staged or set-aside one's tail ("<name>.cr1.part")
std::string ownName(const char* role) { return std::string(".") + kOwnTag + "." + role; }
// (the trilogy's vita/PCSG00457/: the four ports' one folder - its .part and .old are the shared protocol's, untagged:
// a run of any of them cut short between publishDir's two renames leaves it where the other three look for it)
bool trilogyShared(const std::string& done) { return baseName(done) == "PCSG00457" && baseName(parentOf(done)) == "vita"; }
// `done`'s staged copy and the one set aside (a folder's keep its separator)
std::string tailed(const std::string& done, const char* role) {
    std::string d = done;
    const bool slash = !d.empty() && (d.back() == '/' || d.back() == '\\');
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) d.pop_back();
    return d + (trilogyShared(d) ? "." + std::string(role) : ownName(role)) + (slash ? "/" : "");
}
std::string partOf(const std::string& done) { return tailed(done, "part"); }
// (still ending in ".old", as every port's: skipped where the release folders are looked for - a player's own
// <name>.old there is theirs, which the setup and its sweep never touch)
std::string oldOf(const std::string& done) { return tailed(done, "old"); }
// an earlier CR1-U's name for a copy it set aside: <name>.cr-setup.old (the trilogy's PCSG00457 too, before it took the
// shared .old) - no other port's ever. Put back or dropped by the sweep as before, never written again
const char* const kLegacyOld = ".cr-setup.old";

// `part` (a finished copy, checked) put in place as `done`: the copy there before set aside as <done>.cr1.old/ (oldOf;
// the trilogy's shared folder's PCSG00457.old/) until the new one is there - put back when the rename fails -, then
// removed; never a failure that leaves neither. One there already is a run cut short's: without its <done>/ (stopped
// between the two renames) the only copy there - put back first, not removed -; beside it, the leftover of one that
// finished. False: `part` left where it is, for the caller to remove
bool publishDir(const std::string& part, const std::string& done) {
    std::string d = done;
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) d.pop_back();
    const std::string old = oldOf(d);
    if (isDir(old) && !exists(d) && !renamePath(old, d)) return false; // (not put back: not risked)
    const bool had = isDir(done);
    if (isDir(old)) removeTree(old);
    if (had && !renamePath(d, old)) return false;
    if (!renamePath(part, done)) {
        if (had) renamePath(old, d);
        return false;
    }
    if (had) removeTree(old);
    return true;
}

// ---- copying, its bytes counted (the progress bar's)

uint64_t fileBytes(const std::string& p) {
    SDL_PathInfo info{};
    return SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0;
}
uint64_t treeBytes(const std::string& dir) {
    uint64_t total = 0;
    SDL_EnumerateDirectory(
        dir.c_str(),
        [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
            const std::string p = std::string(parent) + name;
            *static_cast<uint64_t*>(user) += isDir(p) ? treeBytes(withSlash(p)) : fileBytes(p);
            return SDL_ENUM_CONTINUE;
        },
        &total);
    return total;
}
struct Copier {
    std::function<void(double)> progress;
    uint64_t total = 0, done = 0;
    bool file(const std::string& from, const std::string& to) {
        std::FILE* in = std::fopen(from.c_str(), "rb");
        if (!in) return false;
        std::FILE* out = std::fopen(to.c_str(), "wb");
        if (!out) return std::fclose(in), false;
        std::vector<uint8_t> buf(1 << 20);
        bool ok = true;
        for (size_t n; ok && (n = std::fread(buf.data(), 1, buf.size(), in)) > 0;) {
            ok = std::fwrite(buf.data(), 1, n, out) == n;
            done += n;
            if (progress && total) progress(double(done) / double(total));
        }
        ok = ok && !std::ferror(in);
        std::fclose(in);
        ok = std::fclose(out) == 0 && ok;
        if (!ok) SDL_RemovePath(to.c_str());
        return ok;
    }
    bool tree(const std::string& from, const std::string& to) {
        if (!isDir(to) && !SDL_CreateDirectory(to.c_str())) return false;
        struct Ctx {
            Copier* c;
            std::string to;
            bool ok = true;
        } ctx{this, withSlash(to)};
        const bool listed = SDL_EnumerateDirectory( // (a folder that can't be listed: failed, not copied as an empty one)
            from.c_str(),
            [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
                Ctx& x = *static_cast<Ctx*>(user);
                const std::string p = std::string(parent) + name;
                x.ok = isDir(p) ? x.c->tree(withSlash(p), x.to + name) : x.c->file(p, x.to + name);
                return x.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
            },
            &ctx);
        return listed && ctx.ok;
    }
};

// what the last failure was - the callers that try the next folder when one can't be written tell it
// by this, not by its message (translated)
enum class Failed { Other, CantBe, CantBeWritten, NotInIt };
Failed& lastFailed() {
    static Failed f = Failed::Other;
    return f;
}
bool fail(std::string* error, const std::string& why, Failed kind = Failed::Other) {
    lastFailed() = kind;
    if (error) *error = why;
    return false;
}
// (a size in GB, as the messages give it)
std::string gb(double bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", bytes / 1e9);
    return text;
}

// ---- a test's answers (CRU_SETUP_ANSWERS: no windows), else the system's dialogs, waited for
// (they answer on their own threads)

struct Script {
    bool on = false;
    std::vector<std::string> left;
    std::function<void(const std::string&, double)> progress; // (importCopy's: the bars, as they go)
    std::string told;                                          // (importCopy's: the last thing it would tell)
};
Script& script() {
    static Script s = [] {
        Script x;
        if (const char* a = SDL_getenv("CRU_SETUP_ANSWERS")) {
            x.on = true;
            std::string all = a;
            for (size_t at = 0; at <= all.size();) {
                const size_t e = std::min(all.find(';', at), all.size());
                if (e > at) x.left.push_back(all.substr(at, e - at));
                at = e + 1;
            }
        }
        return x;
    }();
    return s;
}
std::string answer(const std::string& asked) {
    Script& s = script();
    if (s.left.empty()) {
        SDL_Log("setup (scripted): %s - no answer left: Quit", asked.c_str());
        return {};
    }
    std::string a = s.left.front();
    s.left.erase(s.left.begin());
    SDL_Log("setup (scripted): %s -> %s", asked.c_str(), a.c_str());
    return a;
}

struct Answer {
    std::mutex m;
    std::atomic<bool> done{false};
    std::vector<std::string> paths;
};
void SDLCALL answered(void* user, const char* const* list, int) {
    Answer& a = *static_cast<Answer*>(user);
    {
        std::lock_guard<std::mutex> lock(a.m);
        if (list)
            for (int k = 0; list[k]; ++k) a.paths.push_back(list[k]);
    }
    a.done = true;
}
std::vector<std::string> waitFor(Answer& a) {
    while (!a.done) {
        SDL_PumpEvents();
        SDL_Delay(15);
    }
    std::lock_guard<std::mutex> lock(a.m);
    return a.paths;
}
std::vector<std::string> localize(const SetupGame& g, const std::vector<std::string>& picked); // (below)
std::vector<std::string> pickFiles(const SetupGame& g, const SDL_DialogFileFilter* filters, int n, bool many) {
    if (script().on) {
        std::vector<std::string> out;
        const std::string a = answer("files");
        const char between = a.find('\n') != std::string::npos ? '\n' : '|'; // (importCopy's lists: a line each - a folder's name may hold a '|')
        for (size_t at = 0; at < a.size();) {
            const size_t e = std::min(a.find(between, at), a.size());
            if (e > at) out.push_back(a.substr(at, e - at));
            at = e + 1;
        }
        return localize(g, out);
    }
    const SDL_DialogFileFilter any[] = {{tr("Any file"), "*"}};
    if (phone()) { // (Android's picker filters by MIME type, and an .ipa, an .obb, an .apks have none: every file shown)
        filters = any, n = 1;
    }
    Answer a;
    crShowOpenFileDialog(answered, &a, nullptr, filters, n, nullptr, many);
    return localize(g, waitFor(a));
}
std::string pickFolder() {
    if (script().on) return answer("a folder");
    Answer a;
    crShowOpenFolderDialog(answered, &a, nullptr, nullptr, false);
    const std::vector<std::string> p = waitFor(a);
    return p.empty() ? std::string() : p.front();
}

int ask(const SetupGame& g, const std::string& text, const std::vector<std::pair<int, const char*>>& buttons, SDL_MessageBoxFlags flags) {
    if (script().on) {
        std::string shown = text + "\n  [";
        for (const auto& [id, label] : buttons) shown += " " + std::to_string(id) + " " + label + " ";
        SDL_Log("setup asks:\n%s]", shown.c_str());
        const std::string a = answer("the choice");
        return a.empty() ? 0 : std::atoi(a.c_str());
    }
    std::vector<SDL_MessageBoxButtonData> b;
    for (const auto& [id, label] : buttons) b.push_back({0, id, label});
    SDL_MessageBoxData box{};
    box.flags = flags | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    box.title = g.title;
    box.message = text.c_str();
    box.numbuttons = int(b.size());
    box.buttons = b.data();
    int hit = -1;
    if (!SDL_ShowMessageBox(&box, &hit)) return -1;
    return hit;
}
void tell(const SetupGame& g, const std::string& text) {
    if (script().on) return script().told = text, (void)SDL_Log("setup tells: %s", text.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, g.title, text.c_str(), nullptr);
}

// ---- the .ipa (a zip): its central directory, then Payload/<name>.app/'s files

uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t u32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }
uint64_t u64(const uint8_t* p) { return uint64_t(u32(p)) | uint64_t(u32(p + 4)) << 32; }

struct ZipEntry {
    std::string name;
    uint16_t method = 0;
    uint32_t crc = 0; // (its bytes' CRC-32, as the directory records it)
    uint64_t packed = 0, size = 0, local = 0;
};

bool seek(std::FILE* f, uint64_t at) {
#if defined(_WIN32)
    return _fseeki64(f, int64_t(at), SEEK_SET) == 0;
#else
    return fseeko(f, off_t(at), SEEK_SET) == 0;
#endif
}
bool readAt(std::FILE* f, uint64_t at, void* out, size_t n) { return seek(f, at) && std::fread(out, 1, n, f) == n; }

bool zipEntries(std::FILE* f, uint64_t fileSize, std::vector<ZipEntry>& out, std::string* error) {
    if (fileSize < 22) return fail(error, tr("not a zip (no central directory) - an .ipa is one")); // (no room for its end record)
    const uint64_t tail = std::min<uint64_t>(fileSize, 0x10000 + 22);
    std::vector<uint8_t> t(static_cast<size_t>(tail));
    if (!readAt(f, fileSize - tail, t.data(), t.size())) return fail(error, tr("can't be read"), Failed::CantBe);
    size_t eocd = std::string::npos;
    for (size_t k = t.size() - 22 + 1; k-- > 0;)
        if (u32(&t[k]) == 0x06054b50) { eocd = k; break; }
    if (eocd == std::string::npos) return fail(error, tr("not a zip (no central directory) - an .ipa is one"));
    uint64_t count = u16(&t[eocd + 10]), cdSize = u32(&t[eocd + 12]), cdAt = u32(&t[eocd + 16]);
    if (eocd >= 20 && u32(&t[eocd - 20]) == 0x07064b50) { // (zip64: its own end record)
        uint8_t z[56];
        if (readAt(f, u64(&t[eocd - 12]), z, sizeof z) && u32(z) == 0x06064b50) count = u64(z + 32), cdSize = u64(z + 40), cdAt = u64(z + 48);
    }
    if (cdAt > fileSize || cdSize > fileSize - cdAt) return fail(error, tr("its directory is past its end")); // (before it's allocated)
    std::vector<uint8_t> cd(static_cast<size_t>(cdSize));
    if (!readAt(f, cdAt, cd.data(), cd.size())) return fail(error, tr("its directory is past its end"));
    // (every record the end record counts, whole - its name, extra and comment - inside the directory: a cut-short
    // one fails the zip, not a part of its files taken for all of them)
    for (size_t p = 0, k = 0; k < count; ++k) {
        if (p + 46 > cd.size() || u32(&cd[p]) != 0x02014b50) return fail(error, tr("a broken directory entry"));
        ZipEntry e;
        e.method = u16(&cd[p + 10]), e.crc = u32(&cd[p + 16]);
        e.packed = u32(&cd[p + 20]), e.size = u32(&cd[p + 24]), e.local = u32(&cd[p + 42]);
        const size_t nl = u16(&cd[p + 28]), xl = u16(&cd[p + 30]), cl = u16(&cd[p + 32]);
        if (p + 46 + nl + xl + cl > cd.size()) return fail(error, tr("a broken directory entry"));
        e.name.assign(reinterpret_cast<const char*>(&cd[p + 46]), nl);
        for (size_t x = p + 46 + nl; x + 4 <= p + 46 + nl + xl;) { // (zip64's sizes and offset, where the plain ones are full)
            const uint16_t id = u16(&cd[x]), len = u16(&cd[x + 2]);
            if (x + 4 + len > p + 46 + nl + xl) break; // (a field running past the entry's extra)
            if (id == 1) {
                size_t q = x + 4;
                if (e.size == 0xffffffffu && q + 8 <= x + 4 + len) e.size = u64(&cd[q]), q += 8;
                if (e.packed == 0xffffffffu && q + 8 <= x + 4 + len) e.packed = u64(&cd[q]), q += 8;
                if (e.local == 0xffffffffu && q + 8 <= x + 4 + len) e.local = u64(&cd[q]);
            }
            x += 4 + len;
        }
        out.push_back(std::move(e));
        p += 46 + nl + xl + cl;
    }
    return true;
}

// (`wrote`: the bytes written so far, as it goes - a 1 GB OBB's bar moves)
bool unpackEntry(std::FILE* f, const ZipEntry& e, const std::string& path, std::string* error,
                 const std::function<void(uint64_t)>& wrote = {}) {
    uint8_t h[30];
    if (!readAt(f, e.local, h, sizeof h) || u32(h) != 0x04034b50) return fail(error, trf("{0}: no local header", {e.name}));
    const uint64_t data = e.local + 30 + u16(h + 26) + u16(h + 28);
    std::FILE* o = std::fopen(path.c_str(), "wb");
    if (!o) return fail(error, trf("{0}: can't be written", {path}), Failed::CantBeWritten);
    std::vector<uint8_t> in(1 << 16), buf(1 << 16);
    bool ok = seek(f, data), written = true; // (written: false once a write fails - a full disk -, not the entry's fault)
    if (e.method == 0) {
        ok = ok && e.packed == e.size; // (stored: as many bytes as it says it holds)
        for (uint64_t left = e.size; ok && left > 0;) {
            const size_t n = size_t(std::min<uint64_t>(left, in.size()));
            ok = std::fread(in.data(), 1, n, f) == n;
            if (ok && std::fwrite(in.data(), 1, n, o) != n) ok = written = false;
            left -= n;
            if (wrote) wrote(e.size - left);
        }
    } else if (e.method == 8) {
#if defined(CR_HAVE_ZLIB)
        z_stream s{};
        ok = ok && inflateInit2(&s, -MAX_WBITS) == Z_OK;
        int r = Z_OK;
        uint64_t out = 0; // (its own count: zlib's total_out is 32 bits where a long is)
        for (uint64_t left = e.packed; ok && r != Z_STREAM_END;) {
            if (s.avail_in == 0) {
                const size_t n = size_t(std::min<uint64_t>(left, in.size()));
                if (n == 0) break;
                ok = std::fread(in.data(), 1, n, f) == n;
                s.next_in = in.data(), s.avail_in = uInt(n), left -= n;
            }
            s.next_out = buf.data(), s.avail_out = uInt(buf.size());
            r = inflate(&s, Z_NO_FLUSH);
            if (r != Z_OK && r != Z_STREAM_END) ok = false;
            const size_t got = buf.size() - s.avail_out;
            out += got;
            ok = ok && out <= e.size; // (no more than the size it says: a broken or hostile entry doesn't fill the disk)
            if (ok && std::fwrite(buf.data(), 1, got, o) != got) ok = written = false;
            if (wrote) wrote(out);
        }
        ok = ok && r == Z_STREAM_END && out == e.size;
        inflateEnd(&s);
#else
        ok = false;
#endif
    } else {
        ok = false;
    }
    const bool closed = std::fclose(o) == 0; // (its last bytes on the disk)
    if (!written || (ok && !closed)) return fail(error, trf("{0}: can't be written", {path}), Failed::CantBeWritten); // (tried again once there is room)
    return ok || fail(error, trf("{0}: can't be unpacked", {e.name}), Failed::CantBe);
}

// a small window over the unpacking: the .ipa's name, a bar
struct Progress {
    SDL_Window* win = nullptr;
    SDL_Renderer* r = nullptr;
    std::string label;
    Uint64 last = 0;
    Progress(const char* title, const std::string& what) : label(what) {
        if (script().on) { // (a test's: no window)
            SDL_Log("setup: %s", what.c_str());
            if (script().progress) script().progress(label, 0);
            return;
        }
        if (SDL_CreateWindowAndRenderer(title, 520, 120, 0, &win, &r)) show(0, true);
    }
    ~Progress() {
        if (r) SDL_DestroyRenderer(r);
        if (win) SDL_DestroyWindow(win);
    }
    void show(double f, bool now = false) {
        if (!r) { // (importCopy's: told as it goes, twice a second at most)
            const Uint64 t = SDL_GetTicks();
            if (script().on && script().progress && (now || t - last >= 500)) last = t, script().progress(label, std::clamp(f, 0.0, 1.0));
            return;
        }
        const Uint64 t = SDL_GetTicks();
        if (!now && t - last < 50) return;
        last = t;
        SDL_PumpEvents();
        // (520 x 120, centred and scaled up to the window: a phone's is the whole screen)
        int ow = 520, oh = 120;
        SDL_GetCurrentRenderOutputSize(r, &ow, &oh);
        const float k = std::max(1.0f, std::min(float(ow) / 560.0f, float(oh) / 160.0f));
        SDL_SetRenderScale(r, k, k);
        const float x = std::max(0.0f, (float(ow) / k - 520) / 2), y = std::max(0.0f, (float(oh) / k - 120) / 2);
        SDL_SetRenderDrawColor(r, 18, 22, 30, 255);
        SDL_RenderClear(r);
        SDL_SetRenderDrawColor(r, 220, 230, 240, 255);
        SDL_RenderDebugText(r, x + 20, y + 24, label.c_str());
        const SDL_FRect track{x + 20, y + 60, 480, 22}, bar{x + 20, y + 60, float(480 * std::clamp(f, 0.0, 1.0)), 22};
        SDL_SetRenderDrawColor(r, 50, 60, 72, 255);
        SDL_RenderFillRect(r, &track);
        SDL_SetRenderDrawColor(r, 90, 200, 200, 255);
        SDL_RenderFillRect(r, &bar);
        SDL_RenderPresent(r);
    }
};

// a message: shown, or (`quiet`, a test's) logged alone
void note(const SetupGame& g, const std::string& text, bool quiet) {
    SDL_Log("setup: %s", text.c_str());
    if (script().on) tell(g, text);
    else if (!quiet) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, g.title, text.c_str(), nullptr);
}

// ---- a picked file the system hands over as a content:// URI (Android's document picker): copied
// into the game folder's .cr1.picked/ first - the unpacking reads files -, named by what it is, as the
// URI has no name of its own: an .ipa (its app's name), an .apks, an APK (the package's name), a
// .rar / .7z / .zip, an asset pack (.android.mvgl), else the OBB (its name, setup.obbHint)

std::string& staging() { // (runSetup's: <game folder>/.cr1.picked/)
    static std::string s;
    return s;
}
bool staged(const std::string& p) { return !staging().empty() && p.compare(0, staging().size(), staging()) == 0; }

std::string kindName(const SetupGame& g, const std::string& path, int index) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    uint8_t head[8] = {};
    const size_t got = std::fread(head, 1, sizeof head, f);
    std::string name = "picked" + std::to_string(index);
    if (got >= 6 && std::memcmp(head, "Rar!\x1a\x07", 6) == 0) name += ".rar";
    else if (got >= 6 && std::memcmp(head, "7z\xbc\xaf\x27\x1c", 6) == 0) name += ".7z";
    else if (got >= 4 && std::memcmp(head, "MDB1", 4) == 0) // (an archive: CR2's OBB is one; CR3's asset packs, which have no OBB)
        name = endsWith(g.obbHint, ".obb") ? std::string(g.obbHint) : name + ".android.mvgl";
    else if (got >= 4 && std::memcmp(head, "PK\x03\x04", 4) == 0) {
        std::vector<ZipEntry> all;
        std::string why, app;
        zipEntries(f, fileBytes(path), all, &why);
        bool apks = false, apk = false;
        for (const ZipEntry& e : all) {
            if (app.empty() && e.name.compare(0, 8, "Payload/") == 0)
                if (const size_t at = e.name.find('/', 8); at != std::string::npos && endsWith(e.name.substr(0, at), ".app") && safeAppName(e.name.substr(8, at - 8)))
                    app = e.name.substr(8, at - 12);
            if (e.name.find('/') == std::string::npos && endsWith(e.name, ".apk")) apks = true;
            if (e.name == "AndroidManifest.xml") apk = true;
        }
        const std::string pkg = *g.package ? g.package : "game";
        name = !app.empty() ? app + ".ipa" : apks ? pkg + ".apks" : apk ? pkg + ".apk" : name + ".zip";
    } else name = endsWith(g.obbHint, ".obb") ? std::string(g.obbHint) : name + ".bin";
    std::fclose(f);
    return name;
}

// the picks as files: a URI (content://; a test's copy:<path>) copied into staging(), the rest as they are
std::vector<std::string> localize(const SetupGame& g, const std::vector<std::string>& picked) {
    std::vector<std::string> out;
    int index = 0;
    for (const std::string& p : picked) {
        const bool uri = p.compare(0, 10, "content://") == 0, test = script().on && p.compare(0, 5, "copy:") == 0;
        if (!uri && !test) {
            out.push_back(p);
            continue;
        }
        const std::string from = test ? p.substr(5) : p;
        SDL_IOStream* in = SDL_IOFromFile(from.c_str(), "rb");
        if (!in) {
            tell(g, trf("A file picked can't be read ({0}).", {SDL_GetError()}));
            continue;
        }
        const Sint64 size = SDL_GetIOSize(in);
        SDL_CreateDirectory(staging().c_str());
        std::error_code ec;
        const std::filesystem::space_info room = std::filesystem::space(fsPath(staging()), ec);
        if (!ec && size > 0 && room.available < uint64_t(size) * 2 + (64u << 20)) { // (the copy, and what it unpacks to)
            SDL_CloseIO(in);
            tell(g, trf("A file picked ({0} GB) needs about {1} GB free in {2} - the copy and what it unpacks to -, and there is {3} GB.",
                        {gb(double(size)), gb(double(size) * 2), staging(), gb(double(room.available))}));
            continue;
        }
        const std::string part = staging() + "picking" + std::to_string(++index);
        std::FILE* o = std::fopen(part.c_str(), "wb");
        bool ok = o != nullptr;
        {
            Progress bar(g.title, picked.size() > 1 ? trf("Copying the file picked ({0} of {1}) ...", {std::to_string(index), std::to_string(picked.size())})
                                                    : std::string(tr("Copying the file picked ...")));
            std::vector<uint8_t> buf(1 << 20);
            uint64_t done = 0;
            for (size_t n; ok && (n = SDL_ReadIO(in, buf.data(), buf.size())) > 0;) {
                ok = std::fwrite(buf.data(), 1, n, o) == n;
                done += n;
                if (size > 0) bar.show(double(done) / double(size));
            }
            ok = ok && SDL_GetIOStatus(in) != SDL_IO_STATUS_ERROR;
        }
        SDL_CloseIO(in);
        if (o) ok = std::fclose(o) == 0 && ok;
        std::string name = ok ? kindName(g, part, index) : std::string();
        if (!name.empty() && std::find(out.begin(), out.end(), staging() + name) != out.end())
            name = std::to_string(index) + "-" + name; // (two picks of one kind - a base APK and a split's, both the package's name: both kept)
        const std::string to = staging() + name;
        if (!ok || name.empty() || (exists(to) && !SDL_RemovePath(to.c_str())) || !renamePath(part, to)) {
            SDL_RemovePath(part.c_str());
            tell(g, trf("A file picked can't be copied into {0}", {staging()}));
            continue;
        }
        SDL_Log("setup: picked %s - %s", from.c_str(), name.c_str());
        out.push_back(to);
    }
    return out;
}

} // namespace

bool unpackIpa(const std::string& ipa, const std::string& folder, std::string& app, std::string* error,
               const std::function<void(double)>& progress, const std::function<bool(const std::string&)>& accept) {
    std::FILE* f = std::fopen(ipa.c_str(), "rb");
    if (!f) return fail(error, tr("can't be opened"), Failed::CantBe);
    SDL_PathInfo info{};
    SDL_GetPathInfo(ipa.c_str(), &info);
    std::vector<ZipEntry> all;
    if (!zipEntries(f, info.size, all, error)) return std::fclose(f), false;
    // (Payload/<name>.app/...: the first .app's)
    std::string appName;
    for (const ZipEntry& e : all)
        if (e.name.compare(0, 8, "Payload/") == 0)
            if (const size_t s = e.name.find('/', 8); s != std::string::npos && endsWith(e.name.substr(0, s), ".app")) {
                appName = e.name.substr(8, s - 8);
                break;
            }
    if (appName.empty()) return std::fclose(f), fail(error, tr("no Payload/<name>.app in it - not an iOS app"));
    if (!safeAppName(appName)) return std::fclose(f), fail(error, tr("a broken directory entry")); // (before a folder is made or removed by it)
    const std::string prefix = "Payload/" + appName + "/";
    const std::string done = withSlash(folder) + appName + "/", part = partOf(done);
    if (isDir(part)) removeTree(part);
    if (!SDL_CreateDirectory(part.c_str())) return std::fclose(f), fail(error, trf("{0}: can't be written", {folder}), Failed::CantBeWritten);
    uint64_t total = 0, written = 0;
    for (const ZipEntry& e : all)
        if (e.name.compare(0, prefix.size(), prefix) == 0) total += e.size;
    bool ok = true;
    for (const ZipEntry& e : all) {
        if (e.name.compare(0, prefix.size(), prefix) != 0 || e.name.size() == prefix.size()) continue;
        const std::string rel = e.name.substr(prefix.size());
        if (rel.find("..") != std::string::npos || rel[0] == '/' || rel[0] == '\\' || rel.find(':') != std::string::npos) continue; // (nothing outside the folder)
        const std::string path = part + rel;
        if (rel.back() == '/') {
            SDL_CreateDirectory(path.c_str());
            continue;
        }
        SDL_CreateDirectory(parentOf(path).c_str());
        if (!(ok = unpackEntry(f, e, path, error))) break;
        written += e.size;
        if (progress && total) progress(double(written) / double(total));
    }
    std::fclose(f);
    if (!ok) return removeTree(part), false;
    if (accept && !accept(part)) return removeTree(part), fail(error, tr("no Payload/<name>.app in it - not an iOS app"), Failed::NotInIt); // (checked before an earlier unpacking is touched)
    if (!publishDir(part, done)) return removeTree(part), fail(error, trf("{0}: can't be made", {done}), Failed::CantBeWritten); // (an earlier unpacking of the same: replaced. Not put in place: a dropped .ipa tried again)
    app = done;
    return true;
}

namespace {
std::string findVitaGameIn(const std::string& picked, const SetupGame& g, int depth);
}
std::string findVitaGame(const std::string& picked, const SetupGame& g) { return findVitaGameIn(picked, g, 0); }
namespace {
std::string findVitaGameIn(const std::string& picked, const SetupGame& g, int depth) {
    const std::string p = withSlash(picked);
    std::vector<std::string> tries; // (the game's own folders first, the folder chosen last - a reader that looks deep would take any game under it)
    const std::string id = g.vitaId, tri = g.trilogyDir;
    for (const std::string& top : {p, p + "app/", p + "ux0/app/"}) {
        tries.push_back(top + id + "/");
        if (!tri.empty()) tries.push_back(top + "PCSG00457/" + tri + "/");
    }
    if (!tri.empty()) tries.push_back(p + tri + "/"); // (the trilogy's own folder chosen)
    tries.push_back(p);
    for (const std::string& t : tries)
        if (isDir(t) && g.vitaOk(t)) return t;
    // (Vita3K's own folder: its config.yml's pref-path, where its ux0 is)
    size_t size = 0;
    if (char* text = static_cast<char*>(SDL_LoadFile((p + "config.yml").c_str(), &size))) {
        const std::string all(text, size);
        SDL_free(text);
        const size_t at = all.find("pref-path:");
        if (at != std::string::npos) {
            std::string pref = all.substr(at + 10, all.find('\n', at) - at - 10);
            pref.erase(0, pref.find_first_not_of(" \t'\""));
            while (!pref.empty() && (pref.back() == '\r' || pref.back() == ' ' || pref.back() == '\'' || pref.back() == '"')) pref.pop_back();
            if (!pref.empty() && withSlash(pref) != p && depth < 2) return findVitaGameIn(pref, g, depth + 1); // (as findVitaInstall: two at most - configs naming each other end)
        }
    }
    return {};
}
} // namespace

bool setupScripted() { return script().on; }

namespace {

// ---- the Vita release: as Vita3K installs it (ux0/app/<id>/, the Prequel Trilogy's add-ons in
// ux0/addcont/PCSG00457/), or a NoNpDrm dump of it - its files in the Vita's PFS, encrypted, their
// key in sce_sys/package/work.bin (+0x50: the klicensee) - decrypted as Vita3K's install does
// (assets/vita_pfs), or such a dump packed in an archive (libarchive)


// the fan translation's own folder - rePatch's <id>/ - wherever it is in what was chosen (a download's
// folder: its .rar beside an extracted/rePatch/<id>/), not the folders around it nor the archive
std::string patchFolder(const std::string& from, const std::string& id) {
    std::error_code ec;
    std::string best;
    int bestDepth = 99;
    std::filesystem::recursive_directory_iterator it(fsPath(from), std::filesystem::directory_options::skip_permission_denied, ec), end;
    for (; it != end && !ec; it.increment(ec)) {
        if (it.depth() >= 6) it.disable_recursion_pending();
        if (it.depth() < bestDepth && it->is_directory(ec) && it->path().filename() == fsPath(id)) {
            const auto u = it->path().u8string(); // (UTF-8: std::string, or C++20's std::u8string)
            best = withSlash(std::string(u.begin(), u.end())), bestDepth = it.depth();
        }
    }
    return best.empty() ? from : best;
}
bool encryptedVita(const std::string& dir) { return exists(withSlash(dir) + "sce_sys/package/work.bin") && isDir(withSlash(dir) + "sce_pfs"); }

bool decryptVita(const std::string& from, const std::string& to, std::string* error, const std::function<void(double)>& progress) {
#ifdef CR_HAVE_VITA_DECRYPT
    uint8_t key[16];
    SDL_IOStream* w = SDL_IOFromFile((withSlash(from) + "sce_sys/package/work.bin").c_str(), "rb");
    const bool read = w && SDL_SeekIO(w, 0x50, SDL_IO_SEEK_SET) == 0x50 && SDL_ReadIO(w, key, 16) == 16;
    if (w) SDL_CloseIO(w);
    if (!read) return fail(error, tr("no work.bin (its licence) to decrypt it with"));
    vitapfs::Image image;
    vitapfs::Failure f = image.mount(fsPath(from), key);
    if (f == vitapfs::Failure::None)
        f = image.decryptAll(fsPath(to), [&](uint64_t done, uint64_t total, const std::string&) {
            if (progress && total) progress(double(done) / double(total));
        });
    if (f == vitapfs::Failure::None) return true;
    SDL_Log("setup: %s: %s - %s", from.c_str(), vitapfs::failureName(f), image.detail().c_str());
    // (a damaged file, or one that can't be read or written: the files; else the image itself - a wrong key, a part of it missing)
    if (f == vitapfs::Failure::WriteError) return fail(error, trf("{0}: can't be written", {to}), Failed::CantBeWritten); // (the next folder tried)
    if (f == vitapfs::Failure::Damaged || f == vitapfs::Failure::IoError) return fail(error, tr("its files don't decrypt (a part of the dump missing or damaged?)"));
    return fail(error, tr("its files can't be read with its own work.bin - not a whole NoNpDrm dump"));
#else
    (void)from, (void)to, (void)progress;
    return fail(error, tr("this build can't decrypt the Vita's files - install the dump in Vita3K, then choose Vita3K's folder"));
#endif
}

#ifdef CR_HAVE_LIBARCHIVE
constexpr bool kArchives = true;
#else
constexpr bool kArchives = false;
#endif

// an archive's entries `want` takes (its paths with '/'), unpacked into `to`; `progress` by the bytes read
bool unpackArchive(const std::string& path, const std::string& to, const std::function<bool(const std::string&)>& want, std::string* error,
                   const std::function<void(double)>& progress) {
#ifdef CR_HAVE_LIBARCHIVE
    archive* a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);
    if (archive_read_open_filename(a, path.c_str(), 1 << 20) != ARCHIVE_OK) {
        const bool cant = !archive_error_string(a);
        const std::string why = !cant ? archive_error_string(a) : tr("can't be opened");
        archive_read_free(a);
        return fail(error, why, cant ? Failed::CantBe : Failed::Other);
    }
    const uint64_t total = fileBytes(path);
    archive_entry* e = nullptr;
    bool ok = true;
    std::vector<char> buf(1 << 20);
    int r;
    std::string lastName; // (the entry before one it can't read: the message)
    while (ok && (r = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
        const char* n = archive_entry_pathname_utf8(e);
        if (!n) n = archive_entry_pathname(e);
        std::string name = n ? n : "";
        lastName = name;
        std::replace(name.begin(), name.end(), '\\', '/');
        const bool unsafe = name.empty() || name[0] == '/' || name.find(':') != std::string::npos || ("/" + name + "/").find("/../") != std::string::npos;
        if (unsafe || !want(name)) {
            archive_read_data_skip(a);
            continue;
        }
        const std::string out = withSlash(to) + name;
        if (archive_entry_filetype(e) == AE_IFDIR) {
            SDL_CreateDirectory(out.c_str());
            continue;
        }
        if (archive_entry_filetype(e) != AE_IFREG) {
            archive_read_data_skip(a);
            continue;
        }
        SDL_CreateDirectory(parentOf(out).c_str());
        SDL_IOStream* f = SDL_IOFromFile(out.c_str(), "wb");
        if (!f) {
            ok = false, fail(error, trf("{0}: can't be written", {out}), Failed::CantBeWritten);
            break;
        }
        for (la_ssize_t got; (got = archive_read_data(a, buf.data(), buf.size())) != 0;) {
            if (got < 0 || SDL_WriteIO(f, buf.data(), size_t(got)) != size_t(got)) {
                if (got >= 0) ok = false, fail(error, trf("{0}: can't be written", {out}), Failed::CantBeWritten);
                else if (archive_error_string(a)) ok = false, fail(error, trf("{0}: {1}", {name, archive_error_string(a)}));
                else ok = false, fail(error, trf("{0}: {1}", {name, tr("can't be read")}), Failed::CantBe);
                break;
            }
            if (progress && total) progress(double(archive_filter_bytes(a, -1)) / double(total));
        }
        if (!SDL_CloseIO(f) && ok) ok = false, fail(error, trf("{0}: can't be written", {out}), Failed::CantBeWritten); // (its last bytes not on the disk: tried again once there is room)
    }
    if (ok && r != ARCHIVE_EOF)
        ok = false, fail(error, archive_error_string(a) ? std::string(archive_error_string(a))
                                : lastName.empty()      ? std::string(tr("an entry it can't read (after the start)"))
                                                        : trf("an entry it can't read (after {0})", {lastName}));
    archive_read_free(a);
    return ok;
#else
    (void)path, (void)to, (void)want, (void)progress;
    return fail(error, tr("this build can't open archives - unpack it first, then choose its folder"));
#endif
}

// a fan translation's archive (the .rar / .zip it comes in) unpacked, its <id>/ kept as `t`<id>/ (`t`:
// the game folder's translation/): that folder; "" not (`error` why)
// a fan translation's own folder in translation/: its language's (en/, es/ - the English one and the
// Spanish one both kept), else the Vita id's
std::string patchDir(const SetupGame& g, const std::string& patch) {
    const std::string n = g.patchName ? g.patchName(patch) : std::string();
    return n.empty() ? std::string(g.vitaId) : n;
}

std::string unpackPatch(const SetupGame& g, const std::string& archive, const std::string& t, std::string* error,
                        const std::function<void(double)>& progress) {
    const std::string u = t + ownName("unpack") + "/";
    if ((!isDir(t) && !SDL_CreateDirectory(t.c_str())) || (isDir(u) && (removeTree(u), false)) || !SDL_CreateDirectory(u.c_str()))
        return fail(error, trf("{0}: can't be written", {t}), Failed::CantBeWritten), std::string();
    if (!unpackArchive(archive, u, [](const std::string&) { return true; }, error, progress)) return removeTree(u), std::string();
    const std::string own = patchFolder(u, g.vitaId);
    if (!g.patchOk(own)) return removeTree(u), fail(error, trf("no fan translation in it (its rePatch/{0}/)", {g.vitaId})), std::string();
    const std::string named = patchDir(g, own), done = t + named + "/", older = t + g.vitaId + "/";
    const bool moved = publishDir(own, done); // (the one there before kept until this one is in place)
    if (isDir(u)) removeTree(u);
    if (!moved) return fail(error, trf("{0}: can't be made", {done}), Failed::CantBeWritten), std::string(); // (a dropped archive tried again)
    if (named != g.vitaId && isDir(older) && patchDir(g, older) == named) removeTree(older); // (an earlier version's translation/<id>/ of this one's language)
    return done;
}

// a folder's entries moved into another, their folders merged (an add-on's into its game's)
bool mergeInto(const std::string& from, const std::string& to) {
    struct Ctx {
        std::string to;
        bool ok = true;
    } ctx{withSlash(to)};
    const bool listed = SDL_EnumerateDirectory( // (a folder that can't be listed: failed, not merged as an empty one)
        from.c_str(),
        [](void* user, const char* parent, const char* name) -> SDL_EnumerationResult {
            Ctx& c = *static_cast<Ctx*>(user);
            const std::string p = std::string(parent) + name, t = c.to + name;
            if (isDir(p) && isDir(t)) c.ok = mergeInto(withSlash(p), t);
            else {
                if (exists(t)) SDL_RemovePath(t.c_str());
                c.ok = renamePath(p, t);
            }
            return c.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
        },
        &ctx);
    return listed && ctx.ok;
}

// ---- a Vita program (a SELF) decrypted to its ELF, as Vita3K does when it loads one (its
// packages/sce_utils.cpp, GPL-2.0): the segments' keys in its metadata - for an app, under the
// NPDRM key and its klicensee, then the metadata key (Vita3K's retail app keys, by the SELF's key
// revision and system version) -, each segment AES-128-CTR, some deflated

struct SelfKey {
    int revision;
    const char* key; // (AES-256)
    const char* iv;
    uint64_t minVersion, maxVersion;
};
const SelfKey kAppMetadataKeys[] = {
    {0, "AAA508FA5E85EAEE597ED2B27804D22287CFADF1DF32EDC7A7C58E8C9AA8BB36", "CD1BD3A59200CC67A3B804808DC2AE73", 0x00000000000, 0x16920000000},
    {0, "5661E5FB20CFD1D1DFF50C1E59A6EA977D0AA5C5770F53B9CDD4E9451FFF55CB", "23D02FF79BF430E2D123869BF0CACAA0", 0x18000000000, ~uint64_t(0)},
    {1, "4181B2DF5F5D94D3C80B7D86EACF1928533A49BA58EDE2B43CDEE7E572568BD4", "B1678C0543B6C1997B63A6F4F3C8FD33", 0, ~uint64_t(0)},
    {2, "5282582F17F068F89A260AAFB71C58928F45A8D08C681376B07FF9EAB1114226", "29672DF43E426F41AF46D42E8437D449", 0, ~uint64_t(0)},
    {3, "270CBA370061B87077672ADB5142D18844AAED352A9CCEE63602B0D740594334", "1CF2454FBF47D76221B91AFC3B608C28", 0, ~uint64_t(0)},
    {4, "A782BC5A9EDDFC49A513FF3E592C4677A8C8920F23C9F11F2558FB9D99A43868", "559B5E658559EB65EBF892C274E098A9", 0, ~uint64_t(0)},
    {5, "12D64D0172495226010A687DE245A73DE028B3561E25E69BABC325636F3CAE0A", "F149EED1757E5A915B24309795BFC380", 0, ~uint64_t(0)},
};
const char* const kNpdrmKeys[2] = {"C10368BF3D2943BC6E5BD05E46A9A7B6", "16419DD3BFBE8BDC596929B72CE237CD"}; // (key revision < 2, 2 on)

std::vector<uint8_t> hexBytes(const char* hex) {
    std::vector<uint8_t> out;
    for (size_t k = 0; hex[k] && hex[k + 1]; k += 2) out.push_back(uint8_t(std::stoi(std::string(hex + k, 2), nullptr, 16)));
    return out;
}
// (`n` bytes at `at` inside `f` - compared with what is left, so an offset near 2^64 from the file can't wrap past the check)
bool fits(const std::vector<uint8_t>& f, uint64_t at, uint64_t n) { return at <= f.size() && n <= f.size() - at; }
uint32_t le32At(const std::vector<uint8_t>& f, uint64_t at) { return fits(f, at, 4) ? u32(&f[size_t(at)]) : 0; }
uint64_t le64At(const std::vector<uint8_t>& f, uint64_t at) { return fits(f, at, 8) ? u64(&f[size_t(at)]) : 0; }

// whether a program's segments are encrypted (its first's "plaintext" no)
bool selfEncrypted(const std::vector<uint8_t>& f) {
    if (f.size() < 0x80 || std::memcmp(f.data(), "SCE\0", 4) != 0) return false;
    return le32At(f, le64At(f, 32 + 56) + 24) == 1;
}

bool decryptSelf(const std::vector<uint8_t>& f, const uint8_t* klic, std::vector<uint8_t>& elf, std::string* error) {
#ifdef CR_HAVE_VITA_DECRYPT
    if (f.size() < 0x80 || std::memcmp(f.data(), "SCE\0", 4) != 0 || (f[10] | f[11] << 8) != 1) return fail(error, tr("not a SELF"));
    const int keyRevision = f[9];
    const uint64_t metadataAt = le32At(f, 12), headerLength = le64At(f, 16);
    const uint64_t appInfo = le64At(f, 32 + 24), elfAt = le64At(f, 32 + 32), phdrAt = le64At(f, 32 + 40), segAt = le64At(f, 32 + 56);
    const uint32_t selfType = le32At(f, appInfo + 12);
    const uint64_t sysVersion = le64At(f, appInfo + 16);
    if (headerLength > f.size() || metadataAt + 48 + 64 > headerLength || !fits(f, elfAt, 52)) return fail(error, tr("a broken SELF"));
    const int phnum = f[size_t(elfAt) + 44] | f[size_t(elfAt) + 45] << 8;
    if (!fits(f, phdrAt, uint64_t(phnum) * 32)) return fail(error, tr("a broken SELF")); // (its program headers, copied whole below)
    struct Segment {
        uint64_t offset, size;
        bool compressed, encrypted;
        uint32_t fileOffset, fileSize;
    };
    std::vector<Segment> segs;
    bool any = false;
    for (int i = 0; i < phnum; ++i) {
        const uint64_t s = segAt + uint64_t(i) * 32, p = phdrAt + uint64_t(i) * 32;
        segs.push_back({le64At(f, s), le64At(f, s + 8), le32At(f, s + 16) == 2, le32At(f, s + 24) == 1, le32At(f, p + 4), le32At(f, p + 16)});
        any = any || segs.back().encrypted;
        if (!fits(f, segs.back().offset, segs.back().size)) return fail(error, tr("a broken SELF (a segment past its end)"));
    }
    struct Keyed {
        int idx;
        std::vector<uint8_t> key, iv;
    };
    std::vector<Keyed> keyed; // (the encrypted segments, in the metadata's order)
    if (any) {
        const SelfKey* mk = nullptr;
        for (const SelfKey& k : kAppMetadataKeys)
            if (k.revision == keyRevision && sysVersion >= k.minVersion && sysVersion <= k.maxVersion) mk = &k;
        if (selfType != 8 || !mk) return fail(error, tr("a SELF of a kind (or key revision) the port has no key for"));
        std::vector<uint8_t> dat(f.begin() + long(metadataAt + 48), f.begin() + long(headerLength));
        uint8_t in[64], info[64], zero[16] = {}, iv[16] = {};
        std::memcpy(in, dat.data(), 64);
        { // (an app's: the metadata's first block under the klicensee, itself under the NPDRM key)
            const std::vector<uint8_t> np = hexBytes(kNpdrmKeys[keyRevision >= 2 ? 1 : 0]);
            uint8_t klicKey[16];
            std::memcpy(iv, zero, 16);
            crypto::aesCbcDecrypt(klic, klicKey, 16, np.data(), 128, iv);
            std::memcpy(iv, zero, 16);
            crypto::aesCbcDecrypt(dat.data(), in, 64, klicKey, 128, iv);
        }
        const std::vector<uint8_t> key = hexBytes(mk->key), kiv = hexBytes(mk->iv);
        std::memcpy(iv, kiv.data(), 16);
        crypto::aesCbcDecrypt(in, info, 64, key.data(), 256, iv);
        for (int k = 16; k < 32; ++k)
            if (info[k] || info[k + 32]) return fail(error, tr("its key doesn't open it (its licence isn't its own?)"));
        std::vector<uint8_t> meta((dat.size() - 64) / 16 * 16);
        std::memcpy(iv, info + 32, 16);
        crypto::aesCbcDecrypt(dat.data() + 64, meta.data(), int(meta.size()), info, 128, iv);
        if (meta.size() < 32) return fail(error, tr("a broken SELF (no metadata)"));
        const uint32_t sections = le32At(meta, 12), keys = le32At(meta, 16);
        const uint64_t vault = 32 + uint64_t(sections) * 48;
        if (vault + uint64_t(keys) * 16 > meta.size()) return fail(error, tr("a broken SELF (its metadata)"));
        for (uint32_t k = 0; k < sections; ++k) {
            const uint64_t m = 32 + uint64_t(k) * 48;
            const int segIdx = int(le32At(meta, m + 20)), keyIdx = int(le32At(meta, m + 36)), ivIdx = int(le32At(meta, m + 40));
            if (le32At(meta, m + 32) != 3) continue; // (AES-128-CTR)
            if (keyIdx < 0 || ivIdx < 0 || uint32_t(keyIdx) >= keys || uint32_t(ivIdx) >= keys || segIdx < 0 || segIdx >= phnum)
                return fail(error, tr("a broken SELF (its keys)"));
            keyed.push_back({segIdx, std::vector<uint8_t>(meta.begin() + long(vault + 16 * uint64_t(keyIdx)), meta.begin() + long(vault + 16 * uint64_t(keyIdx) + 16)),
                             std::vector<uint8_t>(meta.begin() + long(vault + 16 * uint64_t(ivIdx)), meta.begin() + long(vault + 16 * uint64_t(ivIdx) + 16))});
        }
    }
    // the ELF: its header and program headers, each segment at its p_offset
    elf.assign(f.begin() + long(elfAt), f.begin() + long(elfAt + 52));
    for (int i = 0; i < phnum; ++i) elf.insert(elf.end(), f.begin() + long(phdrAt + uint64_t(i) * 32), f.begin() + long(phdrAt + uint64_t(i) * 32 + 32));
    for (int i = 0; i < phnum; ++i) {
        const int idx = keyed.empty() ? i : i < int(keyed.size()) ? keyed[size_t(i)].idx : -1;
        if (idx < 0) break;
        const Segment& s = segs[size_t(idx)];
        if (s.fileSize == 0) continue;
        if (s.fileOffset > elf.size()) elf.resize(s.fileOffset);
        std::vector<uint8_t> data(f.begin() + long(s.offset), f.begin() + long(s.offset + s.size));
        if (s.encrypted) {
            if (keyed.empty()) return fail(error, tr("a broken SELF (an encrypted segment without its key)"));
            std::vector<uint8_t> iv = keyed[size_t(i)].iv;
            std::vector<uint8_t> plain(data.size());
            crypto::aesCtr(data.data(), plain.data(), data.size(), keyed[size_t(i)].key.data(), 128, iv.data());
            data.swap(plain);
        }
        if (s.compressed) {
#if defined(CR_HAVE_ZLIB)
            std::vector<uint8_t> out(size_t(s.fileSize));
            uLongf n = uLongf(out.size());
            if (uncompress(out.data(), &n, data.data(), uLong(data.size())) != Z_OK) return fail(error, tr("a segment doesn't inflate"));
            out.resize(n);
            data.swap(out);
#else
            return fail(error, tr("built without zlib"));
#endif
        }
        if (elf.size() > s.fileOffset) elf.resize(s.fileOffset); // (at its offset, over what came before)
        elf.insert(elf.end(), data.begin(), data.end());
    }
    return true;
#else
    (void)f, (void)klic, (void)elf;
    return fail(error, tr("this build can't decrypt the Vita's programs"));
#endif
}

// a licence's klicensee: the dump's sce_sys/package/work.bin, else Vita3K's ux0/license/<id>/*.rif (+0x50)
bool klicenseeOf(const std::string& root, const std::string& id, uint8_t* key) {
    std::vector<std::string> tries = {withSlash(root) + "sce_sys/package/work.bin"};
    const std::string lic = parentOf(parentOf(withSlash(root))) + "license/" + id + "/";
    int count = 0;
    char** names = SDL_GlobDirectory(lic.c_str(), "*.rif", SDL_GLOB_CASEINSENSITIVE, &count);
    for (int k = 0; names && k < count; ++k) tries.push_back(lic + names[k]);
    SDL_free(names);
    for (const std::string& t : tries) {
        SDL_IOStream* w = SDL_IOFromFile(t.c_str(), "rb");
        const bool got = w && SDL_SeekIO(w, 0x50, SDL_IO_SEEK_SET) == 0x50 && SDL_ReadIO(w, key, 16) == 16;
        if (w) SDL_CloseIO(w);
        if (got) return true;
    }
    return false;
}

// The game as installed: <id>/ - or the Prequel Trilogy's PCSG00457/ with this game's folder in it
// (CR1-U, CRO-U and CR2-U's games' data in its add-ons, ux0/addcont/PCSG00457/<addon>/) -, found
// from Vita3K's folder (its own, or the pref path its config.yml names), ux0, ux0/app, a dump's
// folder (its app/; an archive's "<title> (JPN)/app/<id>/" a folder or two down), the install
// or the game's folder itself
struct VitaInstall {
    std::string root;  // <id>/ or PCSG00457/
    bool trilogy = false;
    std::string addon; // (the trilogy's: its add-on's folder, "" none)
};
std::string addonOf(const SetupGame& g, const std::string& root) {
    if (!*g.trilogyAddon) return {};
    const std::string a = parentOf(parentOf(root)) + "addcont/PCSG00457/" + g.trilogyAddon + "/";
    return isDir(a) ? a : std::string();
}
bool findVitaInstall(const std::string& picked, const SetupGame& g, VitaInstall& out, int depth = 0) {
    const std::string p = withSlash(picked), id = g.vitaId, tri = g.trilogyDir;
    std::vector<std::string> tops = {p, p + "app/", p + "ux0/app/", parentOf(p), parentOf(parentOf(p))};
    if (depth == 0) // (a dump's own folder or an archive's: the app/ a folder or two down)
        for (const std::string& top : {p, p + "app/"}) {
            int count = 0;
            char** names = SDL_GlobDirectory(top.c_str(), "*", 0, &count);
            for (int k = 0; names && k < count; ++k)
                if (isDir(top + names[k])) tops.push_back(withSlash(top + names[k])), tops.push_back(withSlash(top + names[k]) + "app/");
            SDL_free(names);
        }
    auto usable = [&](const std::string& root, bool trilogy) {
        if (!isDir(root)) return false;
        if (!trilogy) return encryptedVita(root) || g.vitaOk(root);
        return isDir(root + tri) && (encryptedVita(root) || g.vitaOk(root + tri + "/") || !addonOf(g, root).empty());
    };
    std::string lacking; // (the trilogy without this game's add-on: said so)
    for (const std::string& top : tops) {
        if (top.empty()) continue;
        for (const std::string& root : {top + id + "/", baseName(top) == id ? top : std::string()})
            if (!root.empty() && usable(root, false)) return out = {root, false, {}}, true;
        if (tri.empty()) continue;
        for (const std::string& root : {top + "PCSG00457/", baseName(top) == "PCSG00457" ? top : std::string()}) {
            if (!root.empty() && usable(root, true)) return out = {root, true, addonOf(g, root)}, true;
            if (!root.empty() && isDir(root + tri) && lacking.empty()) lacking = root;
        }
    }
    if (!lacking.empty()) out = {lacking, true, {}};
    // (Vita3K's own folder: its config.yml's pref-path, where its ux0 is)
    size_t size = 0;
    if (char* text = static_cast<char*>(SDL_LoadFile((p + "config.yml").c_str(), &size))) {
        const std::string all(text, size);
        SDL_free(text);
        const size_t at = all.find("pref-path:");
        if (at != std::string::npos && depth < 2) {
            std::string pref = all.substr(at + 10, all.find('\n', at) - at - 10);
            pref.erase(0, pref.find_first_not_of(" \t'\""));
            while (!pref.empty() && (pref.back() == '\r' || pref.back() == ' ' || pref.back() == '\'' || pref.back() == '"')) pref.pop_back();
            if (pref.rfind("./", 0) == 0 || pref.rfind(".\\", 0) == 0 || pref == ".") pref = p + pref.substr(std::min<size_t>(pref.size(), 2)); // (relative: Vita3K's folder's)
            if (!pref.empty() && withSlash(pref) != p) return findVitaInstall(pref, g, out, depth + 1);
        }
    }
    return false;
}

// ---- the Prequel Trilogy's vita/PCSG00457/, shared: CR1-U, CRO-U, CR2-U and CR3-U set theirs up in the same one when
// their game folders are one (an AppImage's folder, /Applications), each game's folder and program side by side in it.
// What the four ports leave on disk is the same (CRO-U c2ec6c4, e7951c1, e8302cb; CR3-U 5239fed, c86ac8b, 3c9d92f):
// a setup carries the other games' entries into its staged PCSG00457.part/ before it publishes, having listed them in
// vita/PCSG00457.carried first; a run cut short - any port's - is put right by putting back what that list names, and
// the copy there set aside as PCSG00457.old (oldOf) is put back where none is in its place

// (the Prequel Trilogy's games: their folders and programs side by side in its PCSG00457/ - CR1 itself too)
const char* const kGames[] = {"CR1", "CRO", "CR2", "CR3"};
// a trilogy game's own entries in PCSG00457/: its folder, its program, the program decrypted beside it
std::vector<std::string> trilogyEntries(const std::string& game) { return {game, game + ".self", game + ".elf"}; }
std::vector<std::string> otherTrilogyEntries(const std::string& tri) { // (the other games' - "": every game's)
    std::vector<std::string> out;
    for (const char* other : kGames)
        if (tri != other)
            for (const std::string& e : trilogyEntries(other)) out.push_back(e);
    return out;
}
std::string noSlash(std::string p) { // (a link's own path: "link/" would be its target)
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return p;
}
bool present(const std::string& p) { // (there - a link too, never followed)
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::symlink_status(fsPath(noSlash(p)), ec));
}
bool realDir(const std::string& p) { // (a folder, not a link to one)
    std::error_code ec;
    return std::filesystem::is_directory(std::filesystem::symlink_status(fsPath(noSlash(p)), ec));
}
// the trilogy's folder (`done`) as a run cut short between publishDir's two renames set it aside: PCSG00457.old (the
// four ports' name, this one's too now: oldOf), else an earlier CR1-U's PCSG00457.cr-setup.old - "" none. Those two
// names alone
std::string trilogyAside(const std::string& done) {
    for (const std::string& aside : {oldOf(noSlash(done)), noSlash(done) + kLegacyOld})
        if (isDir(aside)) return aside + "/";
    return {};
}

// The carry's list, beside the trilogy's folder (never in the staged copy: a publish would take it along): the
// entries about to be moved into it, one a line, written before the first - the four ports write and read it alike
std::string carriedList(const std::string& done) { return noSlash(done) + ".carried"; }
// (false: a list there that can't be opened or read to its end - what it names unknown, so nothing it may name is
// dropped. No list: true, none - nothing was carried)
bool readCarried(const std::string& done, std::vector<std::string>& out) {
    out.clear();
    const std::string list = carriedList(done);
    if (!present(list)) return true;
    std::error_code ec; // (only a plain file is a list: a folder in its place reads as empty on macOS's libc++, not as an error)
    if (!std::filesystem::is_regular_file(fsPath(list), ec)) return false;
    std::ifstream f(fsPath(list), std::ios::binary);
    if (!f.is_open()) return false;
    const std::vector<std::string> all = otherTrilogyEntries("");
    for (std::string line; std::getline(f, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (std::find(all.begin(), all.end(), line) != all.end()) out.push_back(line); // (only a trilogy entry's name)
    }
    return f.eof() && !f.bad(); // (stopped by a read error - a folder in its place too -, not at its end: not all read)
}
bool writeCarried(const std::string& done, const std::vector<std::string>& entries) {
    std::string text;
    for (const std::string& e : entries) text += e + "\n";
    return crstorage::replaceFile(carriedList(done), text);
}

// The other games' entries a trilogy setup carried into its staged copy (`part`) put back: into `done` - the copy set
// aside (trilogyAside) where publishDir couldn't put that back -, made anew where neither is there. False: one couldn't
// go back (`part` is then kept, not removed: nothing lost). `anyPort`: a staged copy a cut-short run left - this port's
// or another's, whose carried games may include CR1: only what its list names, and only where that place is empty (a
// carried one was moved out of it; one whose place is taken is that run's new copy, dropped with `part`). No list:
// nothing was carried - its staged copy, partial perhaps, is never put in place. A list there that can't be read: false
// (`part` and the list both kept - what it named may be the only copy of another port's game)
bool putCarriedBack(const std::string& part, const std::string& done, const std::string& tri, bool anyPort = false) {
    std::string to = done;
    if (!realDir(done))
        if (const std::string aside = trilogyAside(done); !aside.empty() && realDir(aside)) to = aside;
    std::vector<std::string> named = otherTrilogyEntries(tri), left;
    if (anyPort && !readCarried(done, named)) { // (its list unreadable: `part` and the list kept, for a start that can read it)
        SDL_Log("setup: %s can't be read - %s kept, nothing in it dropped", carriedList(done).c_str(), part.c_str());
        return false;
    }
    for (const std::string& e : named)
        if (present(part + e) && !(anyPort && realDir(to) && present(to + e))) left.push_back(e);
    if (left.empty()) return SDL_RemovePath(carriedList(done).c_str()), true;
    if (!realDir(to) && (present(done) || !SDL_CreateDirectory(done.c_str()))) to.clear();
    bool all = !to.empty();
    for (const std::string& e : left)
        all = all && !present(to + e) && renamePath(part + e, to + e);
    if (!all) SDL_Log("setup: the other games' parts carried into %s couldn't all go back to %s - kept there", part.c_str(), done.c_str());
    else SDL_RemovePath(carriedList(done).c_str());
    return all;
}
// The same for a game folder's vita/ (`v`), as a recovery finds it: false - not all back, PCSG00457.part to be kept.
// No staged copy: a list left beside the folder is stale (nothing can be carried but into one) - gone
bool uncarryTrilogy(const std::string& v) {
    const std::string part = v + "PCSG00457.part/", done = v + "PCSG00457/";
    if (!realDir(part)) return SDL_RemovePath(carriedList(done).c_str()), true;
    return putCarriedBack(part, done, "", true);
}

// The trilogy's shared folder's lock (FileLock): vita/PCSG00457.lock - the four ports' one name for it, a setup file
// beside the folder, not part of any copy. A setup's or recovery's in the trilogy's folder, held through the whole carry
// and publish: another port's run there now - its .part, list and set-aside copy no leftovers - is waited for
const char* const kTrilogyLock = "PCSG00457.lock";
// what a trilogy setup says when another port's holds it (the four ports' words): tried again later, as one that
// couldn't be written - nothing in the dump wrong
const char* trilogyBusy() { return tr("Another Chaos Rings port is setting up the Vita trilogy in this folder. Let it finish, then try again."); }

// The Vita release found (`in`) installed into <r>vita/<id>/ - the trilogy's PCSG00457/: a dump's
// decrypted, else copied (the trilogy's own files and this game's folder, not the other games'), the
// trilogy's add-on (this game's data) merged into this game's folder, its program decrypted beside it
// (vitaProgram). 1 done (`dest` this game's folder), 0 can't be written there, -1 not usable (`why`
// says, else `notGame`: not the game as the port reads it)
int installVita(const SetupGame& g, const VitaInstall& in, const std::string& r, std::string& dest, std::string& why, bool& notGame) {
    const std::string tri = g.trilogyDir, name = in.trilogy ? "PCSG00457" : g.vitaId;
    const std::string v = r + "vita/", done = v + name + "/", part = partOf(done); // (PCSG00457.part/; else <id>.cr1.part/)
    why.clear(), notGame = false; // (this folder's try: not what an earlier folder's said)
    if (!isDir(v) && !SDL_CreateDirectory(v.c_str())) return 0;
    // (the trilogy's folder is shared: another port's setup or recovery in it now - its .part no leftover - waited for;
    // -1, not 0: not the profile folder's instead, the setup tried again as one that couldn't be written)
    std::unique_ptr<FileLock> shared;
    if (in.trilogy) {
        shared = std::make_unique<FileLock>(v + kTrilogyLock);
        if (!shared->held) return shared->busy ? (why = trilogyBusy(), -1) : 0; // (no lock file made: can't be written there)
    }
    if (isDir(part)) { // (one a run cut short left - any port's: the other games' parts carried into it back first)
        if (in.trilogy && realDir(part) && !putCarriedBack(part, done, tri, true)) return 0;
        removeTree(part);
    }
    // (the trilogy's copy set aside by a run cut short - any port's -, none in its place: back first, as publishDir would
    // put it - before the carry below, so the other games' parts in it go along rather than with the set-aside copy)
    if (in.trilogy && !present(done))
        if (const std::string aside = trilogyAside(done); !aside.empty() && !renamePath(noSlash(aside), noSlash(done))) return 0;
    { // (room for it: the decrypted copy - the add-on's too - beside what it is decrypted from)
        const uint64_t need = treeBytes(in.root) + (in.addon.empty() ? 0 : treeBytes(in.addon));
        std::error_code ec;
        const std::filesystem::space_info room = std::filesystem::space(fsPath(v), ec);
        if (!ec && room.available < need + (64u << 20)) {
            why = trf("it needs about {0} GB free in {1}, and there is {2} GB", {gb(double(need)), v, gb(double(room.available))});
            return notGame = true, 0; // (0: the profile folder - another drive, maybe - tried next; told this where none has the room)
        }
    }
    bool good;
    if (encryptedVita(in.root)) {
        {
            Progress bar(g.title, tr("Decrypting the Vita release ..."));
            good = decryptVita(in.root, part, &why, [&](double x) { bar.show(x); });
        }
        if (!good) return removeTree(part), lastFailed() == Failed::CantBeWritten ? 0 : (notGame = true, -1);
        if (in.trilogy) // (the dump's other games: never in this game's staged copy - the ones set up there are carried)
            for (const std::string& e : otherTrilogyEntries(tri)) removeTree(part + e);
    } else {
        Progress bar(g.title, tr("Copying the Vita release ..."));
        Copier copy{[&](double x) { bar.show(x); }, treeBytes(in.root)}; // (the trilogy's other games left: the bar ends short)
        good = SDL_CreateDirectory(part.c_str());
        struct Ctx {
            Copier* c;
            std::string part, only;
            bool ok = true;
        } ctx{&copy, part, in.trilogy ? tri : std::string()};
        if (good)
            good = SDL_EnumerateDirectory( // (a folder that can't be listed: failed, not copied as an empty one)
                in.root.c_str(),
                [](void* user, const char* parent, const char* n) -> SDL_EnumerationResult {
                    Ctx& x = *static_cast<Ctx*>(user);
                    const std::string p = std::string(parent) + n, s = n;
                    if (!x.only.empty())
                        for (const std::string& e : otherTrilogyEntries(x.only))
                            if (s == e) return SDL_ENUM_CONTINUE;
                    x.ok = isDir(p) ? x.c->tree(withSlash(p), x.part + s) : x.c->file(p, x.part + s);
                    return x.ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
                },
                &ctx);
        good = good && ctx.ok;
        if (!good) return removeTree(part), 0;
    }
    if (!in.addon.empty()) { // (the trilogy's add-on: this game's data, into its folder)
        const std::string a = v + ownName("addon.part") + "/";
        if (isDir(a)) removeTree(a);
        if (encryptedVita(in.addon)) {
            {
                Progress bar(g.title, tr("Decrypting the game's add-on ..."));
                good = decryptVita(in.addon, a, &why, [&](double x) { bar.show(x); });
            }
            good = good && mergeInto(a + tri + "/", part + tri + "/");
        } else {
            Progress bar(g.title, tr("Copying the game's add-on ..."));
            Copier copy{[&](double x) { bar.show(x); }, treeBytes(in.addon + tri + "/")};
            good = copy.tree(in.addon + tri + "/", part + tri);
        }
        removeTree(a);
        if (!good) return removeTree(part), why.empty() || lastFailed() == Failed::CantBeWritten ? 0 : (notGame = true, -1);
    }
    if (g.vitaProgram) { // (its program, encrypted: decrypted beside it - <name>.elf)
        const std::string program = in.trilogy ? tri + ".self" : std::string("eboot.bin");
        size_t size = 0;
        std::vector<uint8_t> self;
        if (void* d = SDL_LoadFile((part + program).c_str(), &size)) self.assign(static_cast<uint8_t*>(d), static_cast<uint8_t*>(d) + size), SDL_free(d);
        const std::string elfName = part + program.substr(0, program.rfind('.')) + ".elf";
        if (selfEncrypted(self) && !exists(elfName)) { // (a copy an earlier setup made has it decrypted beside it already)
            uint8_t klic[16];
            std::vector<uint8_t> elf;
            if (!klicenseeOf(in.root, name, klic)) why = trf("{0}: no licence to decrypt it with (the dump's work.bin, Vita3K's ux0/license)", {program});
            else if (decryptSelf(self, klic, elf, &why)) {
                const std::string to = part + program.substr(0, program.rfind('.')) + ".elf";
                SDL_IOStream* o = SDL_IOFromFile(to.c_str(), "wb");
                const bool wrote = o && SDL_WriteIO(o, elf.data(), elf.size()) == elf.size();
                if (o) SDL_CloseIO(o);
                if (!wrote) return removeTree(part), 0;
            } else why = trf("{0}: {1}", {program, why});
            if (!why.empty()) return removeTree(part), notGame = true, -1;
        }
    }
    // (checked before the copy there before is touched: one the port doesn't read leaves that one as it was)
    if (!g.vitaOk(in.trilogy ? part + tri + "/" : part) && !g.vitaOk(part)) return removeTree(part), notGame = true, -1;
    // (the trilogy's folder can be shared - CRO-U, CR2-U and CR3-U set theirs up in the same <r>vita/PCSG00457/ when the
    // game folders are one: their games and programs go along into the new copy, and back if it doesn't take the place.
    // A link there is replaced as a link: what it points to is left as it is)
    bool carried = true;
    if (in.trilogy) {
        std::vector<std::string> moving;
        if (realDir(done))
            for (const std::string& e : otherTrilogyEntries(tri))
                if (present(done + e)) moving.push_back(e);
        // (listed before the first is moved: a recovery after a cut-short run puts back what is on it, nothing else.
        // Nothing to move: no list either - one an earlier run couldn't remove would be read against this run's .part)
        const std::string list = carriedList(done);
        if (moving.empty() ? !SDL_RemovePath(list.c_str()) && present(list) : !writeCarried(done, moving)) return removeTree(part), 0;
        for (const std::string& e : moving)
            if (carried) {
                if (present(part + e)) removeTree(part + e); // (never the dump's: the copy set up there is that game's)
                carried = renamePath(done + e, part + e);
            }
    }
    if (!carried || !publishDir(part, done)) { // (the one there before kept until this one is in place)
        if (!in.trilogy || putCarriedBack(part, done, tri)) removeTree(part);
        return 0;
    }
    if (in.trilogy) SDL_RemovePath(carriedList(done).c_str()); // (in place, the carried with it: the list done with)
    dest = in.trilogy ? done + tri + "/" : done;
    return 1;
}

// a job done in the game folder, else - it can't be written there - in the profile folder: `job`
// returns 1 done, 0 not (the next folder tried), -1 not and no use trying again
bool inGameFolder(const std::vector<std::string>& roots, const std::function<int(const std::string&)>& job) {
    for (const std::string& r : roots) {
        bool had[4];
        static const char* const kKinds[4] = {"ios", "android", "vita", "translation"};
        for (int k = 0; k < 4; ++k) had[k] = isDir(r + kKinds[k]);
        const int got = job(r);
        if (got <= 0) // (a folder it made for nothing: gone again - SDL_RemovePath takes an empty one alone)
            for (int k = 0; k < 4; ++k)
                if (!had[k]) SDL_RemovePath((r + kKinds[k]).c_str());
        if (got != 0) return got > 0;
    }
    return false;
}

// ---- the Android release as a bundle: an .xapk (its APKs and Android/obb/<package>/main.*.obb), an
// .apks (its APKs; the OBB beside it) or a .zip holding the OBB - its parts unpacked into android/ as
// files put there by hand (the bundle read from where it lies: no copy of it first)

std::string lowered(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool androidBundle(const std::string& name) {
    const std::string n = lowered(name);
    return endsWith(n, ".xapk") || endsWith(n, ".apks") || endsWith(n, ".zip");
}
// the game's own OBB (main.<version>.<package>.obb), wherever it is in the bundle
bool gameObb(const SetupGame& g, const std::string& entry) {
    const std::string n = lowered(baseName(entry));
    return n.compare(0, 5, "main.") == 0 && endsWith(n, ("." + lowered(g.package) + ".obb").c_str());
}
// whether `text` names the game's Android package whole - no more of a package's name before or after it: a package's
// name is parts of letters, digits and '_', split by '.', each part starting with a letter, so neither
// org.com.square_enix.chaosrings.googleplay, ...googleplay2 nor ...googleplay.demo is CR1's (a bare "contains" would
// take them), where a version's part before it is no part of it (an OBB's main.100.<package>)
bool nameChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }
bool namesPackage(const SetupGame& g, const std::string& text) {
    const std::string pkg = lowered(g.package), t = lowered(text);
    for (size_t at = pkg.empty() ? std::string::npos : t.find(pkg); at != std::string::npos; at = t.find(pkg, at + 1)) {
        const size_t end = at + pkg.size();
        bool before = at == 0 || !nameChar(t[at - 1]);
        if (at > 0 && t[at - 1] == '.') { // (a part before the dot: a package's - its name longer - where it starts with a letter or '_')
            size_t p = at - 1;
            while (p > 0 && nameChar(t[p - 1])) --p;
            before = p == at - 1 || std::isdigit(static_cast<unsigned char>(t[p]));
        }
        const bool after = end == t.size() || (t[end] == '.' ? end + 1 == t.size() || !(std::isalpha(static_cast<unsigned char>(t[end + 1])) || t[end + 1] == '_')
                                                                : !nameChar(t[end]));
        if (before && after) return true;
    }
    return false;
}
// whether a file's name (or an entry's path) names the package: its extension - .apk, .apks, .xapk, .obb, .zip - taken
// off first (com.square_enix.chaosrings.googleplay.apk, main.100.com.square_enix.chaosrings.googleplay.obb are CR1's)
bool fileNamesPackage(const SetupGame& g, const std::string& name) {
    std::string n = name;
    for (const char* ext : {".apk", ".apks", ".xapk", ".obb", ".zip"})
        if (endsWith(lowered(n), ext)) {
            n.resize(n.size() - std::strlen(ext));
            break;
        }
    return namesPackage(g, n);
}

// An Android try - one folder's: android/'s files it puts in (`made`), those there before it it replaced (`kept`) -
// is one unit, as the check that it is the whole release (androidOk) takes the files: made whole, the ones it
// replaced removed (dropKept); not, what it put in taken out and the ones before it put back (undoAndroid). One cut
// short (the program stopped, the PC turned off) is undone as a whole at the next setup (sweepLeftovers) by what it
// left: android/.cr1.replacing names each file it put in where there was none, and each it set aside (<name>.cr1.old).
// Its removal is the commit: until it is gone - checked - the files set aside are kept and the try isn't whole; an
// undo that can't put every one back keeps it (and them) for the next start's recovery. (An earlier build's journal,
// android/.replacing - CR1-U's alone, no other port's -, its set-aside files <name>.cr-setup.old: undone the same way,
// never written again)
const std::string kReplacing = ownName("replacing");
const char* const kLegacyReplacing = ".replacing";
using Moved = std::vector<std::pair<std::string, std::string>>; // (a staged pick moved in: where it is, where it was)
// (a name added to android/.cr1.replacing - before the file is touched -; false: it can't be written)
bool noteReplacing(const std::string& to, const std::string& name) {
    std::FILE* f = std::fopen((parentOf(to) + kReplacing).c_str(), "ab");
    bool ok = f && std::fputs((name + "\n").c_str(), f) >= 0;
    if (f) ok = std::fclose(f) == 0 && ok;
    return ok;
}

// android/'s file `to` about to be put in. One there before the try: set aside as <to>.cr1.old (`kept`). One this
// try put there (two picks with a file of one name): not taken for one there before - removed, a staged pick moved back
// where it was (`moved`) -, the one before the try still its <to>.cr1.old. Each named in android/.cr1.replacing first -
// <to>.cr1.old the one set aside, <to> the one put in where there was none. False: neither done (nothing replaced:
// the try fails) - so too at a try's first file while an earlier try's journal is there (one whose undo couldn't
// finish - an earlier build's android/.replacing too -: left to the next start's recovery, its files set aside not
// touched)
bool setAside(const std::string& to, std::vector<std::string>& kept, const std::vector<std::string>& made, Moved* moved = nullptr) {
    if (made.empty() && kept.empty() && (exists(parentOf(to) + kReplacing) || exists(parentOf(to) + kLegacyReplacing))) return false;
    const bool ours = std::find(made.begin(), made.end(), to) != made.end(), before = std::find(kept.begin(), kept.end(), to) != kept.end();
    if (!exists(to)) return ours || before || noteReplacing(to, baseName(to));
    if (ours) {
        const auto it = moved ? std::find_if(moved->begin(), moved->end(), [&](const std::pair<std::string, std::string>& x) { return x.first == to; })
                              : Moved::iterator();
        if (moved && it != moved->end() && renamePath(to, it->second)) return moved->erase(it), true;
        return SDL_RemovePath(to.c_str());
    }
    if (before) return SDL_RemovePath(to.c_str()); // (this try's, the one before it still <to>.cr1.old)
    if (!noteReplacing(to, baseName(oldOf(to)))) return false;
    SDL_RemovePath(oldOf(to).c_str());
    if (!renamePath(to, oldOf(to))) return false; // (not removed: the one there kept)
    kept.push_back(to);
    return true;
}
// a try's changes to android/ (`a`) undone: what it made gone - a pick moved in from staging() moved back there, for
// the next folder's try -, the files it replaced put back, then android/.cr1.replacing. One that can't be put back (or
// one made that can't be removed): android/.cr1.replacing kept, and with it what is set aside - the next start's recovery
// does the rest. False: so
bool undoAndroid(const std::string& a, const std::vector<std::string>& made, const std::vector<std::string>& kept, const Moved& moved = {}) {
    bool undone = true;
    for (const std::string& m : made) {
        const auto it = std::find_if(moved.begin(), moved.end(), [&](const std::pair<std::string, std::string>& x) { return x.first == m; });
        const bool back = std::find(kept.begin(), kept.end(), m) != kept.end(); // (renamed over below)
        if ((it == moved.end() || !renamePath(m, it->second)) && !SDL_RemovePath(m.c_str()) && !back && exists(m)) undone = false;
    }
    for (const std::string& k : kept)
        if (!renamePath(oldOf(k), k)) undone = false;
    if (undone && !SDL_RemovePath((a + kReplacing).c_str()) && exists(a + kReplacing)) undone = false;
    if (!undone) SDL_Log("setup: %s can't all be put back as it was - left to the next start", a.c_str());
    return undone;
}
// (the try made it whole: android/.cr1.replacing gone first - the commit: from there on it is the one in place -, then the
// files it replaced. False: android/.cr1.replacing can't be removed - the files set aside kept, the try not whole: the
// caller undoes it)
bool dropKept(const std::string& a, const std::vector<std::string>& kept) {
    if (!SDL_RemovePath((a + kReplacing).c_str()) && exists(a + kReplacing)) return false;
    for (const std::string& k : kept) SDL_RemovePath(oldOf(k).c_str());
    return true;
}

// a small entry `e` of the zip open as `f` read whole into `out`, by way of `dest`'s .cr1.unpack/ (gone after): 1 read,
// 0 the entry is broken (no use trying again), -1 it can't be written there or read back (a full disk: tried again)
int smallEntry(std::FILE* f, const ZipEntry& e, const std::string& dest, std::string& out) {
    const std::string u = dest + ownName("unpack") + "/";
    if (exists(u)) removeTree(u);
    int got = -1;
    if (!SDL_CreateDirectory(u.c_str())) return -1;
    if (!unpackEntry(f, e, u + "entry", nullptr)) got = lastFailed() == Failed::CantBeWritten ? -1 : 0;
    else {
        std::error_code ec; // (a plain file read: a folder opened as one reads as empty on macOS's libc++)
        size_t size = 0;
        char* text = std::filesystem::is_regular_file(fsPath(u + "entry"), ec) ? static_cast<char*>(SDL_LoadFile((u + "entry").c_str(), &size)) : nullptr;
        if (text) out.assign(text, size), got = 1;
        SDL_free(text);
    }
    removeTree(u);
    return got;
}

// whether a bundle (its entries `all`, open as `f`) is the game's - its OBB in it, or its package named: in the bundle's
// own name, an entry's, or a small metadata file's (an .xapk's manifest.json, an .apks' meta.sai_v2.json ...: unpacked
// into `dest`'s .cr1.unpack/ to be read). 1 it is, 0 not shown, -1 not known: a metadata file that can't be unpacked
// there or read back (a full disk) - looked at again, not taken for another game's
int gameBundle(const SetupGame& g, std::FILE* f, const std::string& bundle, const std::vector<ZipEntry>& all, const std::string& dest) {
    if (!*g.package || fileNamesPackage(g, baseName(bundle))) return 1;
    for (const ZipEntry& e : all)
        if (gameObb(g, e.name) || fileNamesPackage(g, e.name)) return 1;
    bool unsure = false;
    for (const ZipEntry& e : all) {
        const std::string n = lowered(baseName(e.name));
        if (e.size > (64u << 10) || (n != "manifest.json" && n != "info.json" && n != "meta.sai_v2.json" && n != "meta.sai_v1.json")) continue;
        std::string text;
        const int got = smallEntry(f, e, dest, text);
        if (got > 0 && namesPackage(g, text)) return 1;
        unsure = unsure || got < 0;
    }
    return unsure ? -1 : 0;
}

// whether the APK `apk` names the game's package in its AndroidManifest.xml (binary XML: its strings UTF-16 or UTF-8 -
// both read, as text of their letters alone) - a split's too names it. 1 it does (or a build without zlib can't read a
// packed one: not known - the release's check alone decides, as before), 0 not (none, a broken one), -1 it can't be
// opened or its manifest unpacked (a full disk: tried again)
int apkOfGame(const SetupGame& g, const std::string& apk, const std::string& dest) {
    std::FILE* f = std::fopen(apk.c_str(), "rb");
    if (!f) return -1;
    std::vector<ZipEntry> all;
    int got = 0;
    std::string xml;
    if (zipEntries(f, fileBytes(apk), all, nullptr))
        for (const ZipEntry& e : all)
            if (e.name == "AndroidManifest.xml" && e.size <= (4u << 20)) {
#if !defined(CR_HAVE_ZLIB)
                if (e.method == 8) {
                    got = 2;
                    break;
                }
#endif
                got = smallEntry(f, e, dest, xml);
                break;
            }
    std::fclose(f);
    if (got != 1) return got > 1 ? 1 : got;
    std::string t8(xml.size(), ' '), t16[2] = {std::string(xml.size() / 2, ' '), std::string(xml.size() / 2, ' ')};
    const auto letter = [](unsigned char c) { return c >= 0x20 && c < 0x7f ? char(c) : ' '; };
    for (size_t k = 0; k < xml.size(); ++k) t8[k] = letter(static_cast<unsigned char>(xml[k]));
    for (int a = 0; a < 2; ++a) // (UTF-16LE at either alignment)
        for (size_t k = a; k + 1 < xml.size(); k += 2)
            if (xml[k + 1] == 0) t16[a][k / 2] = letter(static_cast<unsigned char>(xml[k]));
    return namesPackage(g, t8) || namesPackage(g, t16[0]) || namesPackage(g, t16[1]) ? 1 : 0;
}

// the name an unpacked bundle's entry gets in android/: an APK's without the package in it carries it in front
// ("com.square_enix.chaosrings.googleplay.base.apk") - android/ can be a game folder the other ports share, and their
// bundles' APKs have the same names (base.apk, split_config.*.apk): one's would set another's aside and replace it.
// (findAndroid tries every APK beside the OBB: the name doesn't matter to it; an earlier unpack's base.apk still works)
std::string bundleOut(const SetupGame& g, const std::string& entry) {
    const std::string n = baseName(entry), pkg = lowered(g.package);
    if (pkg.empty() || !endsWith(lowered(n), ".apk") || lowered(n).find(pkg) != std::string::npos) return n;
    return std::string(g.package) + "." + n;
}

// whether `path` is a plain file of `e`'s bytes - its size and CRC-32 -: one unpacked from it before, kept; not another
// file of that size under its name (an APK of a bundle unpacked earlier, whose manifest would stand in for this one's).
// A build without zlib can't tell: unpacked again
bool holdsEntry(const std::string& path, const ZipEntry& e) {
    SDL_PathInfo info{};
    if (e.size == 0 || !SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE || info.size != e.size) return false;
#if defined(CR_HAVE_ZLIB)
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> buf(1 << 16);
    uLong c = crc32(0L, Z_NULL, 0);
    uint64_t read = 0;
    for (size_t n; (n = std::fread(buf.data(), 1, buf.size(), f)) > 0;) c = crc32(c, buf.data(), uInt(n)), read += n;
    const bool whole = !std::ferror(f) && read == e.size;
    std::fclose(f);
    return whole && uint32_t(c) == e.crc;
#else
    return false;
#endif
}

// `bundle`'s OBB and APKs unpacked into `dest` (each by its .cr1.part, those there already with its bytes kept); `made`
// what was written. A .zip without the game's OBB isn't one (not any zip lying there). One found dropped in (`dropped`,
// installDroppedAndroid's) is unpacked only when shown to be the game's (gameBundle: `other` then - nothing written).
// One picked (the setup's, --prepare --game=) without the game's OBB nor shown to be the game's by its names: unpacked,
// then one of its APKs must name the package (apkOfGame) - another game's base.apk, which the check of the release
// (androidOk) would pass with the game's own APK beside it, isn't left in android/: the caller undoes the try
bool unbundleAndroid(const SetupGame& g, const std::string& bundle, const std::string& dest, std::vector<std::string>& made,
                     std::vector<std::string>& kept, std::string* error, const std::function<void(double)>& progress = {}, Moved* moved = nullptr,
                     bool dropped = false, bool* other = nullptr) {
    if (other) *other = false;
    std::FILE* f = std::fopen(bundle.c_str(), "rb");
    if (!f) return fail(error, tr("can't be opened"), Failed::CantBe);
    std::vector<ZipEntry> all, parts;
    if (!zipEntries(f, fileBytes(bundle), all, error)) return std::fclose(f), false;
    bool obb = false;
    for (const ZipEntry& e : all) {
        if (e.name.empty() || e.name.back() == '/') continue;
        if (gameObb(g, e.name)) parts.push_back(e), obb = true;
        else if (e.name.find('/') == std::string::npos && endsWith(lowered(e.name), ".apk")) parts.push_back(e);
    }
    if (parts.empty() || (endsWith(lowered(bundle), ".zip") && !obb))
        return std::fclose(f), fail(error, trf("neither {0}'s APK nor its OBB is in it", {g.title}), Failed::NotInIt);
    const int shown = obb ? 1 : gameBundle(g, f, bundle, all, dest);
    if (dropped && shown < 0) // (its metadata can't be read now: not listed, tried again)
        return std::fclose(f), fail(error, trf("{0}: can't be written", {dest + ownName("unpack")}), Failed::CantBeWritten);
    if (dropped && shown == 0) {
        SDL_Log("setup: %s: not %s's - nothing of it unpacked", bundle.c_str(), g.title);
        if (other) *other = true;
        return std::fclose(f), fail(error, trf("neither {0}'s APK nor its OBB is in it", {g.title}), Failed::NotInIt);
    }
    uint64_t total = 0, done = 0;
    std::vector<ZipEntry> todo;
    for (const ZipEntry& e : parts)
        if (!holdsEntry(dest + bundleOut(g, e.name), e)) todo.push_back(e), total += e.size; // (unpacked before: kept)
    bool ok = true;
    for (const ZipEntry& e : todo) {
        const std::string to = dest + bundleOut(g, e.name), part = partOf(to);
        ok = unpackEntry(f, e, part, error, [&](uint64_t n) {
            if (progress && total) progress(double(done + n) / double(total));
        });
        if (ok) // (android/.cr1.replacing, or the file, can't be written: a dropped bundle tried again)
            ok = (setAside(to, kept, made, moved) && renamePath(part, to)) || fail(error, trf("{0}: can't be made", {to}), Failed::CantBeWritten);
        if (!ok) {
            SDL_RemovePath(part.c_str());
            break;
        }
        made.push_back(to);
        done += e.size;
    }
    std::fclose(f);
    if (ok && shown != 1) { // (a pick not shown to be the game's by its names: one of its APKs names the package, or it's taken out)
        int apk = 0; // (1 one names it; -1 none does, one not known)
        for (const ZipEntry& e : parts) {
            const int got = endsWith(lowered(e.name), ".apk") ? apkOfGame(g, dest + bundleOut(g, e.name), dest) : 0;
            if (got > 0) {
                apk = 1;
                break;
            }
            if (got < 0) apk = -1;
        }
        if (apk < 0) return fail(error, trf("{0}: can't be written", {dest + ownName("unpack")}), Failed::CantBeWritten);
        if (apk != 1) {
            SDL_Log("setup: %s: no APK of %s's in it - taken out again", bundle.c_str(), g.title);
            return fail(error, trf("neither {0}'s APK nor its OBB is in it", {g.title}), Failed::NotInIt);
        }
    }
    return ok;
}

// the Android files: those picked that are packages, and beside them the OBB of its name and the
// APKs carrying its package (not every APK in a downloads folder - another game's)
std::vector<std::string> androidFiles(const SetupGame& g, const std::vector<std::string>& picked) {
    std::vector<std::string> files;
    auto add = [&](const std::string& f) {
        if (std::find(files.begin(), files.end(), f) == files.end()) files.push_back(f);
    };
    bool obb = false, apk = false;
    for (const std::string& f : picked) {
        if (endsWith(f, ".apks") || endsWith(f, ".xapk")) add(f), obb = apk = true;
        else if (endsWith(f, ".obb")) add(f), obb = true;
        else if (endsWith(f, ".apk")) add(f), apk = true;
    }
    std::vector<std::string> dirs;
    for (const std::string& f : picked)
        if (const std::string d = parentOf(f); !d.empty() && std::find(dirs.begin(), dirs.end(), d) == dirs.end()) dirs.push_back(d);
    std::string pkg = g.package;
    for (char& c : pkg) c = char(std::tolower(static_cast<unsigned char>(c)));
    for (const std::string& d : dirs) {
        int count = 0;
        char** names = SDL_GlobDirectory(d.c_str(), "*", 0, &count);
        for (int k = 0; names && k < count; ++k) {
            const std::string n = names[k];
            std::string low = n;
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (!obb && n == g.obbHint) add(d + n);
            if (!apk && !pkg.empty() && endsWith(low, ".apk") && low.find(pkg) != std::string::npos) add(d + n);
        }
        SDL_free(names);
    }
    return files;
}

} // namespace

bool runSetup(const SetupGame& g, const std::string& folder, const std::string& fallback, SetupResult& out) {
    std::vector<std::string> roots{withSlash(folder)};
    if (!fallback.empty() && withSlash(fallback) != roots[0]) roots.push_back(withSlash(fallback));
    staging() = roots[0] + ownName("picked") + "/"; // (the picks handed over as URIs, copied in: gone when this ends)
    if (roots.size() > 1 && !isDir(staging()) && !SDL_CreateDirectory(staging().c_str())) staging() = roots[1] + ownName("picked") + "/"; // (a game folder that can't be written: the profile folder's)
    struct Tidy {
        ~Tidy() {
            if (isDir(staging())) removeTree(staging());
        }
    } tidy;
    for (;;) {
        std::string text = trf("{0} plays your own copy of {1}. Choose where it is - any one of them; the files it needs are copied into its folder:",
                               {g.port, g.title}) +
                           "\n\n";
        const bool obb = endsWith(g.obbHint, ".obb"); // (CR3: no OBB - its .apks, or the APK and its asset packs)
        const std::string androidLine = "  " + (obb ? trf("Android - the APK and its {0} (both at once)", {g.obbHint})
                                                    : std::string(tr("Android - the .apks (or the APK and its asset packs, all at once)"))) + "\n";
        if (phone())
            text += "  " + std::string(tr("iOS - the .ipa (an unpacked .app: copy it into ios/ over USB)")) + "\n" + androidLine + "  " +
                    tr("Vita - a NoNpDrm dump: packed (.zip, .rar, .vpk), or its folder copied in over USB") + "\n\n" +
                    tr("What is copied into its folder over USB is found with Look again.") + "\n\n";
        else
            text += "  " + std::string(tr("iOS - the .ipa (or a file in its unpacked .app)")) + "\n" + androidLine + "  " +
                    trf("Vita - Vita3K's folder with the game installed (or the game's {0} folder)", {g.vitaId}) + "\n\n";
        text += trf("Its folder: {0}", {roots[0]});
        const bool any = !out.ios.empty() || !out.android.empty() || !out.vita.empty();
        if (any) {
            text += "\n\n" + std::string(tr("In place:"));
            if (!out.ios.empty()) text += "\n  " + trf("iOS: {0}", {out.ios});
            if (!out.android.empty()) text += "\n  " + trf("Android: {0}", {out.android});
            if (!out.vita.empty()) text += "\n  " + trf("Vita: {0}", {out.vita});
            if (!out.patch.empty()) text += "\n  " + trf("Its fan translation: {0}", {out.patch});
            if (!g.oneRelease) text += "\n\n" + std::string(tr("More of them add to it (the Vita's voices and music, Android's art); or Start."));
        }
        std::vector<std::pair<int, const char*>> buttons = {
            {1, tr("iOS (.ipa)...")}, {2, obb ? tr("Android (APK + OBB)...") : tr("Android (.apks)...")}, {3, phone() ? tr("Vita...") : tr("Vita / Vita3K...")}};
        if (any) buttons.push_back({4, tr("Start")});
        else if (phone()) buttons.push_back({5, tr("Look again")}); // (copied in over USB meanwhile: found as on any start)
        buttons.push_back({0, tr("Quit")});
        const int choice = ask(g, text, buttons, SDL_MESSAGEBOX_INFORMATION);
        if (choice <= 0) return false;
        if (choice == 4 || choice == 5) return true;
        if (choice == 1) { // (the .ipa unpacked into ios/; an unpacked .app copied there)
            const SDL_DialogFileFilter kIpa[] = {{tr("iOS app (.ipa)"), "ipa"}, {tr("Any file (one in an unpacked .app)"), "*"}};
            const std::vector<std::string> picked = pickFiles(g, kIpa, 2, false);
            if (picked.empty()) continue;
            const std::string& f = picked.front();
            if (phone() && !endsWith(f, ".ipa")) {
                tell(g, trf("That isn't an .ipa. Choose the .ipa - or copy the unpacked .app into {0} over USB, then Look again.", {roots[0] + "ios/"}));
                continue;
            }
            std::string app, why;
            bool ok, rejected = false; // (rejected: unpacked or copied, and not the game - the one there before left as it was)
            if (endsWith(f, ".ipa") || endsWith(f, ".zip")) {
                Progress bar(g.title, trf("Unpacking {0} ...", {baseName(f)}));
                ok = inGameFolder(roots, [&](const std::string& r) {
                    SDL_CreateDirectory((r + "ios").c_str());
                    if (unpackIpa(f, r + "ios/", app, &why, [&](double v) { bar.show(v); }, g.iosOk)) return 1;
                    rejected = lastFailed() == Failed::NotInIt;
                    return isDir(r + "ios") && lastFailed() != Failed::CantBe && lastFailed() != Failed::CantBeWritten ? -1 : 0; // (a broken .ipa: the same anywhere)
                });
            } else {
                std::string dir = parentOf(f);
                while (!dir.empty() && !endsWith(dir.substr(0, dir.size() - 1), ".app")) { // (up to the root: "/"'s parent is "/" - no .app, ended there)
                    const std::string up = parentOf(dir);
                    dir = up == dir ? std::string() : up;
                }
                if (dir.empty()) dir = parentOf(f);
                if (!g.iosOk(dir)) {
                    tell(g, trf("No {0} data in {1}", {g.title, dir}));
                    continue;
                }
                Progress bar(g.title, trf("Copying {0} ...", {baseName(dir)}));
                Copier copy{[&](double v) { bar.show(v); }, treeBytes(dir)};
                ok = inGameFolder(roots, [&](const std::string& r) {
                    SDL_CreateDirectory((r + "ios").c_str());
                    const std::string done = r + "ios/" + baseName(dir) + "/", part = partOf(done);
                    copy.done = 0;
                    if (!copy.tree(dir, part)) return removeTree(part), 0;
                    if (!g.iosOk(part)) return removeTree(part), rejected = true, -1; // (as copied: checked before the one there before is touched)
                    if (!publishDir(part, done)) return removeTree(part), 0;
                    app = done;
                    return 1;
                });
                why = tr("can't be written");
            }
            if (!ok) {
                tell(g, rejected ? trf("{0} isn't {1}'s iOS release.", {baseName(f), g.title}) : trf("{0}: {1}", {baseName(f), why}));
                continue;
            }
            if (!g.iosOk(app)) {
                removeTree(app);
                tell(g, trf("{0} isn't {1}'s iOS release.", {baseName(f), g.title}));
                continue;
            }
            out.ios = app;
        } else if (choice == 2) { // (the APK and the OBB - or the .apks - copied into android/)
            const SDL_DialogFileFilter kAndroid[] = {{tr("Android (.apk, .obb, .apks)"), "apk;obb;apks;xapk"}, {tr("Any file"), "*"}};
            const std::vector<std::string> picked = pickFiles(g, kAndroid, 2, true);
            if (picked.empty()) continue;
            const std::vector<std::string> files = androidFiles(g, picked);
            if (files.empty()) {
                tell(g, trf("Choose {0}'s Android release: the APK and its {1}, both at once.", {g.title, g.obbHint}));
                continue;
            }
            uint64_t total = 0;
            for (const std::string& f : files) total += fileBytes(f);
            Progress bar(g.title, std::any_of(files.begin(), files.end(), [](const std::string& f) { return androidBundle(f); }) ? tr("Unpacking the Android release ...")
                                                                                                                      : tr("Copying the Android release ..."));
            Copier copy{[&](double v) { bar.show(v); }, total};
            std::string dest;
            bool notGame = false;
            const bool ok = inGameFolder(roots, [&](const std::string& r) {
                const std::string a = r + "android/";
                if (!isDir(a) && !SDL_CreateDirectory(a.c_str())) return 0;
                copy.done = 0;
                std::vector<std::string> made, kept, consumed; // (consumed: the staged picks unpacked - removed once it's whole)
                Moved moved; // (a staged pick moved in: where it was - put back when this try fails)
                for (const std::string& f : files) {
                    if (androidBundle(f)) { // (an .xapk / .apks: its OBB and APKs unpacked into android/, not the bundle copied - read as they are)
                        const uint64_t at = copy.done, size = fileBytes(f);
                        std::string why;
                        const bool got = unbundleAndroid(g, f, a, made, kept, &why, [&](double v) {
                            copy.done = at + uint64_t(v * double(size));
                            if (total) bar.show(double(copy.done) / double(total));
                        }, &moved); // (made, kept: the try's - a file an earlier pick put in is this try's, not one there before)
                        if (!got) {
                            SDL_Log("setup: %s: %s", f.c_str(), why.c_str());
                            undoAndroid(a, made, kept, moved);
                            if (lastFailed() != Failed::NotInIt) return 0;
                            notGame = true;
                            return -1;
                        }
                        copy.done = at + size;
                        if (staged(f)) consumed.push_back(f); // (a pick copied in: unpacked, gone once the release is whole - kept for the next folder's try till then)
                        continue;
                    }
                    const std::string to = a + baseName(f);
                    const bool placed = staged(f) ? renamePath(f, partOf(to)) : copy.file(f, partOf(to)); // (a pick copied in: moved)
                    const bool in = placed && setAside(to, kept, made, &moved) && renamePath(partOf(to), to);
                    if (staged(f) && placed) moved.push_back({in ? to : partOf(to), f});
                    if (!in) {
                        if (placed && staged(f)) renamePath(partOf(to), f); // (back where it was)
                        else SDL_RemovePath(partOf(to).c_str());
                        undoAndroid(a, made, kept, moved);
                        return 0;
                    }
                    made.push_back(to);
                }
                // (no APK chosen nor one by its package's name: each APK beside the picks tried in turn -
                // CR1's is named 05818-chaos-rings-1.1.1.apk -, the one that makes it whole kept)
                if (!g.androidOk(a) && std::none_of(files.begin(), files.end(), [](const std::string& f) { return endsWith(f, ".apk") || endsWith(f, ".apks") || endsWith(f, ".xapk"); }))
                    for (const std::string& d : {parentOf(files.front())}) {
                        int count = 0;
                        char** names = SDL_GlobDirectory(d.c_str(), "*.apk", SDL_GLOB_CASEINSENSITIVE, &count);
                        for (int k = 0; names && k < count && !g.androidOk(a); ++k) {
                            const std::string from = d + names[k], to = a + names[k];
                            if (fileBytes(from) > (uint64_t(256) << 20) || !copy.file(from, partOf(to))) continue; // (an APK, not a game's data)
                            const bool had = std::find(kept.begin(), kept.end(), to) != kept.end();
                            if (!setAside(to, kept, made)) { // (the one there can't be set aside: left as it is)
                                SDL_RemovePath(partOf(to).c_str());
                                continue;
                            }
                            if (renamePath(partOf(to), to) && g.androidOk(a)) {
                                made.push_back(to);
                                continue;
                            }
                            SDL_RemovePath(partOf(to).c_str()), SDL_RemovePath(to.c_str());
                            if (!had && !kept.empty() && kept.back() == to) renamePath(oldOf(to), to), kept.pop_back(); // (the one there before, back - one that can't be is put back by the next start's recovery: no <name> beside it)
                        }
                        SDL_free(names);
                    }
                if (!g.androidOk(a)) { // (not the game's: taken out again - what was there before put back)
                    undoAndroid(a, made, kept, moved);
                    notGame = true;
                    return -1;
                }
                if (!dropKept(a, kept)) { // (not committed: undone as a whole, not reported in place)
                    undoAndroid(a, made, kept, moved);
                    return 0;
                }
                for (const std::string& f : consumed) SDL_RemovePath(f.c_str());
                dest = a;
                return 1;
            });
            if (!ok) {
                std::string names;
                for (const std::string& f : files) names += "\n  " + baseName(f);
                tell(g, notGame ? trf("Not {0}'s Android release (or not all of it):", {g.title}) + names + "\n\n" +
                                      trf("Choose the APK and its {0}, both at once.", {g.obbHint})
                                : trf("The Android release can't be copied into {0} (nor the profile folder's).", {roots[0] + "android/"}));
                continue;
            }
            out.android = dest;
        } else if (choice == 3) { // (the Vita release copied - a NoNpDrm dump's decrypted - into vita/<id>/)
            int how = 1;
            if (phone())
                how = ask(g,
                          std::string(tr("Where is the Vita release?")) + "\n\n  " +
                              trf("A folder - copied into {0} over USB: a NoNpDrm dump's as it was dumped (its app/, and addcont/ for the "
                                  "Prequel Trilogy), Vita3K's ux0, or the game's own folder",
                                  {roots[0] + "vita/"}) +
                              "\n  " + tr("An archive - a NoNpDrm dump packed as .zip, .rar or .vpk (a .7z: unpack it on a PC)"),
                          kArchives ? std::vector<std::pair<int, const char*>>{{1, tr("Copied in...")}, {2, tr("An archive...")}, {0, tr("Back")}}
                                    : std::vector<std::pair<int, const char*>>{{1, tr("Copied in...")}, {0, tr("Back")}},
                          SDL_MESSAGEBOX_INFORMATION);
            else if (kArchives)
                how = ask(g,
                          std::string(tr("Where is the Vita release?")) + "\n\n  " + tr("A folder - Vita3K's (or its ux0), the game's own, or a NoNpDrm dump's") +
                              "\n  " + tr("An archive - a NoNpDrm dump packed as .rar, .7z, .zip or .vpk"),
                          {{1, tr("A folder...")}, {2, tr("An archive...")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION);
            if (how <= 0) continue;
            std::string picked, unpacked; // (an archive's: unpacked into vita/.cr1.unpack/, gone after)
            if (how == 2) {
                const SDL_DialogFileFilter kDump[] = {{tr("A Vita dump (.rar, .7z, .zip, .vpk)"), "rar;7z;zip;vpk"}, {tr("Any file"), "*"}};
                const std::vector<std::string> files = pickFiles(g, kDump, 2, false);
                if (files.empty()) continue;
                // (this game's parts alone: those under its title id - the trilogy's PCSG00457 and its add-on, not the other games')
                const std::string id = g.vitaId, addon = g.trilogyAddon;
                auto want = [&](const std::string& n) {
                    const std::string s = "/" + n + "/";
                    if (s.find("/" + id + "/") != std::string::npos) return true;
                    if (!*g.trilogyDir || s.find("/PCSG00457/") == std::string::npos) return false;
                    return s.find("/addcont/") == std::string::npos || (!addon.empty() && s.find("/" + addon + "/") != std::string::npos);
                };
                Progress bar(g.title, trf("Unpacking {0} ...", {baseName(files.front())}));
                std::string why;
                lastFailed() = Failed::Other; // (as `why`: nothing failed yet - a file that can't be written, or closed, is CantBeWritten: the next folder tried)
                const bool ok = inGameFolder(roots, [&](const std::string& r) {
                    const std::string v = r + "vita/", u = v + ownName("unpack") + "/";
                    if (!isDir(v) && !SDL_CreateDirectory(v.c_str())) return 0;
                    if (isDir(u)) removeTree(u);
                    if (!SDL_CreateDirectory(u.c_str())) return 0;
                    if (unpackArchive(files.front(), u, want, &why, [&](double x) { bar.show(x); })) return unpacked = u, 1;
                    removeTree(u);
                    return lastFailed() == Failed::CantBeWritten ? 0 : -1;
                });
                if (!ok) {
                    tell(g, trf("{0}: {1}", {baseName(files.front()), why}));
                    continue;
                }
                picked = unpacked;
            } else if (phone()) { // (no folder dialog: the folder it was copied into)
                const std::string v = roots[0] + "vita/";
                SDL_CreateDirectory(v.c_str());
                if (ask(g,
                        trf("Copy the Vita release's folder into\n  {0}\nover USB from a PC - a NoNpDrm dump's as it was dumped (its app/, and addcont/ "
                            "for the Prequel Trilogy), Vita3K's ux0, or the game's own folder -, then Continue.",
                            {v}),
                        {{1, tr("Continue")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION) != 1)
                    continue;
                picked = v;
            } else {
                picked = pickFolder();
                if (picked.empty()) continue;
            }
            VitaInstall in;
            if (!findVitaInstall(picked, g, in)) {
                if (!unpacked.empty()) removeTree(unpacked);
                if (in.trilogy) // (the Prequel Trilogy, this game's data - its add-on - not with it)
                    tell(g, trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - install the add-on in "
                                "Vita3K too, or choose a dump with it.",
                                {g.title, g.trilogyAddon, in.root}));
                else if (unpacked.empty())
                    tell(g, trf("No {0} ({1}) in {2} - choose Vita3K's folder, its ux0, the game's own folder or a NoNpDrm dump of it.", {g.title, g.vitaId, picked}));
                else tell(g, trf("No {0} ({1}) in the archive - choose Vita3K's folder, its ux0, the game's own folder or a NoNpDrm dump of it.", {g.title, g.vitaId}));
                continue;
            }
            // the install, into vita/<id>/: a dump's decrypted, else copied - the trilogy's own files
            // and this game's folder, not the other games' -, then the trilogy's add-on (this game's
            // data) merged into this game's folder
            const std::string tri = g.trilogyDir;
            std::string dest, why;
            bool notGame = false;
            // (copied in decrypted, already where the install would put it: read where it is)
            const std::string placed = roots[0] + "vita/" + (in.trilogy ? std::string("PCSG00457") : std::string(g.vitaId)) + "/",
                              placedGame = in.trilogy ? placed + tri + "/" : placed;
            const bool inPlace = withSlash(in.root) == placed && !encryptedVita(in.root) && in.addon.empty() && g.vitaOk(placedGame);
            const bool ok = inPlace ? (dest = placedGame, true)
                                    : inGameFolder(roots, [&](const std::string& r) { return installVita(g, in, r, dest, why, notGame); });
            if (!ok) {
                if (!unpacked.empty()) removeTree(unpacked);
                if (notGame && !why.empty()) tell(g, trf("The Vita release in {0}: {1}", {in.root, why}));
                else if (notGame && in.trilogy && in.addon.empty())
                    tell(g, trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - install it in Vita3K "
                                "too, or choose the dump with it.",
                                {g.title, g.trilogyAddon, in.root}));
                else if (notGame) tell(g, trf("{0} isn't {1}'s Vita release as the port reads it.", {in.root, g.title}));
                else if (why == trilogyBusy()) tell(g, why); // (another port's setup in the trilogy's folder now)
                else tell(g, trf("The Vita release in {0} can't be copied into {1} (nor the profile folder's).", {in.root, roots[0] + "vita/"}));
                continue;
            }
            out.vita = dest;
            const std::string game = in.trilogy ? in.root + tri + "/" : in.root; // (where its fan translation is looked for)
            if (g.patchOk && (!g.untranslated || g.untranslated(dest))) { // (the fan translation, over an untranslated copy: Vita3K's ux0/rePatch/<id> by itself, else asked for - into translation/<id>/)
                out.patch.clear();
                std::string from;
                const std::string t0 = roots[0] + "translation/";
                const std::string up2 = parentOf(parentOf(game)), up3 = parentOf(up2); // (<ux0>/app/<id>/ - or the trilogy's <id>/CR3/: one more)
                for (const std::string& t : {up2 + "rePatch/" + g.vitaId + "/", up3 + "rePatch/" + g.vitaId + "/"})
                    if (from.empty() && isDir(t) && g.patchOk(t)) from = t;
                while (from.empty() && out.patch.empty()) {
                    std::vector<std::pair<int, const char*>> b = {{1, phone() ? tr("Copied in...") : tr("Choose its folder...")}};
                    if (kArchives) b.push_back({2, tr("Its archive...")});
                    b.push_back({0, tr("Without it")});
                    const int a = ask(g,
                                      trf("This Vita release is in Japanese. A fan translation puts its text over it - gbatemp's English one or "
                                          "Joseas's Spanish one: its rePatch folder ({0}), or the .rar / .zip it comes in. Is one here too?",
                                          {g.vitaId}),
                                      b, SDL_MESSAGEBOX_INFORMATION);
                    if (a == 2) { // (its archive: unpacked, its <id>/ kept as translation/<id>/)
                        const SDL_DialogFileFilter kPatch[] = {{tr("The fan translation (.rar, .zip, .7z)"), "rar;zip;7z"}, {tr("Any file"), "*"}};
                        const std::vector<std::string> files = pickFiles(g, kPatch, 2, false);
                        if (files.empty()) continue;
                        std::string got, why2;
                        {
                            Progress pbar(g.title, tr("Unpacking the fan translation ..."));
                            got = unpackPatch(g, files.front(), t0, &why2, [&](double v) { pbar.show(v); });
                        }
                        if (got.empty()) tell(g, trf("{0}: {1}", {baseName(files.front()), why2}));
                        else out.patch = got;
                        continue;
                    }
                    if (a != 1) break;
                    std::string chosen;
                    if (phone()) {
                        SDL_CreateDirectory(t0.c_str());
                        if (ask(g, trf("Copy the fan translation's rePatch folder (or the {0} in it) into\n  {1}\nover USB from a PC, then Continue.", {g.vitaId, t0}),
                                {{1, tr("Continue")}, {0, tr("Back")}}, SDL_MESSAGEBOX_INFORMATION) != 1)
                            continue;
                        chosen = t0;
                    } else if ((chosen = pickFolder()).empty()) continue;
                    for (const std::string& t : {withSlash(chosen) + g.vitaId + "/", withSlash(chosen) + "rePatch/" + g.vitaId + "/", withSlash(chosen)}) // (its own first: translation/ may hold another already)
                        if (from.empty() && isDir(t) && g.patchOk(t)) from = t;
                    if (from.empty())
                        tell(g, phone() ? trf("No fan translation in {0} - copy its rePatch folder (or the {1} in it).", {chosen, g.vitaId})
                                        : trf("No fan translation in {0} - choose its rePatch folder (or the {1} in it).", {chosen, g.vitaId}));
                }
                if (!from.empty()) { // (its <id>/ alone, where that is the translation)
                    if (const std::string own = patchFolder(from, g.vitaId); own != from && g.patchOk(own)) from = own;
                }
                const std::string named = from.empty() ? std::string() : patchDir(g, from);
                if (!from.empty() && withSlash(from) == t0 + named + "/") out.patch = withSlash(from); // (copied in where it belongs)
                else if (!from.empty() && !staged(from) && from.compare(0, t0.size(), t0) == 0) { // (copied in elsewhere in translation/: moved to translation/<id>/)
                    const std::string done = t0 + named + "/";
                    if (publishDir(from, done)) out.patch = done; // (the one there before kept until this one is in place)
                    else tell(g, trf("The fan translation can't be moved to {0}", {done}));
                } else if (!from.empty()) {
                    Progress pbar(g.title, tr("Copying the fan translation ..."));
                    Copier pc{[&](double v) { pbar.show(v); }, treeBytes(from)};
                    std::string to;
                    inGameFolder(roots, [&](const std::string& r) {
                        const std::string t = r + "translation/", done = t + named + "/", part = partOf(done);
                        if (!isDir(t) && !SDL_CreateDirectory(t.c_str())) return 0;
                        if (isDir(part)) removeTree(part);
                        pc.done = 0;
                        if (!pc.tree(from, part)) return removeTree(part), 0;
                        if (!publishDir(part, done)) return removeTree(part), 0; // (the one there before kept until this one is in place)
                        to = done;
                        return 1;
                    });
                    if (to.empty()) tell(g, trf("The fan translation can't be copied into {0}", {roots[0] + "translation/"}));
                    out.patch = to;
                }
            }
            if (!unpacked.empty()) removeTree(unpacked);
        }
        if (g.oneRelease && (!out.ios.empty() || !out.android.empty() || !out.vita.empty())) return true;
    }
}

bool importCopy(const SetupGame& g, const std::string& picked, const std::string& folder, SetupResult& out, std::string& why,
                bool& notACopy, const std::function<void(const std::string&, double)>& progress) {
    // the setup's own steps, answered as a player would: the release's button, the pick, Start
    std::vector<std::string> answers;
    notACopy = false;
    auto filesIn = [](const std::string& dir, const char* pattern) {
        std::vector<std::string> names;
        int count = 0;
        char** found = SDL_GlobDirectory(dir.c_str(), pattern, SDL_GLOB_CASEINSENSITIVE, &count);
        for (int k = 0; found && k < count; ++k) names.push_back(dir + found[k]);
        SDL_free(found);
        std::sort(names.begin(), names.end());
        return names;
    };
    if (isDir(picked)) {
        const std::string p = withSlash(picked);
        VitaInstall vita;
        std::vector<std::string> android;
        for (const char* pattern : {"*.obb", "*.apk", "*.apks", "*.xapk"})
            for (const std::string& f : filesIn(p, pattern)) android.push_back(f);
        if (findVitaInstall(p, g, vita)) answers = kArchives ? std::vector<std::string>{"3", "1", p} : std::vector<std::string>{"3", p};
        else if (!android.empty() && (g.androidOk(p) || !androidFiles(g, android).empty())) {
            std::string list;
            for (const std::string& f : android) list += f + "\n"; // (a line each - one alone too: pickFiles reads them so, not split at a '|' in a folder's name)
            answers = {"2", list};
        } else { // (iOS: the .app picked, one in it or in its Payload/, or its data folder itself)
            std::string app = endsWith(p.substr(0, p.size() - 1), ".app") ? p : std::string();
            for (const std::string& top : {p, p + "Payload/"})
                for (const std::string& a : filesIn(top, "*.app"))
                    if (app.empty() && isDir(a)) app = withSlash(a);
            if (app.empty() && g.iosOk(p)) app = p;
            if (!app.empty()) answers = {"1", app + "Info.plist\n"}; // (a file in it: the setup copies the .app it is in. A line: as the files below)
        }
    } else if (exists(picked)) {
        const std::string kind = kindName(g, picked, 0); // (by what is in it, not its name)
        // (each a line, as pickFiles reads a list - its path not split at a '|' in a folder's name)
        if (endsWith(kind, ".ipa")) answers = {"1", picked + "\n"};
        else if (endsWith(kind, ".apk") || endsWith(kind, ".apks") || endsWith(picked, ".obb")) answers = {"2", picked + "\n"};
        else if (endsWith(kind, ".zip") || endsWith(kind, ".rar") || endsWith(kind, ".7z")) {
            if (kArchives) answers = {"3", "2", picked + "\n"};
            else why = "This build can't unpack archives: unpack the Vita dump and choose its folder.";
        }
    } else why = "It isn't there any more: " + picked;
    if (answers.empty()) {
        notACopy = true;
        if (why.empty())
            why = std::string("Not a copy of ") + g.title + " this port reads: choose the iOS release's .ipa (or its .app), the Vita release (" + g.vitaId +
                  ": a NoNpDrm dump, packed or as a folder) or a folder with the Android release's APK and OBB.";
        return false;
    }
    answers.push_back("4");
    Script& s = script();
    const Script keep = s; // (CRU_SETUP_ANSWERS' own, put back after)
    s.on = true, s.left = answers, s.progress = progress, s.told.clear();
    const bool ran = runSetup(g, folder, std::string(), out);
    const std::string told = s.told;
    s = keep;
    if (ran && (!out.ios.empty() || !out.android.empty() || !out.vita.empty())) return true;
    why = told.empty() ? std::string("It couldn't be put in place in ") + folder : told;
    return false;
}

namespace {
const char* const kSetupKinds[] = {"ios", "android", "vita", "translation"};
bool namedEnding(const std::string& n, const char* tail) {
    const size_t k = std::strlen(tail);
    return n.size() > k && n.compare(n.size() - k, k, tail) == 0;
}
std::vector<std::string> namesIn(const std::string& dir) {
    std::vector<std::string> out;
    int count = 0;
    char** names = SDL_GlobDirectory(dir.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) out.push_back(names[k]);
    SDL_free(names);
    return out;
}

// whether `n` in the game folder's `kind`/ (`dir`) is a copy this port was making when it was cut short - the sweep's
// alone (setup.hpp's names): its <name>.cr1.part (a folder; in android/ a file), an archive's .cr1.unpack/, the trilogy
// add-on's .cr1.addon.part/; an earlier build's untagged <name>.part, of the kind it made (a folder; in android/ a file),
// where <name> is this game's alone - an iOS app of its (iosApps), a file of its Android package's, its Vita id. Not the
// trilogy's shared PCSG00457.part (its own rules, under its lock), nor any other: another port's, tagged or not - the
// untagged .unpack/, .addon.part/, a language's translation/ru.part, any port's -, a player's download under way
bool ownStaged(const SetupGame& g, const std::string& dir, const char* kind, const std::string& n) {
    if (n == ownName("unpack") || n == ownName("addon.part") || namedEnding(n, ownName("part").c_str())) return true;
    if (!namedEnding(n, ".part")) return false;
    const std::string k = kind, base = n.substr(0, n.size() - 5), b = lowered(base);
    if (isDir(dir + n) == (k == "android")) return false;
    if (k == "ios") return std::any_of(g.iosApps.begin(), g.iosApps.end(), [&](const std::string& app) { return lowered(app) == b; });
    if (k == "android") // (the whole package - namesPackage -: a bare "contains" would claim another port's files)
        return fileNamesPackage(g, b) && (endsWith(b, ".obb") || endsWith(b, ".apk") || endsWith(b, ".apks") || endsWith(b, ".xapk"));
    return *g.vitaId && base == g.vitaId; // (vita/, translation/)
}
// whether `n` is a copy this port set aside while its replacement went in: <name>.cr1.old, an earlier build's
// <name>.cr-setup.old (CR1-U's alone); its <name> in `base`. Not the trilogy's shared PCSG00457.old (its own rules),
// nor any other <name>.old: a player's, another port's
bool ownAside(const std::string& n, std::string& base) {
    for (const std::string& tail : {ownName("old"), std::string(kLegacyOld)})
        if (namedEnding(n, tail.c_str())) return base = n.substr(0, n.size() - tail.size()), true;
    return false;
}
// whether `n` in `kind`/ (`dir`) is a <name>.cr1/ folder: a <name>.cr1.old/ this port set aside that a sweep restoring
// any <name>.old by its last extension alone - an earlier build's, or another port's - put back as <name>.cr1; its
// <name> in `base`. ios/, vita/, translation/ alone (a folder, not a link to one): android/'s are files, whose
// <name>.cr1 isn't told from a player's
bool ownStripped(const std::string& dir, const char* kind, const std::string& n, std::string& base) {
    const std::string tail = std::string(".") + kOwnTag;
    if (std::strcmp(kind, "android") == 0 || !namedEnding(n, tail.c_str()) || !realDir(dir + n)) return false;
    return base = n.substr(0, n.size() - tail.size()), true;
}
// the trilogy setup's own names beside its folder in vita/ that another port's setup in it now may be using: the four
// ports' PCSG00457.part/ and .old/, and an earlier CR1-U's PCSG00457.cr-setup.old/ - swept under the shared lock alone
bool trilogyName(const std::string& n) { return n == "PCSG00457.part" || n == "PCSG00457.old" || n == std::string("PCSG00457") + kLegacyOld; }

// An Android try cut short, not made whole (its journal `journal` in android/, `dir`): undone as one - each file it set
// aside put back over its replacement, each it put in where there was none gone -, then the journal. False: one that
// can't be read (not a plain file: a folder in its place reads as empty on macOS's libc++, not as an error), or a file
// that can't be put back or removed - the journal kept, and with it every copy set aside in android/, tried again next
// start
bool undoJournal(const std::string& dir, const std::string& journal) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(fsPath(dir + journal), ec)) return false;
    char* text = static_cast<char*>(SDL_LoadFile((dir + journal).c_str(), nullptr));
    if (!text) return false;
    std::istringstream lines(text);
    SDL_free(text);
    bool undone = true;
    for (std::string n; std::getline(lines, n);) { // (a name in android/ alone: none that climbs out of it)
        if (n.empty() || n == "." || n == ".." || n.find_first_of("/\\:") != std::string::npos) continue;
        if (std::string base; !ownAside(n, base)) {
            if (!SDL_RemovePath((dir + n).c_str()) && exists(dir + n)) undone = false;
        } else if (const std::string back = dir + base; exists(dir + n) && !isDir(back)) {
            SDL_RemovePath(back.c_str());
            if (!renamePath(dir + n, back)) undone = false;
        }
    }
    return undone && (SDL_RemovePath((dir + journal).c_str()) || !exists(dir + journal));
}
} // namespace

FileLock::FileLock(const std::string& path) {
#ifdef _WIN32
    held = _wsopen_s(&fd, fsPath(path).wstring().c_str(), _O_CREAT | _O_RDWR, _SH_DENYRW, _S_IREAD | _S_IWRITE) == 0 && fd >= 0;
    busy = !held && (_doserrno == 32 || _doserrno == 33); // (ERROR_SHARING_VIOLATION, ERROR_LOCK_VIOLATION: open elsewhere)
#else
    fd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    held = fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) == 0;
    busy = fd >= 0 && !held;
#endif
}
FileLock::~FileLock() {
#ifdef _WIN32
    if (fd >= 0) _close(fd);
#else
    if (fd >= 0) ::close(fd);
#endif
}

bool setupCutShort(const SetupGame& g, const std::string& folder) {
    const std::string r = withSlash(folder);
    if (isDir(r + ownName("picked"))) return true; // (the setup's picks, copied in)
    for (const char* kind : kSetupKinds) {
        const std::string dir = r + kind + "/";
        if (!isDir(dir)) continue;
        if (std::strcmp(kind, "android") == 0 && (exists(dir + kReplacing) || exists(dir + kLegacyReplacing))) return true;
        for (const std::string& n : namesIn(dir))
            if (std::string base; ownStaged(g, dir, kind, n) || ownAside(n, base) || (ownStripped(dir, kind, n, base) && !present(dir + base))) return true;
        // (the trilogy's shared folder: a staged copy, a carry's list left, or its copy set aside as PCSG00457.old - that
        // name alone - with none in its place)
        if (std::strcmp(kind, "vita") == 0 && (isDir(dir + "PCSG00457.part") || present(dir + "PCSG00457.carried") ||
                                               (isDir(dir + "PCSG00457.old") && !present(dir + "PCSG00457"))))
            return true;
    }
    return false;
}

void sweepLeftovers(const SetupGame& g, const std::string& folder) {
    const std::string r = withSlash(folder);
    if (isDir(r + ownName("picked"))) removeTree(r + ownName("picked")); // (an earlier build's untagged .picked/: any port's - left)
    for (const char* kind : kSetupKinds) {
        const std::string dir = r + kind + "/";
        if (!isDir(dir)) continue;
        const std::vector<std::string> names = namesIn(dir);
        // (the trilogy's shared vita/PCSG00457/: what a cut-short trilogy setup - this port's or CRO-U's, CR2-U's,
        // CR3-U's - carried into its staged PCSG00457.part/, as its PCSG00457.carried names it, put back first - CR1's own
        // too, which another port's run may have carried; where it can't all go back, that .part is kept, not swept)
        // All of the trilogy's there under its shared lock (kTrilogyLock), taken where there is any of it: another port's
        // setup in it now - its .part, list and set-aside copy no leftovers - leaves them all as they are
        const bool vita = std::strcmp(kind, "vita") == 0, android = std::strcmp(kind, "android") == 0;
        const bool trilogy = vita && (present(dir + "PCSG00457.part") || present(dir + "PCSG00457.carried") || present(dir + "PCSG00457.old") ||
                                      present(dir + "PCSG00457" + kLegacyOld));
        const std::unique_ptr<FileLock> shared = trilogy ? std::make_unique<FileLock>(dir + kTrilogyLock) : nullptr;
        const bool mine = !shared || shared->held;
        if (!mine) SDL_Log("setup: %s%s held - another port's setup in the trilogy's folder: its parts left as they are", dir.c_str(), kTrilogyLock);
        const bool uncarried = vita && mine && uncarryTrilogy(dir);
        for (const std::string& n : names) { // (its half-made folders and files)
            if (vita && n == "PCSG00457.part") { // (the shared protocol's, untagged: its carried parts back first)
                if (uncarried && isDir(dir + n)) removeTree(dir + n);
            } else if (ownStaged(g, dir, kind, n))
                removeTree(dir + n);
            // (anything else - another port's <name>.<tag>.part, an untagged .part, .unpack/, .addon.part/ that could be
            // another's -: left as it is)
        }
        // (an Android try cut short, not made whole - this build's journal, an earlier one's -: undone as one before the
        // copies set aside are looked at below, so a stop in here does it again. One that can't all be undone: kept,
        // and with it every copy set aside in android/ - not taken below for a finished try's leftover -, next start)
        if (android) {
            bool held = false;
            for (const std::string& journal : {std::string(kLegacyReplacing), kReplacing})
                if (exists(dir + journal) && !undoJournal(dir, journal)) {
                    SDL_Log("setup: %s%s - a setup cut short - can't all be undone yet: kept, tried again next start", dir.c_str(), journal.c_str());
                    held = true;
                }
            if (held) continue;
        }
        // (a <name>.cr1.old - an earlier build's <name>.cr-setup.old - without its <name> - stopped between the two
        // renames -: put back; beside it, the replacement in place - publishDir's checked before it went in, an Android
        // try's made whole -: the leftover, gone. Before any <name>.cr1/ below: the copy an update cut short set aside is
        // the one that was in place, newer than one an older sweep left)
        for (const std::string& n : names) {
            std::string base;
            if (!ownAside(n, base) || !exists(dir + n) || (vita && !mine && trilogyName(n))) continue;
            const std::string old = dir + n, back = dir + base;
            if (!exists(back)) renamePath(old, back);
            else removeTree(old);
        }
        // (a <name>.cr1/ - a <name>.cr1.old/ put back by its last extension alone -: renamed <name> where that isn't
        // there, nor a <name>.cr1.old or .cr-setup.old above that couldn't be put back - both kept for the next start;
        // else left, logged - which of the two is the copy isn't known)
        for (const std::string& n : names) {
            std::string base;
            if (!ownStripped(dir, kind, n, base)) continue;
            if (!present(dir + base) && !present(dir + base + ownName("old")) && !present(dir + base + kLegacyOld))
                renamePath(dir + n, dir + base);
            else SDL_Log("setup: %s%s left - %s (or a copy of it set aside) is there too", dir.c_str(), n.c_str(), base.c_str());
        }
        // (the trilogy's folder set aside as vita/PCSG00457.old - the four ports' name for it there; that exact name, no
        // other <name>.old - by a run of any of them cut short between its two renames: put back where no PCSG00457 is in
        // its place. Beside one, it is left as it is: the next Vita setup's publishDir takes it, as the other ports' do)
        if (vita && mine)
            if (const std::string old = dir + "PCSG00457.old", back = dir + "PCSG00457"; isDir(old) && !present(back))
                renamePath(old, back);
    }
}

bool vitaHoldsCopy(const SetupGame& g, const std::string& folder) {
    const std::string v = withSlash(folder) + "vita/";
    if (!isDir(v)) return false;
    if (!*g.trilogyDir) return true;
    bool others = false, more = false; // (the trilogy's folder without this game in it; anything else)
    for (const std::string& n : namesIn(v)) {
        // (the dot files - .cr1.unpacked, .cr1.unpack/, any port's - and the trilogy setup's own leftovers beside its
        // folder aren't a copy; nor any port's staged copy - <name>.part, <name>.<tag>.part -, nor another's set aside -
        // its <name>.old, <name>.<tag>.old: not this port's <name>.cr1.old nor an earlier build's <name>.cr-setup.old)
        std::string base;
        if (n.empty() || n[0] == '.' || n == "PCSG00457.carried" || n == kTrilogyLock || trilogyName(n) || namedEnding(n, ".part") ||
            (namedEnding(n, ".old") && !ownAside(n, base)))
            continue;
        const std::string t = v + n + "/";
        bool own = false;
        for (const std::string& x : trilogyEntries(g.trilogyDir)) own = own || present(t + x);
        // (or a copy of this game the start reads there, as it looks - releaseFolders: the folder and those in it, not
        // the setup's .part / .old -: a flat one too, resources/cr1.psarc without a CR1/ folder or program)
        if (!own && g.vitaOk && realDir(t)) {
            own = g.vitaOk(t);
            for (const std::string& s : namesIn(t))
                own = own || (isDir(t + s) && !namedEnding(s, ".part") && !namedEnding(s, ".old") && g.vitaOk(t + s + "/"));
        }
        if (n == "PCSG00457" && realDir(t) && !own) others = true;
        else more = true;
    }
    return more || !others;
}

namespace {
// <dir>.cr1.unpacked: the files dropped in there that were dealt with ("name size" lines) - said once, not at every
// start; the same file put in again (another size) taken anew
std::string doneRecord(const std::string& dir) { return dir + ownName("unpacked"); }
std::string readDoneList(const std::string& path) {
    std::string list;
    std::error_code ec; // (only a plain file is a list: a folder in its place reads as empty on macOS's libc++, not as an error)
    if (!std::filesystem::is_regular_file(fsPath(path), ec)) return list;
    if (std::FILE* f = std::fopen(path.c_str(), "rb")) {
        char buf[4096];
        for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) list.append(buf, n);
        std::fclose(f);
    }
    return list;
}
// what to take as dealt with in `dir`: its record, and the untagged <dir>.unpacked earlier builds wrote only where this
// game's copy of that kind is in place (`inPlace`: what is dropped there isn't needed then) - any port's, that one: a
// file another port listed (not its game, or its own unpacked) may be this game's, looked at once more here. Read
// alone, never written nor removed: the other ports read it
std::string doneSoFar(const std::string& dir, bool inPlace) {
    return readDoneList(doneRecord(dir)) + (inPlace ? "\n" + readDoneList(dir + ".unpacked") : std::string());
}
std::string doneLine(const std::string& file) { return baseName(file) + " " + std::to_string(fileBytes(file)) + "\n"; }
void addDone(const std::string& dir, const std::string& lines) { // (this port's record alone, the lines added to it - replaced whole)
    if (lines.empty()) return;
    std::string why;
    if (!crstorage::replaceFile(doneRecord(dir), readDoneList(doneRecord(dir)) + lines, &why))
        SDL_Log("setup: %s not written: %s", doneRecord(dir).c_str(), why.c_str());
}
} // namespace

namespace {
// A dump's archive copied into vita/ (.zip, .rar, .7z, .vpk - an iPhone has no setup to pick one, a phone's
// copied over USB): the first not yet unpacked - vita/.cr1.unpacked lists those done (name and size) - unpacked
// into vita/.cr1.unpack/, this game's parts alone; that folder ("" none). `archive` its name
std::string unpackDroppedVitaArchive(const SetupGame& g, const std::string& v, std::string& archive, std::string& line, bool quiet) {
    if (!kArchives) return {};
    // (looked for alone where no copy of this game is in vita/ - installDroppedVita's findVitaInstall found none: the
    // untagged record not read. Not vitaHoldsCopy's test, which takes anything else there - the archive itself - for one)
    const std::string list = doneSoFar(v, false);
    int count = 0;
    std::string pick;
    char** names = SDL_GlobDirectory(v.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count && pick.empty(); ++k) {
        const std::string n = names[k], p = v + n;
        std::string lower = n;
        for (char& c : lower) c = char(std::tolower((unsigned char)c));
        if (n.empty() || n[0] == '.' || isDir(p)) continue;
        if (!(endsWith(lower, ".zip") || endsWith(lower, ".rar") || endsWith(lower, ".7z") || endsWith(lower, ".vpk"))) continue;
        SDL_PathInfo info;
        line = n + " " + std::to_string(SDL_GetPathInfo(p.c_str(), &info) ? info.size : 0) + "\n";
        if (!listed(list, line)) pick = p;
    }
    SDL_free(names);
    if (pick.empty()) return {};
    const std::string id = g.vitaId, addon = g.trilogyAddon, u = v + ownName("unpack") + "/";
    auto want = [&](const std::string& n) { // (this game's parts alone: as the setup's pick takes them)
        const std::string s = "/" + n + "/";
        if (s.find("/" + id + "/") != std::string::npos) return true;
        if (!*g.trilogyDir || s.find("/PCSG00457/") == std::string::npos) return false;
        return s.find("/addcont/") == std::string::npos || (!addon.empty() && s.find("/" + addon + "/") != std::string::npos);
    };
    if (isDir(u)) removeTree(u);
    if (!SDL_CreateDirectory(u.c_str())) return {};
    archive = baseName(pick);
    SDL_Log("setup: a Vita dump's archive %s in %s, unpacking it", archive.c_str(), v.c_str());
    std::string why;
    bool ok;
    {
        Progress bar(g.title, trf("Unpacking {0} ...", {archive}));
        ok = unpackArchive(pick, u, want, &why, [&](double x) { bar.show(x); });
    }
    if (!ok) { // (not listed: tried again next start - by a build that reads it, or after it's replaced)
        SDL_Log("setup: %s can't be unpacked: %s", archive.c_str(), why.c_str());
        note(g, trf("{0} can't be unpacked: {1}", {archive, why}), quiet);
        removeTree(u);
        return {};
    }
    return u; // (listed in .cr1.unpacked by the caller once it is installed - or isn't the game: not when it couldn't be written, tried again then)
}
} // namespace

bool installDroppedVita(const SetupGame& g, const std::string& folder, SetupResult& out, bool quiet) {
    const std::string v = withSlash(folder) + "vita/";
    if (!isDir(v)) return false;
    VitaInstall in;
    std::string unpacked, archive, line; // (a dump's archive copied in: unpacked first, gone after)
    if (!findVitaInstall(v, g, in)) { // (none; the trilogy without this game's add-on: the message where no copy is found)
        const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO); // (the progress window)
        unpacked = unpackDroppedVitaArchive(g, v, archive, line, quiet);
        if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
        if (unpacked.empty()) return false;
        if (!findVitaInstall(unpacked, g, in)) {
            note(g, trf("{0} holds no {1} ({2}) as the port reads it.", {archive, g.title, g.vitaId}), quiet);
            removeTree(unpacked);
            addDone(v, line); // (once: not the game - said once, not at every start)
            return false;
        }
    }
    struct Gone { // (the unpacked archive's folder: removed however this ends)
        std::string dir;
        ~Gone() { if (!dir.empty() && isDir(dir)) removeTree(dir); }
    } gone{unpacked};
    if (!encryptedVita(in.root) && (in.addon.empty() || !encryptedVita(in.addon))) { // (installed, or put there decrypted: read as it is)
        // (read where it is only where the game's files are in it: the Prequel Trilogy's decrypted app/ and addcont/
        // copied in as they come keep the game's data in the add-on, which no start looks in - copied together into
        // vita/PCSG00457/ as the setup's pick is, CR1-U #10)
        const bool readable = g.vitaOk(in.root) || (in.trilogy && g.vitaOk(in.root + g.trilogyDir + "/"));
        if (unpacked.empty() && readable) return false;
        // (an archive of the game decrypted already - Vita3K's ux0/app/<id>: copied in as the setup's pick is)
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO); // (the progress window, the messages)
    SDL_Log("setup: a Vita dump in %s, decrypting it into %s", in.root.c_str(), v.c_str());
    std::string dest, why;
    bool notGame = false;
    const int got = installVita(g, in, withSlash(folder), dest, why, notGame);
    // (installed, or not usable; one that couldn't be written - or another port's trilogy setup there now -: tried again next start)
    if (!line.empty() && (got > 0 || (got < 0 && notGame))) addDone(v, line);
    auto say = [&](const std::string& text) { note(g, text, quiet); };
    if (got > 0) {
        out.vita = dest;
        if (!archive.empty())
            say(trf("The Vita release is unpacked and decrypted into {0}.", {v + (in.trilogy ? "PCSG00457" : g.vitaId) + "/"}) + "\n\n" +
                trf("{0} isn't needed any more - delete it to get the space back.", {archive}));
        else if (withSlash(in.root) != withSlash(v + (in.trilogy ? "PCSG00457" : g.vitaId)))
            say(trf("The Vita release is decrypted into {0}.", {v + (in.trilogy ? "PCSG00457" : g.vitaId) + "/"}) + "\n\n" +
                (in.addon.empty() ? trf("The dump you copied in ({0}) isn't needed any more - delete it to get the space back.", {in.root})
                                  : trf("The dump you copied in ({0} and {1}) isn't needed any more - delete it to get the space back.", {in.root, in.addon})));
    } else if (notGame && !why.empty()) {
        say(trf("The Vita dump in {0} can't be decrypted: {1}", {in.root, why}));
    } else if (notGame && in.trilogy && in.addon.empty()) {
        say(trf("The Prequel Trilogy keeps {0}'s data in its add-on (addcont/PCSG00457/{1}), and it isn't beside {2} - copy the dump's addcont folder in "
                "too, beside its app folder.",
                {g.title, g.trilogyAddon, in.root}));
    } else if (notGame) {
        say(trf("{0} isn't {1}'s Vita release as the port reads it.", {in.root, g.title}));
    } else if (why == trilogyBusy()) {
        say(why); // (another port's setup in the trilogy's folder now: tried again at the next start)
    } else {
        say(trf("The Vita dump can't be decrypted into {0} - it can't be written there.", {v}));
    }
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return got > 0;
}

std::function<void(const std::string&, double)> progressWindow(const SetupGame& g, const std::string& what) {
    // (opened at the first call - nothing to do, no window -, closed with the last copy of the function)
    auto bar = std::make_shared<std::unique_ptr<Progress>>();
    auto shown = std::make_shared<std::string>();
    return [g, what, bar, shown](const std::string& item, double f) {
        // (a scripted setup - CRU_SETUP_ANSWERS, importCopy's - hands the bar's own steps back here: not again)
        static bool inside = false;
        if (inside) return;
        struct Inside {
            Inside() { inside = true; }
            ~Inside() { inside = false; }
        } in;
        if (!*bar) {
            SDL_InitSubSystem(SDL_INIT_VIDEO); // (before the game's window: SDL may not be up yet)
            *bar = std::make_unique<Progress>(g.title, what);
        }
        if (item != *shown) { // (each item named: logged, and on the bar)
            *shown = item;
            SDL_Log("setup: %s %s", what.c_str(), item.c_str());
            (*bar)->label = what + " " + item;
            (*bar)->show(f, true);
        } else
            (*bar)->show(f);
    };
}

bool installDroppedIpa(const SetupGame& g, const std::string& folder, bool quiet) {
    const std::string t = withSlash(folder) + "ios/";
    if (!isDir(t)) return false;
    // each .ipa there unpacked once - ios/.cr1.unpacked lists those done (name and size) -, not where an
    // unpacked .app the game reads is there already (put in by hand, or the setup's)
    std::vector<std::string> ipas;
    bool haveApp = false;
    int count = 0;
    char** names = SDL_GlobDirectory(t.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) {
        const std::string n = names[k], p = t + n;
        if (n.empty() || n[0] == '.') continue;
        if (isDir(p)) {
            if (endsWith(n, ".app") && (!g.iosOk || g.iosOk(p))) haveApp = true;
            continue;
        }
        if (endsWith(lowered(n), ".ipa")) ipas.push_back(p);
    }
    SDL_free(names);
    const std::string list = doneSoFar(t, haveApp);
    ipas.erase(std::remove_if(ipas.begin(), ipas.end(), [&](const std::string& p) { return listed(list, doneLine(p)); }), ipas.end());
    std::string added;
    if (ipas.empty() || haveApp) {
        if (!ipas.empty()) SDL_Log("setup: %s in %s left - an unpacked .app is there already", baseName(ipas.front()).c_str(), t.c_str());
        return false;
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    bool any = false;
    for (const std::string& ipa : ipas) {
        SDL_Log("setup: %s in %s, unpacking it", baseName(ipa).c_str(), t.c_str());
        std::string app, why;
        bool ok;
        lastFailed() = Failed::Other; // (what this one's failure is, not an earlier's)
        {
            Progress bar(g.title, trf("Unpacking {0} ...", {baseName(ipa)}));
            ok = unpackIpa(ipa, t, app, &why, [&](double v) { bar.show(v); }, g.iosOk); // (another app's .ipa: not put in place)
        }
        const bool unwritten = !ok && lastFailed() == Failed::CantBeWritten; // (ios/ can't be written: tried again next start, not listed)
        if (!ok && lastFailed() == Failed::NotInIt) why = trf("it isn't {0}'s iOS release", {g.title});
        if (!ok) note(g, trf("{0} can't be unpacked: {1}", {baseName(ipa), why}), quiet);
        else note(g, trf("{0} is unpacked into {1} - the .ipa isn't needed any more: delete it to get the space back.", {baseName(ipa), app}), quiet);
        any = any || ok;
        if (!unwritten) added += doneLine(ipa); // (listed either way: said once, not at every start)
        if (ok) break; // (one release is the game)
    }
    addDone(t, added);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return any;
}

bool installDroppedAndroid(const SetupGame& g, const std::string& folder, bool quiet) {
    const std::string a = withSlash(folder) + "android/";
    if (!isDir(a)) return false;
    // each .xapk / .apks / .zip there unpacked once - android/.cr1.unpacked lists those done -, not where
    // the release the game reads is there already (its OBB and APK, put in by hand or unpacked before)
    std::vector<std::string> bundles;
    int count = 0;
    char** names = SDL_GlobDirectory(a.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) {
        const std::string n = names[k], p = a + n;
        if (!n.empty() && n[0] != '.' && !isDir(p) && androidBundle(n)) bundles.push_back(p);
    }
    SDL_free(names);
    if (bundles.empty()) return false;
    const bool inPlace = g.androidOk && g.androidOk(a);
    const std::string list = doneSoFar(a, inPlace);
    bundles.erase(std::remove_if(bundles.begin(), bundles.end(), [&](const std::string& p) { return listed(list, doneLine(p)); }), bundles.end());
    if (bundles.empty()) return false;
    if (inPlace) {
        SDL_Log("setup: %s in %s left - the Android release is there already", baseName(bundles.front()).c_str(), a.c_str());
        return false;
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    bool any = false;
    std::string added;
    for (const std::string& b : bundles) {
        SDL_Log("setup: %s in %s, unpacking it", baseName(b).c_str(), a.c_str());
        std::vector<std::string> made, kept;
        std::string why;
        bool ok, other = false;
        lastFailed() = Failed::Other; // (what this one's failure is, not an earlier's)
        {
            Progress bar(g.title, trf("Unpacking {0} ...", {baseName(b)}));
            ok = unbundleAndroid(g, b, a, made, kept, &why, [&](double v) { bar.show(v); }, nullptr, true, &other);
        }
        if (ok && !dropKept(a, kept)) // (android/.cr1.replacing can't be removed: not committed - undone below, tried again next start)
            ok = fail(&why, trf("{0}: can't be written", {a + kReplacing}), Failed::CantBeWritten);
        const bool whole = ok && (!g.androidOk || g.androidOk(a));
        const bool unwritten = !ok && lastFailed() == Failed::CantBeWritten; // (android/ can't be written: tried again next start, not listed)
        if (!ok) undoAndroid(a, made, kept);
        if (!ok) {
            // (another game's bundle - another port's, in a shared android/ -, any zip lying there: logged alone, listed)
            other = other || (endsWith(lowered(b), ".zip") && lastFailed() == Failed::NotInIt);
            note(g, trf("{0} can't be unpacked: {1}", {baseName(b), why}), quiet || other);
        } else if (whole) {
            note(g, trf("{0} is unpacked into {1} - the {0} isn't needed any more: delete it to get the space back.", {baseName(b), a}), quiet);
        } else { // (an .apks: its OBB lies beside it - kept, found once the OBB is put in)
            note(g, trf("{0} is unpacked into {1}, but {2}'s {3} isn't there - put it in {1} too.", {baseName(b), a, g.title, g.obbHint}), quiet);
        }
        any = any || whole;
        if (!unwritten) added += doneLine(b); // (listed either way: said once, not at every start)
        if (whole) break; // (one release is the game)
    }
    addDone(a, added);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return any;
}

bool installDroppedPatch(const SetupGame& g, const std::string& folder, bool quiet) {
    if (!g.patchOk) return false;
    const std::string t = withSlash(folder) + "translation/";
    if (!isDir(t)) return false;
    // each .rar / .zip / .7z there unpacked once - translation/.cr1.unpacked lists those done (name and
    // size): the English one's and the Spanish one's both, one dropped in after the other too
    std::vector<std::string> archives;
    int count = 0;
    char** names = SDL_GlobDirectory(t.c_str(), "*", 0, &count);
    for (int k = 0; names && k < count; ++k) {
        const std::string n = names[k], p = t + n;
        if (n.empty() || n[0] == '.' || isDir(p)) continue;
        if (endsWith(n, ".rar") || endsWith(n, ".zip") || endsWith(n, ".7z")) archives.push_back(p);
    }
    SDL_free(names);
    if (archives.empty()) return false;
    bool inPlace = false; // (a translation of this game's there already - not any port's staged or set-aside copy)
    for (const std::string& n : namesIn(t))
        inPlace = inPlace || (!leftoverFolder(n) && isDir(t + n) && g.patchOk(t + n + "/")); // (nor a <name>.cr1/ kept beside its <name>/)
    const std::string list = doneSoFar(t, inPlace);
    archives.erase(std::remove_if(archives.begin(), archives.end(), [&](const std::string& p) { return listed(list, doneLine(p)); }), archives.end());
    if (archives.empty()) return false;
    if (!kArchives) {
        note(g, trf("{0} can't be opened by this build - unpack it into {1} first.", {baseName(archives.front()), t}), quiet);
        return false;
    }
    const bool video = SDL_InitSubSystem(SDL_INIT_VIDEO);
    bool any = false;
    std::string added;
    for (const std::string& archive : archives) {
        SDL_Log("setup: the fan translation's %s in %s, unpacking it", baseName(archive).c_str(), t.c_str());
        std::string why, got;
        lastFailed() = Failed::Other; // (what this one's failure is, not an earlier's)
        {
            Progress bar(g.title, tr("Unpacking the fan translation ..."));
            got = unpackPatch(g, archive, t, &why, [&](double v) { bar.show(v); });
        }
        const bool unwritten = got.empty() && lastFailed() == Failed::CantBeWritten; // (translation/ can't be written: tried again next start, not listed)
        if (got.empty()) note(g, trf("{0} can't be unpacked: {1}", {baseName(archive), why}), quiet);
        else note(g, trf("The fan translation is unpacked into {0} - {1} isn't needed any more: delete it to get the space back.", {got, baseName(archive)}), quiet);
        any = any || !got.empty();
        if (!unwritten) added += doneLine(archive); // (listed either way: said once, not at every start)
    }
    addDone(t, added);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    return any;
}

} // namespace cr
