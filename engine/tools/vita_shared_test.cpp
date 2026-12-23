// The Prequel Trilogy's vita/PCSG00457/ shared with the other ports (one game folder: an AppImage's, /Applications):
// a CR1 Vita setup keeps CRO-U's, CR2-U's and CR3-U's folders and programs there, a copy that doesn't read leaves the
// one there before as it was, a setup cut short - this port's or another's - gives the carried parts back (as its
// PCSG00457.carried lists them, nothing else), the copy set aside as PCSG00457.old (the four ports' name there) is put
// back, and a PCSG00457/ without CR1 in it isn't taken for CR1's copy; all of it under vita/PCSG00457.lock, the four
// ports' shared lock - another port's setup holding it, a setup refuses and a recovery leaves its .part and list; the
// start's sweep and the records of files dropped in touch CR1's own names alone (setup.hpp), never the other ports'.
// Synthetic files alone, in a temp folder; the setup answered as importCopy answers it (no windows). From CRO-U's
// tools/vita_shared_test.cpp
#include "platform/paths.hpp"
#include "platform/setup.hpp"

#include <SDL3/SDL.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {
// a zip of `files` (name, contents), stored - as an .apks / .xapk is one
std::string zipOf(const std::vector<std::pair<std::string, std::string>>& files) {
    const auto crc32 = [](const std::string& d) {
        uint32_t c = 0xffffffffu;
        for (unsigned char b : d) {
            c ^= b;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        }
        return ~c;
    };
    std::string out, dir;
    const auto le = [](std::string& s, uint32_t v, int n) {
        for (int k = 0; k < n; ++k) s += char((v >> (8 * k)) & 0xff);
    };
    for (const auto& [name, data] : files) {
        const uint32_t at = uint32_t(out.size()), crc = crc32(data), size = uint32_t(data.size());
        le(out, 0x04034b50, 4), le(out, 20, 2), le(out, 0, 2), le(out, 0, 2), le(out, 0, 4), le(out, crc, 4), le(out, size, 4), le(out, size, 4);
        le(out, uint32_t(name.size()), 2), le(out, 0, 2), out += name + data;
        le(dir, 0x02014b50, 4), le(dir, 20, 2), le(dir, 20, 2), le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 4), le(dir, crc, 4), le(dir, size, 4);
        le(dir, size, 4), le(dir, uint32_t(name.size()), 2), le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 4), le(dir, at, 4);
        dir += name;
    }
    const uint32_t at = uint32_t(out.size());
    out += dir;
    le(out, 0x06054b50, 4), le(out, 0, 2), le(out, 0, 2), le(out, uint32_t(files.size()), 2), le(out, uint32_t(files.size()), 2);
    le(out, uint32_t(dir.size()), 4), le(out, at, 4), le(out, 0, 2);
    return out;
}
// an APK (a zip) whose AndroidManifest.xml - binary XML, its string pool's UTF-16 strings - names `package`
std::string apkOf(const std::string& package) {
    std::string xml("\x03\x00\x08\x00\x01\x00\x1c\x00", 8);
    xml += char(package.size()), xml += '\0';
    for (char c : package) xml += c, xml += '\0';
    xml += std::string("\0\0\x00\x01", 4);
    return zipOf({{"AndroidManifest.xml", xml}, {"classes.dex", "dex"}});
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    int problems = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) ++problems, std::printf("vita shared FAILED: %s\n", what);
    };
    std::error_code ec;
    // (a folder of this run's own: SDL_GetTicksNS() is a few ns at a first call, 0 on Windows - one cr1-vita-shared-0 every
    // run there, an earlier run's leftovers in it where its removal at the end failed)
    const fs::path root = fs::temp_directory_path() / ("cr1-vita-shared-" + std::to_string(std::random_device{}()) + "-" +
                                                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::remove_all(root, ec);
    const std::string game = (root / "game").u8string() + "/", v = game + "vita/", t = v + "PCSG00457/";
    const auto put = [&](const std::string& path) { // (by the path as the filesystem takes it: a UTF-8 temp folder on Windows)
        fs::create_directories(fs::u8path(path).parent_path(), ec);
        std::ofstream f(fs::u8path(path), std::ios::binary);
        f << 'x';
        if (!f) ++problems, std::printf("vita shared FAILED: fixture %s not written\n", path.c_str());
    };
    const auto has = [](const std::string& path) {
        std::error_code e;
        return fs::exists(fs::symlink_status(fs::u8path(path), e));
    };
    cr::SetupGame g; // (CR1-U's, as main.cpp's crSetupGame: the Vita copy alone)
    g.title = "Chaos Rings", g.port = "CR1:U", g.vitaId = "PCSG00497", g.trilogyDir = "CR1", g.trilogyAddon = "DIESEL1000ADDCON";
    g.iosOk = g.androidOk = [](const std::string&) { return false; };
    g.vitaOk = [](const std::string& p) {
        for (const char* rel : {"CR1/resources/cr1.psarc", "resources/cr1.psarc", "cr1.psarc"})
            if (SDL_GetPathInfo((p + rel).c_str(), nullptr)) return true;
        return false;
    };
    auto importInto = [&](const std::string& dump, const std::string& folder) {
        cr::SetupResult out;
        std::string why;
        bool notACopy = false;
        const bool ok = cr::importCopy(g, dump, folder, out, why, notACopy, {});
        if (!ok) // (said whether refused on purpose or not: a check failing after it has the reason - setup's log has a
                 // rename's or a copy's own, the system's words)
            std::printf("vita shared: the setup from %s into %s refused (%s; SDL's last error: %s)\n", dump.c_str(), folder.c_str(),
                        why.empty() ? "no reason given" : why.c_str(), SDL_GetError());
        return ok ? out.vita : std::string();
    };
    auto import = [&](const std::string& dump) { return importInto(dump, game); };
    const auto listed = [&](const char* entries) { // (the carry's list, as a setup writes it before its first move)
        std::ofstream f(fs::u8path(v + "PCSG00457.carried"), std::ios::binary);
        f << entries;
    };
    const auto others = [&] {
        return has(t + "CRO/marker.txt") && has(t + "CRO.self") && has(t + "CRO.elf") && has(t + "CR2/marker.txt") && has(t + "CR3.self");
    };
    // the other ports' copies, and CR1's older one, in the shared trilogy folder
    for (const char* f : {"CRO/marker.txt", "CRO.self", "CRO.elf", "CR2/marker.txt", "CR3.self", "CR1/old.txt", "sce_sys/old.txt"}) put(t + f);
    // a decrypted trilogy dump: CR1 with other games in it too
    const std::string dump = (root / "dump").u8string() + "/", d = dump + "app/PCSG00457/";
    for (const char* f : {"CR1/resources/cr1.psarc", "CR1.self", "CRO/dump.txt", "CR2.elf", "sce_sys/param.sfo"}) put(d + f);
    check(import(dump) == t + "CR1/", "the Vita setup from the dump, this game's folder in the trilogy's");
    check(has(t + "CR1/resources/cr1.psarc") && !has(t + "CR1/old.txt"), "CR1's own copy replaced");
    check(others(), "CRO's, CR2's and CR3's folders and programs kept");
    check(!has(t + "CRO/dump.txt") && !has(t + "CR2.elf"), "the dump's other games not copied in");
    check(!has(v + "PCSG00457.part") && !has(v + "PCSG00457.old") && !has(v + "PCSG00457.cr-setup.old"), "nothing staged left");
    check(!has(v + "PCSG00457.carried") && !cr::setupCutShort(g, game), "no list left, nothing to put right");
    // a copy that doesn't read (CR1's folder without its data; the add-on found beside it): the one there kept
    const std::string bad = (root / "bad").u8string() + "/";
    put(bad + "app/PCSG00457/CR1/broken.txt"), put(bad + "addcont/PCSG00457/DIESEL1000ADDCON/CR1/more.txt");
    check(import(bad).empty(), "a copy that doesn't read refused");
    check(has(t + "CR1/resources/cr1.psarc") && !has(t + "CR1/broken.txt") && others(), "the copy there before kept, the others too");
    check(!has(v + "PCSG00457.part") && !has(v + "PCSG00457.old"), "nothing staged left after the refusal");
    // a setup cut short with the others carried into its staged copy: put back by the start's recovery (sweepLeftovers)
    fs::create_directories(fs::u8path(v + "PCSG00457.part/CR1"), ec);
    listed("CRO\n"), fs::rename(fs::u8path(t + "CRO"), fs::u8path(v + "PCSG00457.part/CRO"), ec);
    check(cr::setupCutShort(g, game), "a carried .part is something to put right");
    cr::sweepLeftovers(g, game);
    check(has(t + "CRO/marker.txt") && !has(v + "PCSG00457.part"), "carried parts put back, the .part swept after");
    check(!has(v + "PCSG00457.carried"), "the carry's list gone once they are back");
    // ... and by the next setup itself, before it sweeps the .part
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CR2\n"), fs::rename(fs::u8path(t + "CR2"), fs::u8path(v + "PCSG00457.part/CR2"), ec);
    check(import(dump) == t + "CR1/" && others(), "the next setup puts them back first");
    check(!has(v + "PCSG00457.carried"), "no list left after a setup");
    // a .part holding more than its list names (that run's own staged entries): only the listed go back, the rest
    // dropped with it
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CR3.self\n"), fs::rename(fs::u8path(t + "CR3.self"), fs::u8path(v + "PCSG00457.part/CR3.self"), ec);
    fs::create_directories(fs::u8path(v + "PCSG00457.part/CR2"), ec); // (unlisted: that run's own, dropped)
    put(v + "PCSG00457.part/CR2/staged.txt");
    put(v + "PCSG00457.part/CR3.elf"); // (unlisted too)
    cr::sweepLeftovers(g, game);
    check(has(t + "CR3.self") && !has(t + "CR3.elf") && !has(t + "CR2/staged.txt") && !has(v + "PCSG00457.part"), "only the listed parts back");
    // cut short between publishDir's two renames: the copy there aside as PCSG00457.old, the others in the .part -
    // put back by the recovery, the copy set aside first given the carried parts, then put in place
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CRO.self\n"), fs::rename(fs::u8path(t + "CRO.self"), fs::u8path(v + "PCSG00457.part/CRO.self"), ec);
    fs::rename(fs::u8path(t), fs::u8path(v + "PCSG00457.old"), ec);
    check(cr::setupCutShort(g, game), "a copy set aside as PCSG00457.old is something to put right");
    cr::sweepLeftovers(g, game);
    check(others() && has(t + "CR1/resources/cr1.psarc") && !has(v + "PCSG00457.old") && !has(v + "PCSG00457.part"),
          "the recovery puts the carried parts and the copy set aside back");
    // ... and the same put right by the next setup itself (no recovery first)
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CR3.self\n"), fs::rename(fs::u8path(t + "CR3.self"), fs::u8path(v + "PCSG00457.part/CR3.self"), ec);
    fs::rename(fs::u8path(t), fs::u8path(v + "PCSG00457.old"), ec);
    check(import(dump) == t + "CR1/" && others() && !has(v + "PCSG00457.old"), "the copy set aside put back, then replaced");
    // an earlier CR1-U's name for it, PCSG00457.cr-setup.old: put back as well
    fs::rename(fs::u8path(t), fs::u8path(v + "PCSG00457.cr-setup.old"), ec);
    check(import(dump) == t + "CR1/" && others() && !has(v + "PCSG00457.cr-setup.old"), "an earlier CR1-U's set-aside copy put back, then replaced");
    // PCSG00457.old beside its PCSG00457/ (another port's finished run, or the player's): the recovery leaves it; no other
    // <name>.old in vita/ is the setup's
    put(v + "PCSG00457.old/keep.txt"), put(v + "mine.old/keep.txt");
    check(!cr::setupCutShort(g, game), "a PCSG00457.old beside its folder, a player's .old: nothing to put right");
    cr::sweepLeftovers(g, game);
    check(has(v + "PCSG00457.old/keep.txt") && has(v + "mine.old/keep.txt") && !has(v + "mine") && others(),
          "neither touched by the recovery (a player's mine.old not put back as mine)");
    fs::remove_all(fs::u8path(v + "mine.old"), ec), fs::remove_all(fs::u8path(v + "PCSG00457.old"), ec);
    // another port's setup cut short - CR1's parts carried into its staged copy, its new CRO beside them - and CR1-U's
    // recovery running first: every carried part goes back, CR1's own too (it would go with the .part)
    fs::create_directories(fs::u8path(v + "PCSG00457.part/CRO/resources"), ec);
    put(v + "PCSG00457.part/CRO/resources/cro.psarc");
    listed("CR1\nCR1.self\n");
    fs::rename(fs::u8path(t + "CR1"), fs::u8path(v + "PCSG00457.part/CR1"), ec);
    fs::rename(fs::u8path(t + "CR1.self"), fs::u8path(v + "PCSG00457.part/CR1.self"), ec);
    cr::sweepLeftovers(g, game);
    check(has(t + "CR1/resources/cr1.psarc") && has(t + "CR1.self") && others() && !has(t + "CRO/resources/cro.psarc"),
          "another port's carry of CR1 put back by CR1-U's recovery");
    // cut short before any carry (mid-copy): no list - its staged copy, partial perhaps, is never put in place, even
    // where that game has none (CR2 here, as CR2-U's first setup would leave it)
    put(v + "PCSG00457.part/CR2.self"); // (CR2's own program, staged - none in place yet)
    fs::remove(fs::u8path(t + "CR3.self"), ec);
    put(v + "PCSG00457.part/CR3.self");
    cr::sweepLeftovers(g, game);
    check(!has(t + "CR2.self") && !has(t + "CR3.self") && !has(v + "PCSG00457.part"), "an unlisted staged copy left out of place");
    put(t + "CR3.self");
    // a list an earlier run couldn't remove, and a setup with nothing to carry: that list gone before it runs on
    {
        const std::string solo = (root / "solo").u8string() + "/", sv = solo + "vita/";
        put(sv + "PCSG00457.carried");
        importInto(dump, solo);
        check(!has(sv + "PCSG00457.carried"), "a stale list cleared by a setup with nothing to carry");
    }
    // a list there that can't be read (a folder in its place here; a file without read access alike): what it named
    // unknown, so neither the recovery nor the next setup drops the .part - the only copy of a game carried into it -,
    // the list kept too; once it reads, put back as any
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    fs::rename(fs::u8path(t + "CRO"), fs::u8path(v + "PCSG00457.part/CRO"), ec);
    fs::create_directories(fs::u8path(v + "PCSG00457.carried/x"), ec);
    check(cr::setupCutShort(g, game), "an unreadable list is something to put right");
    cr::sweepLeftovers(g, game);
    check(has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried") && !has(t + "CRO"),
          "an unreadable list: the recovery keeps the .part and the list");
    check(import(dump).empty() && has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried"),
          "an unreadable list: the next setup stops, the .part and the list kept");
    fs::remove_all(fs::u8path(v + "PCSG00457.carried"), ec), listed("CRO\n");
    cr::sweepLeftovers(g, game);
    check(others() && !has(v + "PCSG00457.part") && !has(v + "PCSG00457.carried"), "the list readable again: put back");
    // a list left with no staged copy (stale): gone with the recovery
    listed("CRO\n");
    check(cr::setupCutShort(g, game), "a list left is something to put right");
    cr::sweepLeftovers(g, game);
    check(!has(v + "PCSG00457.carried") && others(), "a stale list removed, nothing moved");
    // another port's setup in the shared folder now - its vita/PCSG00457.lock held (a second open of it here: flock is
    // per open) -: its .part and list no leftovers. A trilogy setup refuses, PCSG00457/ as it was; the recovery leaves
    // the .part and the list; once the lock is let go, both go on
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CRO\n"), fs::rename(fs::u8path(t + "CRO"), fs::u8path(v + "PCSG00457.part/CRO"), ec);
    put(t + "CR1/before.txt");
    {
        const cr::FileLock busy(v + "PCSG00457.lock");
        check(busy.held && !busy.busy, "the shared folder's lock taken");
        check(cr::FileLock(v + "PCSG00457.lock").busy, "a second take of it: busy");
        check(import(dump).empty(), "no trilogy setup while another port's runs");
        check(has(t + "CR1/before.txt") && has(t + "CR1/resources/cr1.psarc") && !has(t + "CRO") && has(t + "CR2/marker.txt") &&
                  has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried"),
              "the refused setup: PCSG00457/, the .part and the list untouched");
        cr::sweepLeftovers(g, game);
        check(has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried") && !has(t + "CRO"),
              "the recovery leaves a running setup's .part and list");
    }
    check(cr::setupCutShort(g, game), "once let go: still something to put right");
    cr::sweepLeftovers(g, game);
    check(others() && !has(v + "PCSG00457.part") && !has(v + "PCSG00457.carried"), "once let go: recovered");
    check(import(dump) == t + "CR1/" && others() && !has(t + "CR1/before.txt"), "once let go: set up");
    check(has(v + "PCSG00457.lock") && !cr::setupCutShort(g, game) && cr::vitaHoldsCopy(g, game),
          "the lock file left beside it is no leftover to put right");
    // whose copy vita/ holds
    const std::string other = (root / "other").u8string() + "/";
    check(!cr::vitaHoldsCopy(g, other), "no vita/: none");
    put(other + "vita/PCSG00457/CRO/marker.txt"), put(other + "vita/.unpacked"), put(other + "vita/PCSG00457.carried");
    put(other + "vita/PCSG00457.lock");
    put(other + "vita/PCSG00457.old/CRO/marker.txt");
    check(!cr::vitaHoldsCopy(g, other), "the other games' trilogy folder isn't CR1's copy (nor the setup's leftovers beside it)");
    put(other + "vita/PCSG00457/CR1.self");
    check(cr::vitaHoldsCopy(g, other), "with CR1's program in it, it is");
    fs::remove(fs::u8path(other + "vita/PCSG00457/CR1.self"), ec), put(other + "vita/PCSG00497/eboot.bin");
    check(cr::vitaHoldsCopy(g, other), "CR1's own release beside it");
    check(cr::vitaHoldsCopy(g, game), "this game's copy");
    fs::remove_all(fs::u8path(other + "vita/PCSG00497"), ec);
    put(other + "vita/PCSG00502.part/eboot.bin"), put(other + "vita/PCSG00502.cr3.old/eboot.bin"), put(other + "vita/PCSG00499.old/eboot.bin");
    check(!cr::vitaHoldsCopy(g, other), "another port's staged or set-aside copy isn't CR1's");
    put(other + "vita/PCSG00497.cr1.part/eboot.bin");
    check(!cr::vitaHoldsCopy(g, other), "nor CR1's own staged one");
    put(other + "vita/PCSG00497.cr1.old/eboot.bin");
    check(cr::vitaHoldsCopy(g, other), "CR1's copy set aside is");
    fs::remove_all(fs::u8path(other + "vita/PCSG00497.cr1.old"), ec), put(other + "vita/PCSG00497.cr-setup.old/eboot.bin");
    check(cr::vitaHoldsCopy(g, other), "an earlier build's set aside is too");
    // a flat copy of CR1 in the trilogy's folder (resources/cr1.psarc, no CR1/ or program) - read by a start, as the
    // other places the start looks in there are -; the other games' data alone, or a cr1.psarc in a .part, still not
    {
        const std::string flat = (root / "flat").u8string() + "/", ft = flat + "vita/PCSG00457/";
        put(ft + "CRO/resources/cro.psarc"), put(ft + "resources/cro.psarc"), put(ft + "CR2.self");
        put(ft + "sce_sys/param.sfo"), put(ft + "staged.part/resources/cr1.psarc"), put(ft + "kept.old/cr1.psarc");
        check(!cr::vitaHoldsCopy(g, flat), "the other games' data (and a cr1.psarc in a .part or .old) isn't CR1's copy");
        put(ft + "resources/cr1.psarc");
        check(cr::vitaHoldsCopy(g, flat), "a flat resources/cr1.psarc is CR1's copy");
        fs::remove(fs::u8path(ft + "resources/cr1.psarc"), ec), put(ft + "cr1.psarc");
        check(cr::vitaHoldsCopy(g, flat), "a cr1.psarc at the top is CR1's copy");
        fs::remove(fs::u8path(ft + "cr1.psarc"), ec), put(ft + "PCSG00497/resources/cr1.psarc");
        check(cr::vitaHoldsCopy(g, flat), "a copy one folder down is CR1's copy (the start looks there)");
    }
    const auto text = [](const std::string& path) {
        std::ifstream f(fs::u8path(path), std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const auto write = [&](const std::string& path, const std::string& body) {
        fs::create_directories(fs::u8path(path).parent_path(), ec);
        std::ofstream(fs::u8path(path), std::ios::binary) << body;
    };

    // the start's sweep (setup.hpp's names) in a game folder the other ports share: their leftovers - and an earlier
    // build's untagged ones that could be theirs - left as they are; CR1's own, tagged or of a name only CR1's, cleaned
    {
        g.iosApps = {"ChaosRingsHD.app", "ChaosRings.app"}, g.package = "com.square_enix.chaosrings.googleplay";
        const std::string s = (root / "swept").u8string() + "/";
        const std::string obb = "main.100.com.square_enix.chaosrings.googleplay.obb";
        const char* const theirs[] = {".picked/picked1.ipa", ".cro.picked/x", "ios/ChaosRingsOmegaHDeng.app.part/x", "ios/ChaosRings2enHD.app.part/x",
                                      "ios/ChaosRingsOmegaHDeng.app.cro.part/x", "ios/ChaosRings.app.old/x", "ios/.unpacked", "android/base.apk.part",
                                      "android/base.apk.old", "android/main.110.com.square_enix.chaosringsomega.googleplay.obb.part",
                                      "android/main.1.com.square_enix.chaosrings2.obb.cr2.part", "android/x.apk.cro.old", "android/.cro.replacing",
                                      "android/main.1.com.square_enix.chaosrings.googleplay2.obb.part", "android/com.square_enix.chaosrings.googleplay_hd.apk.part",
                                      "android/org.com.square_enix.chaosrings.googleplay.apk.part", "android/com.square_enix.chaosrings.googleplay.demo.apk.part",
                                      "android/main.1.com.square_enix.chaosrings.googleplay.demo.obb.part",
                                      "vita/.unpack/x", "vita/.addon.part/x", "vita/.cro.addon.part/x", "vita/.unpacked", "vita/PCSG00502.part/x",
                                      "vita/PCSG00502.old/x", "vita/PCSG00499.cro.old/x", "vita/PCSG00502.cr3.old/x", "translation/ru.part/x",
                                      "translation/ru.old/x", "translation/.unpack/x", "translation/.cro.unpack/x", "translation/.unpacked",
                                      "translation/PCSG00502.cr3.part/x"};
        for (const char* f : theirs) put(s + f);
        const std::string mineDirs[] = {".cr1.picked", "ios/ChaosRingsHD.app.cr1.part", "ios/ChaosRingsHD.app.part", "ios/ChaosRings.app.part",
                                        "vita/.cr1.unpack", "vita/.cr1.addon.part", "vita/PCSG00497.cr1.part", "vita/PCSG00497.part",
                                        "translation/.cr1.unpack", "translation/ru.cr1.part", "translation/PCSG00497.part"};
        for (const std::string& f : mineDirs) put(s + f + "/x");
        const std::string mineFiles[] = {"android/" + obb + ".cr1.part", "android/com.square_enix.chaosrings.googleplay.apk.part", "android/base.apk.cr1.part",
                                         "android/" + obb + ".part"};
        for (const std::string& f : mineFiles) put(s + f);
        // (set aside: put back where nothing took the place - a folder, android/'s file -, else gone; an earlier build's
        // <name>.cr-setup.old the same)
        put(s + "vita/PCSG00497.cr1.old/eboot.bin"), put(s + "translation/ru/new.txt"), put(s + "translation/ru.cr1.old/old.txt");
        put(s + "android/" + obb + ".cr1.old"), put(s + "ios/ChaosRingsHD.app.cr-setup.old/old.txt");
        put(s + "translation/PCSG00497/new.txt"), put(s + "translation/PCSG00497.cr-setup.old/old.txt");
        put(s + "vita/.cr1.unpacked"), put(s + "ios/.cr1.unpacked"); // (records: kept)
        check(cr::setupCutShort(g, s), "CR1's leftovers are something to put right");
        cr::sweepLeftovers(g, s);
        bool kept = true;
        for (const char* f : theirs)
            if (!has(s + f)) kept = false, std::printf("vita shared: %s swept\n", f);
        check(kept, "the other ports' leftovers, and untagged ones that could be theirs, kept");
        bool gone = true;
        for (const std::string& f : mineDirs) gone = gone && !has(s + f);
        for (const std::string& f : mineFiles) gone = gone && !has(s + f);
        check(gone, "CR1's own leftovers swept, tagged and an earlier build's of CR1's names");
        check(has(s + "vita/PCSG00497/eboot.bin") && !has(s + "vita/PCSG00497.cr1.old"), "CR1's copy set aside put back");
        check(has(s + "translation/ru/new.txt") && !has(s + "translation/ru/old.txt") && !has(s + "translation/ru.cr1.old"),
              "one set aside beside its new copy gone");
        check(has(s + "android/" + obb) && !has(s + "android/" + obb + ".cr1.old"), "android/'s file set aside put back");
        check(has(s + "ios/ChaosRingsHD.app/old.txt") && !has(s + "ios/ChaosRingsHD.app.cr-setup.old"), "an earlier build's .cr-setup.old put back");
        check(has(s + "translation/PCSG00497/new.txt") && !has(s + "translation/PCSG00497.cr-setup.old"), "an earlier build's .cr-setup.old beside its copy gone");
        check(!has(s + "vita/PCSG00499") && !has(s + "vita/PCSG00502"), "another port's set-aside copies not put back");
        check(has(s + "vita/.cr1.unpacked") && has(s + "ios/.cr1.unpacked"), "the records kept");
        check(!cr::setupCutShort(g, s), "the other ports' leftovers alone: nothing to put right");
    }

    // an Android try cut short: its journal - android/.cr1.replacing, an earlier build's .replacing - undone as one; one
    // that can't be read kept, with what it set aside
    {
        const std::string a = (root / "journal").u8string() + "/android/";
        put(a + "new.apk"), write(a + "main.obb", "new"), write(a + "main.obb.cr1.old", "before");
        write(a + ".cr1.replacing", "new.apk\nmain.obb.cr1.old\n");
        check(cr::setupCutShort(g, a + "../"), "a journal is something to put right");
        cr::sweepLeftovers(g, a + "../");
        check(!has(a + "new.apk") && text(a + "main.obb") == "before" && !has(a + "main.obb.cr1.old") && !has(a + ".cr1.replacing"),
              "the journal's try undone");
        put(a + "legacy.apk"), write(a + "main.obb.cr-setup.old", "older"), write(a + ".replacing", "legacy.apk\nmain.obb.cr-setup.old\n");
        cr::sweepLeftovers(g, a + "../");
        check(!has(a + "legacy.apk") && text(a + "main.obb") == "older" && !has(a + "main.obb.cr-setup.old") && !has(a + ".replacing"),
              "an earlier build's journal undone");
        put(a + ".cr1.replacing/x"), write(a + "kept.apk.cr1.old", "kept"); // (a folder in its place: not read)
        cr::sweepLeftovers(g, a + "../");
        check(has(a + ".cr1.replacing/x") && text(a + "kept.apk.cr1.old") == "kept" && !has(a + "kept.apk"),
              "a journal that can't be read kept, and what it set aside");
        // (no journal: the try was made whole - its removal the commit -, so a file set aside beside its replacement is
        // the finished try's leftover: the new one kept, the old gone)
        fs::remove_all(fs::u8path(a + ".cr1.replacing"), ec), fs::remove(fs::u8path(a + "kept.apk.cr1.old"), ec);
        write(a + "done.apk", "new"), write(a + "done.apk.cr1.old", "before");
        cr::sweepLeftovers(g, a + "../");
        check(text(a + "done.apk") == "new" && !has(a + "done.apk.cr1.old"), "a committed try's file set aside dropped, its replacement kept");
    }

    // a <name>.cr1.old/ that a sweep restoring by the last extension alone (an earlier build's, another port's) put back
    // as <name>.cr1/: renamed back where nothing took its place, else left; android/'s, and a file, not taken for one
    {
        const std::string s = (root / "stripped").u8string() + "/";
        put(s + "vita/PCSG00497.cr1/eboot.bin"), put(s + "translation/ru.cr1/sys.evt");
        put(s + "ios/ChaosRingsHD.app/new.txt"), put(s + "ios/ChaosRingsHD.app.cr1/old.txt");
        put(s + "android/base.apk.cr1/x"), put(s + "vita/notes.cr1");
        check(cr::setupCutShort(g, s), "a <name>.cr1/ is something to put right");
        cr::sweepLeftovers(g, s);
        check(has(s + "vita/PCSG00497/eboot.bin") && !has(s + "vita/PCSG00497.cr1") && has(s + "translation/ru/sys.evt") && !has(s + "translation/ru.cr1"),
              "a <name>.cr1/ an older sweep left renamed back");
        check(has(s + "ios/ChaosRingsHD.app/new.txt") && has(s + "ios/ChaosRingsHD.app.cr1/old.txt"), "one whose name is taken left as it is");
        check(has(s + "android/base.apk.cr1/x") && has(s + "vita/notes.cr1"), "android/'s, and a file, not taken for one");
        // (an update cut short - the copy in place set aside as <name>.cr1.old/ - beside an older <name>.cr1/: the copy
        // set aside put back first, the older one left beside it)
        put(s + "ios/ChaosRings.app.cr1/older.txt"), put(s + "ios/ChaosRings.app.cr1.old/newer.txt");
        put(s + "vita/PCSG00497.cr1/older.txt"), fs::rename(fs::u8path(s + "vita/PCSG00497"), fs::u8path(s + "vita/PCSG00497.cr-setup.old"), ec);
        cr::sweepLeftovers(g, s);
        check(has(s + "ios/ChaosRings.app/newer.txt") && !has(s + "ios/ChaosRings.app/older.txt") && has(s + "ios/ChaosRings.app.cr1/older.txt") &&
                  !has(s + "ios/ChaosRings.app.cr1.old"),
              "the copy an update set aside put back before an older <name>.cr1/, which is left");
        check(has(s + "vita/PCSG00497/eboot.bin") && has(s + "vita/PCSG00497.cr1/older.txt") && !has(s + "vita/PCSG00497.cr-setup.old"),
              "an earlier build's set-aside copy put back before an older <name>.cr1/ too");
    }

    // the fan translation found in translation/: never in a setup's leftover folder (hidden, .part, .old - any port's),
    // a stale sys.evt there shallower than the one in place
    {
        const std::string tdir = (root / "fan").u8string() + "/translation/";
        for (const char* f : {".unpack/sys.evt", ".cr1.unpack/x/sys.evt", "en.part/sys.evt", "en.old/sys.evt", "en.cr1.old/cr1.psarc", "ru.cro.part/sys.evt"})
            put(tdir + f);
        put(tdir + "ru/CR1/resources/cr1.psarc");
        bool loose = true;
        check(cr::findFanTranslation({tdir}, loose) == tdir + "ru/CR1/resources/cr1.psarc" && !loose, "the translation in place, not a leftover's");
        put(tdir + "es/sys.evt");
        check(cr::findFanTranslation({tdir}, loose) == tdir + "es/sys.evt" && loose, "a language's folder of loose files found");
        put(tdir + "de.cr1/sys.evt"), put(tdir + "de/sys.evt"); // (a <name>.cr1/ the recovery kept beside its <name>/: sorts first)
        fs::remove_all(fs::u8path(tdir + "es"), ec);
        check(cr::findFanTranslation({tdir}, loose) == tdir + "de/sys.evt", "a <name>.cr1/ kept beside its language's folder not searched");
        check(!cr::leftoverFolder("ru") && !cr::leftoverFolder("pt-BR") && cr::leftoverFolder("es.PART") && cr::leftoverFolder(".unpack") &&
                  cr::leftoverFolder("ru.cr1") && cr::leftoverFolder("ru.CR1") && !cr::leftoverFolder("cr1"),
              "leftover folders told apart");
    }

    // the records of files dropped in: this port's own (.cr1.unpacked); the untagged .unpacked - any port's - honoured
    // alone where CR1's copy of that kind is in place, never written
    {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen"); // (the progress window: none to be seen)
        const std::string s = (root / "records").u8string() + "/";
        // (CRO-U listed this .ipa as not its game: no CR1 copy here, so it is looked at once more)
        put(s + "ios/other.ipa"), write(s + "ios/.unpacked", "other.ipa 1\n");
        check(!cr::installDroppedIpa(g, s, true), "a .ipa that isn't CR1's not put in");
        check(text(s + "ios/.cr1.unpacked") == "other.ipa 1\n", "another port's record ignored with no copy in place: tried, listed in CR1's own");
        check(text(s + "ios/.unpacked") == "other.ipa 1\n", "the untagged record left as it was");
        cr::installDroppedIpa(g, s, true);
        check(text(s + "ios/.cr1.unpacked") == "other.ipa 1\n", "tried once");
#ifdef CR_HAVE_LIBARCHIVE
        // (vita/: looked at alone where no copy of CR1 is - the untagged record never read there. An empty zip: no game)
        write(s + "vita/dump.zip", std::string("PK\x05\x06", 4) + std::string(18, '\0')), write(s + "vita/.unpacked", "dump.zip 22\n");
        cr::SetupResult got;
        check(!cr::installDroppedVita(g, s, got, true) && text(s + "vita/.cr1.unpacked") == "dump.zip 22\n" && text(s + "vita/.unpacked") == "dump.zip 22\n",
              "a Vita archive another port listed tried, listed in CR1's own record alone");
        g.patchOk = [](const std::string& p) { return SDL_GetPathInfo((p + "sys.evt").c_str(), nullptr); };
        put(s + "translation/old.zip"), write(s + "translation/.unpacked", "old.zip 1\n");
        put(s + "translation/ru.cr1.part/sys.evt"), put(s + "translation/ru.cro.old/sys.evt"); // (staged, set aside: no translation in place)
        cr::installDroppedPatch(g, s, true);
        check(text(s + "translation/.cr1.unpacked") == "old.zip 1\n", "no translation in place: an archive another build listed tried");
        fs::remove(fs::u8path(s + "translation/.cr1.unpacked"), ec);
        put(s + "translation/ru/sys.evt"); // (CR1's translation in place)
        check(!cr::installDroppedPatch(g, s, true) && !has(s + "translation/.cr1.unpacked"),
              "an earlier build's record honoured with CR1's translation in place: not unpacked again");
        put(s + "translation/new.zip");
        cr::installDroppedPatch(g, s, true);
        check(text(s + "translation/.cr1.unpacked") == "new.zip 1\n" && text(s + "translation/.unpacked") == "old.zip 1\n",
              "one not listed tried, listed in CR1's own record alone");
        g.patchOk = nullptr;
#endif
        // (a dropped bundle not shown to be CR1's - another port's in a shared android/, its base.apk any game's name -:
        // nothing of it unpacked over CR1's own, listed so it isn't tried again. CR1's package matched whole:
        // com.square_enix.chaosrings.googleplay2 or chaosrings2gp aren't it)
        const std::string a = s + "android/";
        write(a + "base.apk", "MINE");
        const std::string omega = zipOf({{"base.apk", "CRO"}, {"meta.sai_v2.json", "{\"package\":\"com.square_enix.chaosringsomega.googleplay\"}"}});
        const std::string cr2 = zipOf({{"base.apk", "CR2"}, {"com.square_enix.chaosrings2gp.apk", "CR2"},
                                       {"manifest.json", "{\"package_name\":\"com.square_enix.chaosrings2gp\"}"}});
        const std::string demo = zipOf({{"base.apk", "DEMO"}, {"info.json", "{\"package\":\"org.com.square_enix.chaosrings.googleplay\"}"}});
        write(a + "omega.apks", omega), write(a + "com.square_enix.chaosrings.googleplay2.xapk", cr2);
        write(a + "com.square_enix.chaosrings.googleplay.demo.xapk", demo);
        check(!cr::installDroppedAndroid(g, s, true), "another port's bundle not put in");
        check(text(a + "base.apk") == "MINE" && !has(a + "base.apk.cr1.old") && !has(a + "com.square_enix.chaosrings2gp.apk") && !has(a + ".cr1.unpack"),
              "nothing of another port's bundle written over CR1's");
        const std::string list = text(a + ".cr1.unpacked");
        check(list.find("omega.apks " + std::to_string(omega.size()) + "\n") != std::string::npos &&
                  list.find("com.square_enix.chaosrings.googleplay2.xapk " + std::to_string(cr2.size()) + "\n") != std::string::npos &&
                  list.find("com.square_enix.chaosrings.googleplay.demo.xapk " + std::to_string(demo.size()) + "\n") != std::string::npos,
              "another port's bundles listed: not tried again");
        // (one whose metadata names CR1's package: unpacked)
        const std::string mine = zipOf({{"base.apk", "NEW"}, {"manifest.json", "{\"package_name\":\"com.square_enix.chaosrings.googleplay\"}"}});
        write(a + "mine.xapk", mine);
        cr::installDroppedAndroid(g, s, true);
        // (its APK under the package's name: another port's base.apk in a shared android/ left as it is)
        const std::string named = a + "com.square_enix.chaosrings.googleplay.base.apk";
        check(text(named) == "NEW" && text(a + "base.apk") == "MINE" && !has(a + "base.apk.cr1.old") && !has(a + ".cr1.unpack"),
              "a bundle its metadata names as CR1's unpacked, its APK under the package's name");
        // (one whose metadata can't be unpacked to be read - .cr1.unpack/ can't be made, as on a full disk -: not known
        // whose it is, so not listed; tried again once it can be)
        const std::string late = zipOf({{"base.apk", "LATE"}, {"manifest.json", "{\"package_name\":\"com.square_enix.chaosrings.googleplay\"}"}});
        write(a + "late.xapk", late), write(a + ".cr1.unpack", "in the way");
        cr::installDroppedAndroid(g, s, true);
        check(text(named) == "NEW" && text(a + ".cr1.unpacked").find("late.xapk") == std::string::npos,
              "a bundle whose metadata can't be read: nothing unpacked, not listed");
        fs::remove(fs::u8path(a + ".cr1.unpack"), ec);
        cr::installDroppedAndroid(g, s, true);
        check(text(named) == "LATE" && text(a + ".cr1.unpacked").find("late.xapk " + std::to_string(late.size()) + "\n") != std::string::npos,
              "tried again once it can be read: unpacked, listed");
        // (its package in its own name, an extension after it: CR1's)
        write(a + "com.square_enix.chaosrings.googleplay.apks", zipOf({{"base.apk", "NAMED"}}));
        cr::installDroppedAndroid(g, s, true);
        check(text(named) == "NAMED" && text(a + "base.apk") == "MINE", "a bundle named by its package and extension unpacked");
        // (an entry whose name carries the package already - the bundle shown CR1's by its manifest -: kept as it is, not named twice)
        write(a + "again.apks", zipOf({{"com.square_enix.chaosrings.googleplay.base.apk", "AGAIN!"},
                                       {"manifest.json", "{\"package_name\":\"com.square_enix.chaosrings.googleplay\"}"}}));
        cr::installDroppedAndroid(g, s, true);
        check(text(named) == "AGAIN!" && !has(a + "com.square_enix.chaosrings.googleplay.com.square_enix.chaosrings.googleplay.base.apk"),
              "an APK named by the package not renamed");
    }

    // a bundle picked in the setup (--prepare --game= alike) is checked by its APK, not by its names: one named as any
    // other, only a base.apk in it, is CR1's when its manifest names CR1's package; another game's base.apk - which the
    // release's check passes with CR1's own APK beside it - is taken out again, the file there before put back
    {
        const std::string obb = "main.100.com.square_enix.chaosrings.googleplay.obb";
        g.package = "com.square_enix.chaosrings.googleplay", g.obbHint = obb.c_str();
        g.androidOk = [obb](const std::string& p) {
            return SDL_GetPathInfo((p + obb).c_str(), nullptr) &&
                   (SDL_GetPathInfo((p + "com.square_enix.chaosrings.googleplay.base.apk").c_str(), nullptr) || SDL_GetPathInfo((p + "chaosrings.apk").c_str(), nullptr));
        };
        const std::string pick = (root / "pick").u8string() + "/", into = (root / "picked-into").u8string() + "/";
        const std::string apk = apkOf("com.square_enix.chaosrings.googleplay");
        write(pick + "release.apks", zipOf({{"base.apk", apk}})), write(pick + obb, "OBB");
        fs::create_directories(fs::u8path(into), ec);
        cr::SetupResult out;
        std::string why;
        bool notACopy = false;
        check(cr::importCopy(g, pick, into, out, why, notACopy, {}) && text(into + "android/com.square_enix.chaosrings.googleplay.base.apk") == apk && !has(into + "android/base.apk") && text(into + "android/" + obb) == "OBB",
              "a picked bundle of a name of its own, its APK CR1's: put in");
        const std::string shared = (root / "picked-shared").u8string() + "/", foreign = (root / "pick-other").u8string() + "/";
        write(shared + "android/" + obb, "OBB"), write(shared + "android/chaosrings.apk", apk), write(shared + "android/base.apk", "CRO-OWN");
        write(foreign + "cr1demo.apks", zipOf({{"base.apk", apkOf("com.square_enix.chaosrings.googleplay.demo")}}));
        out = {};
        check(!cr::importCopy(g, foreign, shared, out, why, notACopy, {}), "a picked bundle whose APK is another game's refused");
        check(text(shared + "android/base.apk") == "CRO-OWN" && !has(shared + "android/base.apk.cr1.old") && !has(shared + "android/com.square_enix.chaosrings.googleplay.base.apk") &&
                  !has(shared + "android/.cr1.replacing") &&
                  !has(shared + "android/.cr1.unpack"),
              "another game's base.apk taken out again, the one there before put back");
        // (a CR1 APK of the same size unpacked there before, under the name the picked one's goes to: not taken for it -
        // the pick's own APK unpacked and checked, refused, the one there before put back)
        const std::string cached = (root / "picked-cached").u8string() + "/", lookalike = (root / "pick-lookalike").u8string() + "/";
        const std::string other = apkOf("com.square_enix.chaosringz.googleplay");
        check(other.size() == apk.size(), "the look-alike APK's size");
        write(cached + "android/" + obb, "OBB"), write(cached + "android/com.square_enix.chaosrings.googleplay.base.apk", apk);
        write(lookalike + "cr1.apks", zipOf({{"base.apk", other}}));
        out = {};
        check(!cr::importCopy(g, lookalike, cached, out, why, notACopy, {}), "a picked bundle checked by an earlier unpack's APK of its size");
        check(text(cached + "android/com.square_enix.chaosrings.googleplay.base.apk") == apk && !has(cached + "android/.cr1.replacing"),
              "the APK there before not put back");
        // (the same bytes unpacked before: kept, the pick put in)
        write(lookalike + "cr1.apks", zipOf({{"base.apk", apk}}));
        out = {};
        check(cr::importCopy(g, lookalike, cached, out, why, notACopy, {}) &&
                  text(cached + "android/com.square_enix.chaosrings.googleplay.base.apk") == apk,
              "a picked bundle whose APK is unpacked there already not put in");
        g.androidOk = [](const std::string&) { return false; }, g.obbHint = "";
    }
    fs::remove_all(root, ec);
    std::printf("vita shared: %d problems\n", problems);
    return problems ? 1 : 0;
}
