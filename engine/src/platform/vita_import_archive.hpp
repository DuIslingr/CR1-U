#pragma once
// A Vita save export, or the iOS app's saves, packed as an archive - .zip, .7z, .rar -, for Android, which has no folder picker:
// platform/vita_import_archive.cpp, through libarchive where the build has it (without it, an Error).
#include "platform/vita_import.hpp"
#include <string>
#include <vector>

namespace vitaimport {
// The gameplay saves of the archive at `path` - regular files named SAVEDATA####.bin, in any folder -
// written flat into the folder `to` (which must exist), the iOS ones (iosName) into a folder of `to` for each they came
// from: their names. Entries leaving the archive's
// folder (absolute, "..", a drive), links and every other file are skipped; a save past 8 MB, past 64
// saves, a save twice or an archive that can't be read throws an Error.
std::vector<std::string> unpackSaves(const std::string &path, const std::string &to);
// `source` (a path, or an Android content:// URI - read through SDL_IOFromFile) copied into a fresh
// folder under `scratch` (the profile's folder), its saves unpacked there and prepared for `game`; the
// folder removed however this ends. Under the profile's import lock (ImportLock), which also covers the sweep of
// folders left by killed runs: another run's import or preparation under way there is an Error, not swept.
Plan prepareArchive(const std::string &source, const std::string &scratch, const std::string &game);
} // namespace vitaimport
