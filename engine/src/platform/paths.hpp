#pragma once

#include <string>
#include <vector>

namespace cr {

// Where the game looks for your copy and its HD textures, with nothing on the command line - the
// same in all four ports (CR1:U, CRO-U, CR2-U, CR3-U). The game folder is:
//   Windows, Linux   the folder holding the program
//   Linux AppImage   the folder holding the .AppImage (its base path is a read-only mount)
//   macOS            the folder holding the .app (then the .app's Contents/Resources/)
//   Android          Android/data/<package>/files/ on the shared storage (reachable over USB)
// then the working directory. In it:
//   ios/             the iOS release: its .app (or what is in it), or the unpacked .ipa (Payload/...)
//   android/         the Android release: its main.*.obb and its APK
//   vita/            the Vita release: its game folder (PCSG00497: eboot.bin, sce_sys/ ...) or what is in it
//   textures/export/ where --export-textures writes the pictures to upscale (<hash>.crraw)
//   textures/hd/     where the upscaled ones are read from (<hash>.crhd: tools/hd_textures.py)
//   font/            your own .ttf / .otf / .ttc, in place of the system's (gfx/font.cpp ownFonts)
//   translation/     a fan translation: its files (sys.evt, the areas' .evt, .gxt art) or its rePatch's cr1.psarc - a language of its own (openFanTranslation)
// A release's folder may hold it one or two folders down (ios/Payload/ChaosRingsHD.app,
// vita/PCSG00497). The older places still work: dataHD/, data/, the .app or Payload/ in the game
// folder, hd-textures/ beside the program or in the profile folder.

// The game folders, in the order they are searched (each ends with a separator)
std::vector<std::string> gameFolders();

// Each place a release of `kind` ("ios", "android", "vita") may be: <game folder>/<kind>/ and the
// folders up to two below it, game folder by game folder (each ends with a separator)
std::vector<std::string> releaseFolders(const char* kind);

// Whether a folder of this name is a setup's leftover, never searched for a translation: a hidden one (.cr1.unpack/,
// an earlier build's or another port's .unpack/) or a staged or set-aside copy (<name>.part, <name>.old - any port's,
// tagged or not: platform/setup.hpp), or a <name>.cr1/ (a <name>.cr1.old/ an older sweep put back by its last extension
// alone, kept beside a <name>/ - the start's recovery renames one without it)
bool leftoverFolder(const std::string& name);

// The fan translation in `roots` (each a folder, or a file itself - its sys.evt or cr1.psarc): the shallowest sys.evt (a
// folder of the files) or cr1.psarc (a rePatch's, translation/ru/CR1/resources/ as the setup unpacks one) up to five
// folders down - a folder of loose files before an archive at the same depth -, never in a leftover folder; the first
// root's with one. `loose`: a sys.evt. "" none
std::string findFanTranslation(const std::vector<std::string>& roots, bool& loose);

// Locates the iOS release's data folder (the one holding sys.evt). Search order:
//   1. --data <dir> on the command line
//   2. CR_DATA environment variable
//   3. ios/ in a game folder (the folder itself, its dataHD/ or data/), then the older places
// Returns an empty string if none contain the game data. The result ends with a separator.
std::string findDataDir(int argc, char** argv);

// Where the platform's expected data location is, for error messages (<game folder>/ios/).
std::string defaultDataDirHint();

// <game folder>/textures/<which>/ ("export", "hd") - the first game folder's (ends with a separator)
std::string texturesFolder(const char* which);
// models/<which>/ in the game folder (the model bridge's export / hd)
std::string modelsFolder(const char* which);

// Where saves, settings.ini, the log and the port's other files go (ends with a separator). Portable by
// default: user/ beside the program (the folder holding the .AppImage or the .app counts as beside it only
// when asked - --portable - or when that user/ already exists), else the per-user folder when that one can't
// be written (a system install, an AppImage's mount, a phone). RecompLauncher's data folder wins over all,
// then the command line's choice (chooseUserDir). Decided once, at the first call.
std::string saveDir();

// The command line's choice of saveDir, made before anything is written: --user-dir <folder>, --portable,
// --per-user (developer runs - the self-test, captures, exports - take the per-user folder unless told)
enum class UserDirChoice { Auto, Portable, PerUser, Given, Developer };
void chooseUserDir(UserDirChoice choice, const std::string& folder = std::string());
// The system's per-user folder for the game (Linux ~/.local/share/preservation/ChaosRingsHD/, Windows
// %APPDATA%\preservation\ChaosRingsHD\, macOS ~/Library/Application Support/...), ends with a separator
std::string perUserDir();
// The same without leaving it made when it wasn't there (only to look in it)
std::string peekPerUserDir();
// What saveDir() is, for the log and --help: "portable", "per-user", "--user-dir", "RecompLauncher"
const char* saveDirKind();
// What choosing it did, a line each ("" nothing): saves copied from the per-user folder, --portable not possible
const std::string& saveDirNote();

// RecompLauncher's data folder for this game (RECOMPLAUNCHER_DATA, set when the launcher starts it;
// ends with a separator), "" when not started by it. Then everything the port writes goes there and
// nowhere else: saveDir() is that folder (saves, settings.ini, the log), its cache/ the Vulkan
// pipelines, and the one game folder is its game/ (the copy's ios/, android/, vita/ and the rest)
std::string launcherDataDir();

} // namespace cr
