# CR1-U v0.7.5

RecompLauncher support, a portable folder by default, smoother Camp and battle movement, a Quit
Game choice, and setup and desktop fixes. Everything in the v0.7.0 to v0.7.4 notes still applies.

## What's new

- **RecompLauncher:** CR1-U is in RecompLauncher's catalog, with its Easy Setup (pick your copy
  once and the launcher sets it up), the game's settings on its page, and your saves backed up.
  Under the launcher everything (the copy, saves, settings, the log) stays in its data folder.
  Every desktop download carries `recomplauncher.json` for it.
- **Portable by default:** your saves, `settings.ini`, the log and the pipeline cache go in a
  `user/` folder beside the program. Where that folder can't be written (a system install), and
  for the AppImage, a macOS app and phones, they go in your per-user folder as before. The first
  portable start copies the saves and settings of an earlier install (the originals stay where
  they were). `--portable`, `--per-user` and `--user-dir <folder>` choose for yourself.
- **Command line:** `--help` lists the options; `--set <key>=<value>` changes a `settings.ini`
  setting for one run without saving it; `--width` / `--height` beside `--resolution`;
  `--game <copy>` and `--prepare` set up a copy without a window. `--prepare` exits 0 when set up,
  1 when it failed, 2 for bad arguments or a file that isn't a copy of the game, 3 when cancelled.
- **Smoother movement:** between the game's 20 steps a second, the Camp's windows, its list
  scrolling, the battle menus and the left-hand HUD now move smoothly at higher frame rates, and a
  battle move's loop blends back to its start, so wings and weapons no longer snap each loop.
- **Text Outline** (*Options > Graphics*): *Fixed* (the default) draws one smooth outline round the
  text; *Original* keeps the game's eight offset copies. The Options row bars lost the hairline
  seam through their fades.
- **Quit Game** (desktop): a last row on the Options' first page and a fourth plate on the title
  screen, both asking first.
- **SDL 3.5.0** on every platform, so every controller is handled the same way everywhere (it was
  Windows only, for the Flydigi Vader 4 Pro).

## Fixed

- **Setup:** a tiny, cut or broken archive (zip, APK or `.ipa`) no longer crashes the setup, and a
  wrong pick no longer loses a copy already set up.
- **Android:** the app now carries its real version (it said 1.0 whatever the release;
  [#9](https://github.com/DuIslingr/CR1-U/issues/9)).
- **Camp:** going Back from Equip's or Status's member choice leaves the face boards where they
  are, instead of sliding them out and in again, as in the original.
- **Window title:** plain "Chaos Rings" in play; the map and camera status were showing in the
  title bar (seen in a Steam Deck's Desktop Mode).
- **Desktop:** the window no longer flashes at its default size before your saved video settings;
  F11 and Alt+Enter switch fullscreen for this session only, leaving the Options' choice saved.
- **Options look:** with keys or a pad, the rows and gauges are drawn as on the Vita (the cursor
  row white, the others grey); a fan translation is listed by its own name ("Русский").
- **Texture Filtering: Sharp** now applies only to the world, not to the menus' art.
- A `settings.ini` setting on the file's first line is read again.

### Thanks

- [Xarishark](https://github.com/Xarishark) for the RecompLauncher support
  ([#8](https://github.com/DuIslingr/CR1-U/pull/8)).
- [metastigma](https://github.com/metastigma) for the gradient and Text Outline work, the smoother
  Camp and battle movement, and the face-board fix (all from their
  [CRO-U fork](https://github.com/metastigma-translations/CRO-U-metastigma-0.7.4)).

### Not reproduced yet

Garrick's spear in the first cutscene was reported as drawn wrong on an Android phone, but it looks
right on every setup tried here. If you see it, please open an issue with a screenshot, your phone's
model and `chaosrings.log`.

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
