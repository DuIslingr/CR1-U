#pragma once
// The first start without a copy of the game (the same in all four ports, each in its own
// namespace): a window asks where the copy is - the iOS release's .ipa, the Android release's APK
// and OBB (or its .apks), Vita3K's folder with the game installed (or the game's own folder) - and
// the files the port needs are copied into the game folder, the same layout in every port:
//
//   ios/<name>.app/      the .ipa's app, unpacked
//   android/             the APK and its OBB (an .xapk's or .apks' unpacked there: read as they are)
//   vita/<title id>/     the Vita game's folder as Vita3K installs it (ux0/app/<id>: eboot.bin, sce_sys/,
//                        the game's own folder); the Prequel Trilogy's PCSG00457/ with this game's folder in
//                        it, its add-on's data (ux0/addcont/PCSG00457/<addon>/<game>/) merged into that
//   translation/<id>/    (CR3-U) the Vita release's fan translation, ux0/rePatch/<id>
//
// - where the game folder can't be written, the same in the profile folder. Every start finds them
// there as it would files put there by hand; nothing is read where it was chosen. A NoNpDrm dump
// (its files encrypted, sce_sys/package/work.bin its licence) is decrypted as Vita3K's install does
// (assets/vita_pfs); one packed in a .rar, .7z, .zip or .vpk is unpacked first (libarchive),
// this game's parts alone.
//
// Tests: CRU_SETUP_ANSWERS answers it without windows - ';' between the answers, each a button's id
// (1 iOS, 2 Android, 3 Vita, 4 Start, 0 Quit; Yes 1 / No 0 to a question) or a path chosen ('|'
// between files); what it would tell is logged. Answers run out: Quit

#include <functional>
#include <string>
#include <vector>

namespace cr {

struct SetupGame {
    const char* title = "";      // the window's ("Chaos Rings")
    const char* port = "";       // ("CR1:U")
    const char* vitaId = "";     // the Vita release's title id ("PCSG00497")
    const char* trilogyDir = ""; // its folder in the Vita's trilogy, PCSG00457 ("CR1"; "" none)
    const char* trilogyAddon = ""; // the trilogy's add-on with its data (ux0/addcont/PCSG00457/"DIESEL1000ADDCON"; "" none - CR3's in the app)
    const char* obbHint = "";    // the expansion file's name ("main.100.com...obb"; or a hint, for the message)
    const char* package = "";    // the Android package ("com.square_enix.chaosrings"; "" none): APKs beside a pick that carry it go along
    // the iOS releases' apps, their whole names ("ChaosRingsHD.app", "ChaosRings.app"; none: unknown): an earlier build's
    // untagged <app>.part in ios/ is this port's own then (sweepLeftovers) - whole names, as the other ports' apps start alike
    std::vector<std::string> iosApps;
    bool oneRelease = false;     // (CR2-U, CR3-U: one copy is the game; the others aren't added to it)
    bool vitaProgram = false;    // (CR2-U: the Vita program read too - an encrypted one decrypted beside it, <name>.elf)
    // whether a folder holds the release (the .app's / its data folder; an Android folder or OBB; a Vita game folder)
    std::function<bool(const std::string&)> iosOk, androidOk, vitaOk;
    // (CR3-U: the Vita release's fan translation - a folder that reads over it; none: not asked - and
    // whether a Vita copy wants it, its text the release's Japanese: asked for over that alone)
    std::function<bool(const std::string&)> patchOk, untranslated;
    // a fan translation's folder in translation/ (its language: "en", "es" - so each is kept); "" the Vita id
    std::function<std::string(const std::string&)> patchName;
};

struct SetupResult {
    std::string ios;     // where they were copied to: ios/<name>.app/
    std::string android; // android/
    std::string vita;    // vita/<id>/ (or vita/PCSG00457/<dir>/)
    std::string patch;   // translation/<id>/
};

// Asks (message boxes and the system's file / folder dialogs) until one copy at least is in place
// and Start chosen; false: Quit. `folder`: the game folder; `fallback`: the profile folder, where
// the game folder can't be written. On a phone (Android) the same, but files alone are picked -
// copied in from the picker first, told apart by what is in them -, a folder is copied in over USB
// (then Continue), and Look again takes what was copied in meanwhile (CRU_SETUP_PHONE: that on a PC)
bool runSetup(const SetupGame& game, const std::string& folder, const std::string& fallback, SetupResult& out);

// The same without a window or a question (a launcher's setup step, --game): `picked` - an .ipa or
// an unpacked .app, a Vita release (a folder, or a dump packed as .vpk / .zip / .rar / .7z), the
// Android release (an .apks / .xapk, an APK with its OBB beside it, or a folder holding them) -
// put in place in `folder` as runSetup puts it, told by what is in it. `progress` gets each step's
// text and 0 .. 1 as it goes. False: nothing new in place, `why` says why in one line (`notACopy`:
// it isn't any release the port reads)
bool importCopy(const SetupGame& game, const std::string& picked, const std::string& folder, SetupResult& out, std::string& why,
                bool& notACopy, const std::function<void(const std::string&, double)>& progress);

// What a setup leaves in the game folder for a while - staged, set aside, recorded - carries the port's tag (kOwnTag),
// so that the four ports in one game folder (an AppImage's, /Applications) never sweep, put back or read another's:
//   <game folder>/.cr1.picked/   the picks handed over as URIs, copied in (a phone's)
//   <dir>/<name>.cr1.part        a copy being made (a folder; in android/ a file), renamed to <name> once whole
//   <dir>/<name>.cr1.old         the copy there before, set aside till the new one is in
//   <dir>/.cr1.unpack/           an archive unpacked (vita/, translation/), gone after
//   vita/.cr1.addon.part/        the trilogy's add-on decrypted, merged into the staged copy
//   android/.cr1.replacing       an Android try's journal: the files it put in, those it set aside (below)
//   <dir>/.cr1.unpacked          the files dropped into ios/, android/, vita/, translation/ that were dealt with
// (but the trilogy's shared vita/PCSG00457.part/, .old/, .carried, .lock - the four ports' one protocol - and the game
// folder's prepare.lock, prepared.txt - one setup at a time; a launcher reads prepared.txt -: untagged, as all take them.
// Earlier builds tagged none but their set-aside copies, <name>.cr-setup.old - CR1-U's alone, put back or dropped, never
// written again -: their untagged <dir>/.unpacked, any port's, is read alone where this game's copy of that kind is in
// place, never written; their android/.replacing - CR1-U's alone too - undone; their untagged .part taken only where the
// name is this game's, their .unpack/, .addon.part/, .picked/ - any port's - left)
inline constexpr char kOwnTag[] = "cr1";

// A setup cut short - cancelled, the program stopped, the PC turned off - put right in `folder` (a game folder, or the
// profile folder a setup copied into), before its copy is looked for: its leftovers alone, by the names above. Its picks
// copied into .cr1.picked/ gone; in its ios/, android/, vita/ and translation/, the half-made <name>.cr1.part, .cr1.unpack/
// and .cr1.addon.part/ gone - an earlier build's untagged <name>.part too where the name is this game's alone (its iOS
// apps, its Android package's files, its Vita id); a copy set aside as <name>.cr1.old (an earlier build's
// <name>.cr-setup.old) while its replacement went in put back where that replacement isn't there (stopped between the
// two renames), else removed; and an Android try not made whole - its APK and OBB are one unit, as the check takes them
// - undone as a whole (android/.cr1.replacing names the files it put in where there were none; one it can't undo all of
// is kept, with what it set aside, for the next start). A player's <name>.old there is theirs, never touched - but
// vita/PCSG00457.old, the four trilogy ports' shared name (below) -, and so is another port's leftover, tagged or not.
// With the setup's lock held (prepare.lock) - as every setup's writing is, the dropped files' installs below too: not
// while another setup is under way, nor its work in course taken for one cut short. setupCutShort: whether there is
// something of the kind to put right (looked at alone: nothing written)
void sweepLeftovers(const SetupGame& game, const std::string& folder);
bool setupCutShort(const SetupGame& game, const std::string& folder);

// The Prequel Trilogy's vita/PCSG00457/ can be shared: CR1-U, CRO-U, CR2-U and CR3-U all set theirs up there when their
// game folders are one (an AppImage's folder, /Applications), each its own folder and program (<dir>/, <dir>.self,
// <dir>.elf) in it. A Vita setup carries the other games' into its staged PCSG00457.part/ - listed first in
// vita/PCSG00457.carried - and puts them back if it doesn't take the place; sweepLeftovers puts back what a run cut short
// (any port's) listed, and the folder set aside as vita/PCSG00457.old (the four ports' name there - not .cr1.old)
// where none is in its place - both under vita/PCSG00457.lock (FileLock, below): another port's setup in it now, its
// .part, list and set-aside copy no leftovers, is waited for - a setup refused, a recovery leaving them. vitaHoldsCopy:
// whether `folder`'s vita/ is there and holds something of this game's - its folder or program in PCSG00457/, or a copy
// the start reads there (game.vitaOk: a flat resources/cr1.psarc too) -, not only a PCSG00457/ without it (the other
// ports' copies), nor the setup's own files beside it (its leftovers, the shared lock), nor any port's staged copy
// (<name>.part, <name>.<tag>.part) or another's set aside (its <name>.old, <name>.<tag>.old: not this port's .cr1.old)
bool vitaHoldsCopy(const SetupGame& game, const std::string& folder);

// A lock the system lets go of when the run ends, however it ends (`held`: got; `busy`: not, because another run holds
// it - not because the file can't be made, a system install's folder). A game folder's prepare.lock: one setup there at
// a time. vita/PCSG00457.lock: the trilogy's shared folder, one port's setup or recovery in it at a time - the four ports
// take that same file (each one's prepare.lock is its own setup's), held through the whole carry and publish
struct FileLock {
    bool held = false, busy = false;
    int fd = -1;
    explicit FileLock(const std::string& path);
    ~FileLock();
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
};

// A NoNpDrm dump copied by hand into the game folder's vita/ (a phone's way: no dialogs there) - its
// folder as it was dumped (app/, addcont/ beside it), the app folder or ux0 -, its files still
// encrypted: decrypted into vita/<id>/ (the trilogy's PCSG00457/) as runSetup would, with a progress
// window; what went wrong said in a message (`quiet`: logged alone). Nothing to do - no dump there,
// or one decrypted already -: false at once. `out.vita`: this game's folder in it
bool installDroppedVita(const SetupGame& game, const std::string& folder, SetupResult& out, bool quiet = false);

// An iOS release's .ipa copied by hand into the game folder's ios/: its Payload/<name>.app unpacked
// there (as the setup's iOS button does), with a progress window, once - ios/.cr1.unpacked lists those
// done. Nothing to do (no .ipa there, one unpacked already, or an unpacked .app there): false at once
bool installDroppedIpa(const SetupGame& game, const std::string& folder, bool quiet = false);

// The Android release as a bundle copied by hand into the game folder's android/ - an .xapk (its APKs
// and Android/obb/<package>/main.*.obb), an .apks (its APKs; the OBB beside it), a .zip holding the
// OBB -: its OBB and APKs unpacked there (as the setup's Android button does), with a progress
// window, once - android/.cr1.unpacked lists those done. Nothing to do (no bundle there, one unpacked
// already, or the release read there as it is): false at once. True: the release is there now
bool installDroppedAndroid(const SetupGame& game, const std::string& folder, bool quiet = false);

// (CR3-U) The fan translation's archive - the .rar or .zip it comes in - copied by hand into the
// game folder's translation/: unpacked into translation/<id>/, with a progress window. Nothing to do
// (no archive there, or a translation unpacked already; a game without one): false at once
bool installDroppedPatch(const SetupGame& game, const std::string& folder, bool quiet = false);

// whether CRU_SETUP_ANSWERS answers it (a test's run: no windows)
bool setupScripted();

// A progress window for a long step outside the setup: called with the item in course and 0 .. 1 of
// the whole, it opens at the first call (SDL's video started if it isn't) and closes when the last
// copy of the function goes. Under CRU_SETUP_ANSWERS: logged alone
std::function<void(const std::string&, double)> progressWindow(const SetupGame& game, const std::string& what);

// An .ipa's Payload/<name>.app unpacked into `folder` (<folder>/<name>.app/); its path in `app`.
// `progress` (0 .. 1) as it goes. `accept` (given): the unpacked app checked before it replaces one
// unpacked there before - not accepted, that one is left as it was
bool unpackIpa(const std::string& ipa, const std::string& folder, std::string& app, std::string* error,
               const std::function<void(double)>& progress = {}, const std::function<bool(const std::string&)>& accept = {});

// The game's folder from a Vita3K folder (its own, or the pref path its config.yml names: ux0/app/<id>),
// ux0, the app folder, the game's folder itself or the trilogy's; "" none
std::string findVitaGame(const std::string& picked, const SetupGame& game);

} // namespace cr
