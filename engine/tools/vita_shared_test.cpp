// The Prequel Trilogy's vita/PCSG00457/ shared with the other ports (one game folder: an AppImage's, /Applications):
// a CR1 Vita setup keeps CRO-U's, CR2-U's and CR3-U's folders and programs there, a copy that doesn't read leaves the
// one there before as it was, a setup cut short - this port's or another's - gives the carried parts back (as its
// PCSG00457.carried lists them, nothing else), the copy set aside as PCSG00457.old (the four ports' name there) is put
// back, and a PCSG00457/ without CR1 in it isn't taken for CR1's copy; all of it under vita/PCSG00457.lock, the four
// ports' shared lock - another port's setup holding it, a setup refuses and a recovery leaves its .part and list.
// Synthetic files alone, in a temp folder; the setup answered as importCopy answers it (no windows). From CRO-U's
// tools/vita_shared_test.cpp
#include "platform/setup.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    namespace fs = std::filesystem;
    int problems = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) ++problems, std::printf("vita shared FAILED: %s\n", what);
    };
    std::error_code ec;
    const fs::path root = fs::temp_directory_path() / ("cr1-vita-shared-" + std::to_string(SDL_GetTicksNS()));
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
    check(!has(v + "PCSG00457.carried") && !cr::setupCutShort(game), "no list left, nothing to put right");
    // a copy that doesn't read (CR1's folder without its data; the add-on found beside it): the one there kept
    const std::string bad = (root / "bad").u8string() + "/";
    put(bad + "app/PCSG00457/CR1/broken.txt"), put(bad + "addcont/PCSG00457/DIESEL1000ADDCON/CR1/more.txt");
    check(import(bad).empty(), "a copy that doesn't read refused");
    check(has(t + "CR1/resources/cr1.psarc") && !has(t + "CR1/broken.txt") && others(), "the copy there before kept, the others too");
    check(!has(v + "PCSG00457.part") && !has(v + "PCSG00457.old"), "nothing staged left after the refusal");
    // a setup cut short with the others carried into its staged copy: put back by the start's recovery (recoverSetup)
    fs::create_directories(fs::u8path(v + "PCSG00457.part/CR1"), ec);
    listed("CRO\n"), fs::rename(fs::u8path(t + "CRO"), fs::u8path(v + "PCSG00457.part/CRO"), ec);
    check(cr::setupCutShort(game), "a carried .part is something to put right");
    cr::recoverSetup(game);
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
    cr::recoverSetup(game);
    check(has(t + "CR3.self") && !has(t + "CR3.elf") && !has(t + "CR2/staged.txt") && !has(v + "PCSG00457.part"), "only the listed parts back");
    // cut short between publishDir's two renames: the copy there aside as PCSG00457.old, the others in the .part -
    // put back by the recovery, the copy set aside first given the carried parts, then put in place
    fs::create_directories(fs::u8path(v + "PCSG00457.part"), ec);
    listed("CRO.self\n"), fs::rename(fs::u8path(t + "CRO.self"), fs::u8path(v + "PCSG00457.part/CRO.self"), ec);
    fs::rename(fs::u8path(t), fs::u8path(v + "PCSG00457.old"), ec);
    check(cr::setupCutShort(game), "a copy set aside as PCSG00457.old is something to put right");
    cr::recoverSetup(game);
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
    check(!cr::setupCutShort(game), "a PCSG00457.old beside its folder, a player's .old: nothing to put right");
    cr::recoverSetup(game);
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
    cr::recoverSetup(game);
    check(has(t + "CR1/resources/cr1.psarc") && has(t + "CR1.self") && others() && !has(t + "CRO/resources/cro.psarc"),
          "another port's carry of CR1 put back by CR1-U's recovery");
    // cut short before any carry (mid-copy): no list - its staged copy, partial perhaps, is never put in place, even
    // where that game has none (CR2 here, as CR2-U's first setup would leave it)
    put(v + "PCSG00457.part/CR2.self"); // (CR2's own program, staged - none in place yet)
    fs::remove(fs::u8path(t + "CR3.self"), ec);
    put(v + "PCSG00457.part/CR3.self");
    cr::recoverSetup(game);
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
    check(cr::setupCutShort(game), "an unreadable list is something to put right");
    cr::recoverSetup(game);
    check(has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried") && !has(t + "CRO"),
          "an unreadable list: the recovery keeps the .part and the list");
    check(import(dump).empty() && has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried"),
          "an unreadable list: the next setup stops, the .part and the list kept");
    fs::remove_all(fs::u8path(v + "PCSG00457.carried"), ec), listed("CRO\n");
    cr::recoverSetup(game);
    check(others() && !has(v + "PCSG00457.part") && !has(v + "PCSG00457.carried"), "the list readable again: put back");
    // a list left with no staged copy (stale): gone with the recovery
    listed("CRO\n");
    check(cr::setupCutShort(game), "a list left is something to put right");
    cr::recoverSetup(game);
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
        cr::recoverSetup(game);
        check(has(v + "PCSG00457.part/CRO/marker.txt") && has(v + "PCSG00457.carried") && !has(t + "CRO"),
              "the recovery leaves a running setup's .part and list");
    }
    check(cr::setupCutShort(game), "once let go: still something to put right");
    cr::recoverSetup(game);
    check(others() && !has(v + "PCSG00457.part") && !has(v + "PCSG00457.carried"), "once let go: recovered");
    check(import(dump) == t + "CR1/" && others() && !has(t + "CR1/before.txt"), "once let go: set up");
    check(has(v + "PCSG00457.lock") && !cr::setupCutShort(game) && cr::vitaHoldsCopy(g, game),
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
    fs::remove_all(root, ec);
    std::printf("vita shared: %d problems\n", problems);
    return problems ? 1 : 0;
}
