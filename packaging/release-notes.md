# CR1-U v0.8.3

Saves from the iPhone / iPad game, save import on Android, and easier-to-read Options. Everything in the
v0.7.0 to v0.8.1 notes still applies.

## What's new

- **Saves from the iPhone / iPad game:** **Options > Game > Import Vita/iOS Saves** now takes the iOS game's own
  save files (`data.dat`, `cont.dat`) as well as the Vita's. Your current saves are backed up first.
  [docs/VITA_SAVES.md](https://github.com/DuIslingr/CR1-U/blob/platforms/docs/VITA_SAVES.md#ios-saves) says which
  files to copy.
- **Importing saves on Android:** Android can't pick a folder here, so the import now asks for a `.zip`, `.7z`
  or `.rar` of your save folder (the button says *Choose Archive*). The Android
  file picker hasn't been tried on a real phone yet; reports are welcome.
- **FSR 4 is included:** the Linux and Windows downloads now come with AMD's FSR 4.1.2 files, so an AMD RX 6000
  or later can use it straight away: **Options > Graphics > Upscaler > FSR 4**. The Windows driver file it used to
  need is now optional. It is tested on Linux with an RX 7900 XTX.
- **FSR 4 on the RX 9000 series, on Linux:** the game now turns on what these cards need and includes the fix for
  their shaders. It hasn't been tried in this game on one of these cards yet; reports are welcome.
- **Options are easier to read:** the highlighted value is light instead of dark on dark, disabled rows no longer
  fade into the background, and the row labels' white outline is softer.
- **The import's result box:** its OK button has its tick and sits by the box.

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
