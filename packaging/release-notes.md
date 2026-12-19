# CR1-U v0.8.0

Fixes for players' reports from Android and desktop, safer setups in a game folder shared with the other
ports, a crash-safe Vita save import, and about 250 fixes from a review of the whole source. Everything in
the v0.7.0 to v0.7.5 notes still applies.

## What's new

- **Saves on Android:** on a fresh install, saving and settings failed with "The save couldn't be
  written". Fixed ([#12](https://github.com/DuIslingr/CR1-U/issues/12)).
- **Taps on phones** land the first time: a resting finger's tremble was taken for a slide
  ([#18](https://github.com/DuIslingr/CR1-U/issues/18)).
- **Esc and Android's Back** ask "Quit the game?" instead of closing at once
  ([#17](https://github.com/DuIslingr/CR1-U/issues/17)).
- **Android icon:** the port's own, instead of Android's robot
  ([#19](https://github.com/DuIslingr/CR1-U/issues/19)).
- **Vita / Android Assets** (*Options > Game*): the rows name the copy in use, and Left / Right turns it on
  or off (Enter on Android). With an Android copy added, the iPad title is no longer cut off by the Android
  art, and a decrypted trilogy `app/` + `addcont/` in `vita/` is found
  ([#10](https://github.com/DuIslingr/CR1-U/issues/10)).
- **Vita save import:** one closed, crashed or killed partway is finished at the next start; one that can't
  be finished leaves your earlier save in use and tells you.
- **Shared game folders:** setting up CR1-U no longer deletes or touches the other ports' copies (CRO-U,
  CR2-U, CR3-U) in a folder you share with them, including the Vita Prequel Trilogy's `PCSG00457/`.
- **Black side bars** in every layout: in the iPad layout with Widescreen off, a painted room spilled into
  one side; dims now cover the bars too.
- **Sturdier:** broken archives, damaged or modded game files, full disks and failing GPUs are refused or
  recovered from instead of crashing, hanging or losing a copy.

## Bugs the original game has too

Checked against the original's code (iOS 2.2.0), and fixed here anyway:

- Standing against a wall, you couldn't slide along it.
- A scene stopping one field effect could stop another one too.
- Save and Return to Title left for the title even when the save failed.
- A save or resume point that couldn't be deleted was ignored, and an old resume point came back.

**Every fix,** grouped by area: [docs/FIXES_0.8.0.md](https://github.com/DuIslingr/CR1-U/blob/platforms/docs/FIXES_0.8.0.md).

### Thanks

[Kryosiris](https://github.com/Kryosiris), [raththemercenary](https://github.com/raththemercenary),
[DRPC87](https://github.com/DRPC87) and [Sigfried999](https://github.com/Sigfried999) for the reports
(#10, #12, #17, #18, #19).

### Known gap

A black screen on Android with all three copies (iOS, Android and Vita) couldn't be reproduced. v0.7.4
could stop drawing after a GPU or screen error, and both of those cases are fixed here. Android now writes
`chaosrings.log` to `Android/data/local.preservation.chaosrings/files/`. If you still get a black screen,
please attach that log to [#10](https://github.com/DuIslingr/CR1-U/issues/10).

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
