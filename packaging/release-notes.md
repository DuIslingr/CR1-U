# CR1-U v0.8.1

Animation and battle fixes from players' reports. Everything in the v0.7.0 to v0.8.0 notes still applies.

## What's new

- **Animations:** limbs, heads, hands and wings no longer twitch or flick round for a moment between
  frames, for every character and monster (the Manta's wing, Escher's victory pose). This only showed on
  screens drawing faster than the game's 20 frames a second
  ([#24](https://github.com/DuIslingr/CR1-U/issues/24), [#27](https://github.com/DuIslingr/CR1-U/issues/27)).
- **The Break badge:** when the Break changes sides, its label pops in as "Player" / "Enemy" instead of a
  piece of the item icons ([#25](https://github.com/DuIslingr/CR1-U/issues/25)).
- **Setup on Windows:** a setup no longer fails when another program (an antivirus scan, the search
  indexer, a backup) holds a just-copied file open for a moment. It waits briefly, and if it still can't
  go on, `chaosrings.log` says why.

All three were this port's own bugs; the original game has none of them.

**Every fix:** [docs/FIXES_0.8.1.md](https://github.com/DuIslingr/CR1-U/blob/platforms/docs/FIXES_0.8.1.md).

### Thanks

[2playerwins](https://github.com/2playerwins) and [Ayreos](https://github.com/Ayreos) for the reports and
videos (#24, #25, #27).

### Known gap

A black screen on Android with all three copies (iOS, Android and Vita) still hasn't been reproduced.
Android writes `chaosrings.log` to `Android/data/local.preservation.chaosrings/files/`. If you get a black
screen, please attach that log to [#10](https://github.com/DuIslingr/CR1-U/issues/10).

## Before you go back to an older version

- **A Vita setup cut short:** start this version once before going back to v0.7.5 or older. It puts the
  shared `vita/PCSG00457/` right; an older version could delete the other ports' copies kept there.
- **`vita/PCSG00457.old`** is now the setups' own name for the copy they set aside. Don't keep a folder of
  your own by that name: a start may put it back or remove it.
- **Archives already unpacked:** move the archives and bundles this version has unpacked out of
  `translation/`, `android/`, `vita/` and `ios/` before going back to an older build. An older build doesn't
  read this version's record of them and would unpack them again.
- **Reserved names:** folders under `ios/`, `vita/` and `translation/` whose names end in `.part`, `.old`
  or `.cr1` belong to the setups. Don't use those endings for your own folders.
- **Vita save import:** it recovers from the game being closed, crashing or being killed, not from a power
  loss.
- **Where phones keep your settings and saves:** on Android, the app's private storage,
  `/data/user/0/local.preservation.chaosrings/files/` (not reachable by a file manager or USB; uninstalling
  removes it). `Android/data/local.preservation.chaosrings/files/` is the game folder, not the save folder.
  On iOS, the app's private `Library/Application Support/preservation/ChaosRingsHD/` (not in the Files
  app). The README's "Where things are stored" has the rest.

## Downloads

| File | Platform |
|---|---|
| `CR1-U-windows-x64.zip` | Windows 10+ x64 |
| `CR1-U-macos-universal.zip` | macOS 11+ (Apple silicon and Intel) |
| `CR1-U-x86_64.AppImage` / `CR1-U-linux-x86_64.tar.gz` | Linux x86-64 |
| `CR1-U-android.apk` | Android 7+ |
| `CR1-U-ios-unsigned.ipa` | iPhone / iPad, iOS 15+ (sideload) |

## Getting started

1. Download the file for your system and unzip it.
2. Start `chaosrings`. If it can't find your copy of the game, it asks you for one and sets it up
   (on Android and iOS too).
3. Play.

- **Windows:** if SmartScreen warns about an unsigned program, choose *More info*, *Run anyway*.
- **macOS:** right-click `chaosrings.app` and choose *Open* (it isn't signed).
- **Linux:** `chmod +x` the AppImage, then run it.
- **Android:** install the APK and start it to pick your files, or copy them over USB into
  `Android/data/local.preservation.chaosrings/files/`, in an `ios/`, `android/` or `vita/` folder.
- **iPhone / iPad:** sideload the `.ipa` and start it to pick your files. Or copy them into the
  app's folder in the Files app (or Finder's Files tab), in an `ios/`, `android/` or `vita/` folder,
  then tap *Look again*.

The README's "What you need" lists which releases of the game work and what each one needs.

## Good to know

- **No game data is included.** You need your own copy; the port reads it at run time.
- **Cheats** are saved in `settings.ini` with your other options, not in your saves.
- **Tested on:**
  - Linux: played.
  - Windows: under Wine.
  - iOS: an iPhone Duo (setup, Vita dump unpacking and decryption, both screens).
  - macOS and Android: built by CI, not yet run on real hardware. Reports are welcome.
- **DLSS** isn't in these builds (NVIDIA's library can't ship with GPL code); you can build it
  yourself (README, Building from source).
- Licence GPL-2.0-or-later (the macOS and iOS apps are GPL-3.0 because of MoltenVK). A fan
  preservation project, not affiliated with Square Enix or Media.Vision.
