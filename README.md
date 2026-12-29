# CR1:U

**Chaos Rings, running natively on PC, Mac and phones - played from your own copy of the game.**

<a href="https://recomplauncher.com/game/cr1-u"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

CR1:U is a new, native version of *Chaos Rings* (Square Enix / Media.Vision, 2010) for Windows, Linux, macOS, Android
and iOS. It was rebuilt from scratch by studying the iPad's *Chaos Rings HD* 1.0.1, and it plays the whole game - field,
story scenes, battles, menus and all 64 puzzle rooms - from your own copy (the iOS, Android or PlayStation Vita
release), with no emulator, at any resolution and frame rate, with controller, keyboard, mouse and touch. On top of the
original it adds Vulkan rendering with FSR and DLSS upscaling, faster field and battle speeds, HD texture and model
replacements, a fan translation as a language of its own, its own menus in nine languages, Vita and iOS save import, the Vita's
trophies and optional cheats - the complete list is in [docs/FEATURES.md](docs/FEATURES.md).

> **No game files are included.** The engine is new code; it loads the game from your own copy when it starts. There is
> no art, audio, text, script or code of the game in this repository or in its downloads, and nothing made from them.
> You need your own legally obtained copy of the game. (The engine's source does contain facts read out of the original
> where it needs them, such as file names, flag numbers, screen positions and formula constants.)

> **Made with AI.** CR1:U was made almost entirely with AI - Claude (Anthropic), through Claude Code - directed, tested
> and reviewed by a human.

## Contents

- [Project status](#project-status)
- [What you need](#what-you-need)
- [Getting started](#getting-started)
- [Settings](#settings)
- [Controls](#controls)
- [Gameplay options](#gameplay-options)
- [Languages and fan translations](#languages-and-fan-translations)
- [HD textures and HD models](#hd-textures-and-hd-models)
- [Saves](#saves)
- [Where things are stored](#where-things-are-stored)
- [Reporting a problem](#reporting-a-problem)
- [For developers](#for-developers)
- [Legal](#legal) · [License](#license) · [Credits](#credits)

## Project status

| | Status |
|---|---|
| Linux (x86_64) | Supported, and where the game is played. Vulkan or OpenGL. |
| Windows (x64) | Supported; tested under Wine. Vulkan or OpenGL. |
| macOS 11+ | Built by CI, not yet played through; not yet run on a real Mac (MetalFX untried). |
| Android 7+ | Built by CI, not yet played through here; players have sent reports from their phones. OpenGL ES. |
| iPhone / iPad (iOS 15+) | Built by CI as an unsigned `.ipa`. Tried on an iPhone Duo (the setup, a Vita dump unpacked and decrypted, both screens); not yet played through. |
| The game | The whole game: field, story scenes, battles, menus and all 64 puzzle rooms, checked against the original's code and a reference playthrough. A self-playing test run reaches the final ending. |
| Releases of the game | iPad *Chaos Rings HD* 1.0.1, iPhone 2.2.0, Android 1.1.1, PlayStation Vita (PCSG00497, or in the Prequel Trilogy PCSG00457). |
| Downloads | [The latest release](https://github.com/DuIslingr/CR1-U/releases/latest) has builds for every system above, and the game is listed on RecompLauncher. |
| New and lightly tested | Menu Language's translations other than Russian are machine translations, not yet reviewed. DLSS (own builds only) has not run on an RTX card yet. |

Reports from every system are welcome in [Issues](https://github.com/DuIslingr/CR1-U/issues).

## What you need

- **A PC** running Windows 10/11 (64-bit), Linux (x86_64) or macOS 11+, with a GPU that runs Vulkan 1.3 or OpenGL 3.3 -
  or an **Android 7+** phone or an **iPhone / iPad** on iOS 15+.
- **Your copy of *Chaos Rings***, from any of these releases. One is enough:

| Release | What to have | Notes |
|---|---|---|
| iPad *Chaos Rings HD* 1.0.1 | the `.ipa`, or its unpacked `ChaosRingsHD.app` | the release the port was built from |
| iPhone 2.2.0 | the `.ipa`, or its unpacked `ChaosRings.app` | voiced; iPhone screen layout |
| Android 1.1.1 (Google Play) | the APK and `main.100.com.square_enix.chaosrings.googleplay.obb` | sharper textures, its own art |
| PlayStation Vita (PCSG00497) | the installed game (as Vita3K installs it), or a NoNpDrm dump | voices, ATRAC9 music, scripts in eight languages, lossless art; a 960 x 544 layout |

The Vita game can also come from the Prequel Trilogy (PCSG00457): its add-on holds the game's data and is merged in.

**Having more than one helps.** With several copies, the iOS one is the game and the others add to it - the Vita's
voices, music, languages and lossless art, the Android release's sharper textures and art. Each add-on can be switched
off under **Options > Game** (*Vita Assets* / *Android Assets*). Without an iOS copy, the Vita copy alone is the game;
without either, the Android release is.

## Getting started

1. **Download** the file for your system from [the latest release](https://github.com/DuIslingr/CR1-U/releases/latest)
   and unpack it anywhere you can write to. On Linux `CR1-U-linux-x86_64.tar.gz` is the main download, portable like
   the Windows `.zip`; the AppImage beside it is one file to run, its settings and saves in the per-user folder.
2. **Start** `chaosrings` (`chaosrings.exe`, `chaosrings.app`, or the AppImage).
3. If it doesn't find your game, it opens a **setup window**. Pick your copy:
   - **iOS:** the `.ipa` (or any file inside the unpacked `.app`);
   - **Android:** the APK and the OBB, both at once;
   - **Vita:** Vita3K's folder with the game installed (or its `ux0`), the game's `PCSG00497` folder, or a NoNpDrm
     dump - as a folder or packed as `.zip`, `.rar`, `.7z` or `.vpk`. Dumps are decrypted for you, as Vita3K's install
     does.

   You can add several before pressing Start. The files the port needs are **copied into the game folder** (or the
   user folder, if the game folder can't be written), so the originals can be moved or deleted afterwards.
4. **Play.**

First-start notes per system:

- **Windows:** if SmartScreen warns about an unsigned program, choose *More info*, *Run anyway*.
- **macOS:** right-click `chaosrings.app` and choose *Open* (it isn't signed).
- **Linux:** run `chaosrings` from the unpacked `.tar.gz` (or `chmod +x` the AppImage, then run it).
- **iPhone / iPad (iOS 15+):** the download's `.ipa` is unsigned: sideload it with AltStore, Sideloadly or the like
  (they sign it with your Apple ID). The first start's setup offers a file picker. Or put your copy into the app's
  folder in the Files app (*On My iPhone / iPad > Chaos Rings*, or Finder's Files tab with the device connected):
  `ios/` (the `.app`, or the `.ipa` itself - unpacked when the game starts), `android/` or `vita/`, then *Look again*.
  It runs at the display's rate (120 Hz on ProMotion screens), keeps the menus clear of the camera's notch or punch
  hole, and with **Layout: Auto** takes the iPhone layout on a small screen and the iPad layout on a large one - on a
  foldable it changes as you fold or open it. Tried on an iPhone Duo (both screens).
- **Android:** install the APK. The first start's setup works on the phone too: it picks files (an `.ipa`, the APK and
  OBB, a Vita dump packed as `.zip`, `.rar` or `.vpk` - a `.7z` has to be unpacked on a PC first); folders are copied in
  over USB. Or copy your files over USB into `Android/data/local.preservation.chaosrings/files/`, in an `ios/`,
  `android/` or `vita/` folder. **Updating from v0.4.5 or earlier:** those builds were signed with a different key -
  uninstall the old version first, once. That removes the copied game files and your saves, so keep a copy of the game
  files.

You can also put your copy in place by hand - see [Where things are stored](#where-things-are-stored).

## Settings

Everything is in **Options** (START, or V). Its pages are **Game, Sound, Display, Detail, Graphics** and **Cheats**;
switch pages with **L / R** (PgUp / PgDn, or Q / E). The defaults are the original's presentation, drawn at 60 frames a
second (on iOS, at the display's rate); **Original Presentation** on the Display page puts every display and graphics
option back.

**Game**

| Setting | Choices |
|---|---|
| Language | the game's text language, as the original's option: Japanese or English, or all eight where your copies carry them (with the iPad 1.0.1 copy as the game, a *Text Language* row beside it lists them), and a fan translation after them |
| Menu Language | the port's own text: Auto (follows the text language), or one of [nine languages](#languages-and-fan-translations) |
| Environment Effects | On / Off (the original's) |
| Lock Screen Orientation | On / Off (the original's) |
| Control Hints | On / Off - the key help and status overlay (also F3) |
| Import Vita/iOS Saves | Choose Folder (Android: Choose Archive) - on the title screen's Options only, see [Saves](#saves) |
| Vita Assets / Android Assets | the add-on copy in use - its folder's name: one found in `vita/` / `android/`, or one Enter picks (on Android there is no folder dialog: the game folder's `vita/` / `android/`) - or Off (Left / Right turns it on or off, from the next start) |
| Field Speed / Battle Speed | Off, 2x, 3x, 4x, 5x - see [Gameplay options](#gameplay-options) |
| Swap ○ and × | Off (○ confirms, as on the Vita) / On |
| Instruction Manual | the original's manual |
| Reset Data / Return to Title | the original's: Reset Data on the title screen (asked twice), Return to Title during play |
| Quit Game | asks first, then quits (desktop) |

**Sound** - Master Volume, BGM, Sound Effects and Voice (a voice line plays at the new level), and a Sound Test.

**Display**

| Setting | Choices |
|---|---|
| Resolution | 1024 × 768 up to 3840 × 2160 (in a window, those that fit your display); Desktop when Borderless |
| Display | Window, Fullscreen, Borderless (F11 or Alt+Enter switch for this session; the next start uses the one set here) |
| Aspect | 4:3 or Wide (up to 21:9; the menus stay at the screen's edges, as the later widescreen release does) |
| Layout | Auto (follows your copy), iPad (4:3), iPhone (3:2), Android (16:9) |
| Painted Rooms | Original, or Fill - the painted rooms zoomed to cover a wide screen |
| VSync | On / Off |
| Frame Rate | 30, 60, 120, 144 or Unlimited. The game runs at its own 20 steps a second; the port draws the movement in between. |
| Camera Cutout | phones, in place of Resolution, Display and Aspect: Avoid (the menus clear of the notch or punch hole), Black Bars (the whole picture clear of it), Ignore |
| Original Presentation | every display and graphics option back to the original's |

**Detail**

| Setting | Choices |
|---|---|
| HD Textures / HD Models | On / Off - your replacements, see [HD textures and HD models](#hd-textures-and-hd-models) |
| Smooth Models | Off, Smooth, Smoother - rounder models (4x / 9x triangles), hard edges kept |
| Anisotropic Filtering | Off, 2x, 4x, 8x, 16x - textures stay sharp on floors and walls seen at an angle |
| Texture Filtering | Smooth, or Sharp (the world's textures as square pixels up close; menus stay smooth) |

**Graphics** (these need the Vulkan renderer, so not on Android)

| Setting | Choices |
|---|---|
| Render Scale | 50, 67, 75, 100, 125, 150 or 200 % - the frame rendered smaller or larger, then scaled to the window |
| Anti-aliasing | Off, 2x / 4x / 8x MSAA, FSR Native AA, DLAA |
| Upscaler | Off, FSR 3.1 (built in), FSR 4 (Linux and Windows), DLSS (own builds only), MetalFX (macOS 13+ / iOS 16+) |
| Upscale Mode | Native AA (DLAA with DLSS), Quality, Balanced, Performance, Ultra Perf. |
| Sharpness | FSR's sharpening strength, 0 - 100 % |
| Text Outline | Original (the game's eight offset copies) or Fixed (one smooth outline; the default) |

Notes on the upscalers:

- **FSR 4** (Linux and Windows, AMD RX 6000 series or later) needs AMD's own files in the `fsr4/` folder of the game
  folder; AMD's licence doesn't let the port include them: `amd_fidelityfx_loader_vk.dll` and
  `amd_fidelityfx_upscaler_vk.dll` from AMD's
  [FSR SDK 2.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0)
  (`Kits/FidelityFX/signedbin/`), and `amdvkffx64.dll` from AMD's Windows driver package. Its `README.txt` says where
  each comes from. On Linux they run natively through [ffx-vk-linux](https://github.com/DuIslingr/ffx-vk-linux)
  (`libffx_vk_linux.so`, in the same folder), no Wine. Without them you have FSR 3.1.
- **DLSS** isn't in the downloads: NVIDIA's library is proprietary and can't ship with GPL code. You can build it in for
  your own use ([docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)).
- **MetalFX** (macOS 13+) is built but hasn't been tried on a real Mac yet.

**Fonts:** the game draws its text in the system's fonts - Arial's widths (Arial, Liberation Sans or Arimo) and a CJK
font (Noto Sans CJK, Hiragino, Yu Gothic) for Japanese, Chinese and Korean. To use your own, put `.ttf` / `.otf` / `.ttc`
files in the game folder's `font/`: one with CJK characters replaces the CJK font (a second named `...bold...` the
Japanese bold), one without replaces Arial. Its `README.txt` has the details; with the folder empty nothing changes.

## Controls

A controller plays as the Vita release does. The face buttons go by position, so on an Xbox pad ○ is B, × is A, △ is Y
and □ is X. ○ confirms and × cancels, as in the Japanese release; **Options > Game > Swap ○ and ×** turns that round.
Every connected controller works; the one pressed last is in control. Tested with a Steam Controller (through Steam
Input).

| Button | On the field | In menus and dialogue | In puzzle rooms |
|---|---|---|---|
| Left stick / D-pad | walk (the stick past half way runs; the D-pad runs, as on the Vita) | move the cursor (held, a list repeats) | walk |
| ○ | examine / talk | confirm, turn the page | examine |
| × | - | cancel, back | - |
| △ | open the Camp (the Vita copy: the corner bar - D-pad or stick picks, ○ presses, × shuts) | close the Camp (not in the Vita copy: × does) | open the Camp |
| □ | - | skip a scene's text (until a choice); hold for a fast staff roll | use the pair's ability |
| L / R | - | previous / next page; the Camp's categories, member and Status views, the shop's member, a count (held, it repeats) | - |
| START | Options | close Options | restart the puzzle |
| SELECT | the corner bar (Camp, Save, Map, encounters) | - | the puzzle's help |
| Right stick / R3 | - | - | a touch pointer: the stick moves it, R3 held is the finger (lift and swipe blocks, tap anything) |

**Keyboard**

| Key | What it does |
|---|---|
| W A S D (Shift runs) | walk; in menus, the cursor, as the arrow keys |
| E / Enter / Space | examine, confirm, turn the page |
| Esc / Backspace | cancel, back, answer No (on the field and the title, Esc and Android's Back ask before quitting) |
| K | the Camp |
| R | the corner bar; J switches this pair's encounters once skill 170 is known |
| X | skip a scene's text |
| V | Options |
| PgUp / PgDn (Q / E in Options) | pages |
| T, F5, F6 | puzzle rooms: the ability straight ahead, retry, help |
| F3 | Control Hints on / off (also **Options > Game**; saved between runs) |
| F11 or Alt+Enter | windowed / fullscreen for this session - the fullscreen kind last chosen in **Options > Display**, borderless at first; the next start uses the Display set in Options (desktop only) |

**Mouse and touch**

- The mouse does everything the original takes by touch: plates, buttons, the dialogue, the corner button; drag to push
  a block in puzzle rooms.
- Touch (or the mouse) works as in the original: put a finger down anywhere on the field and drag - a pad appears there
  and the leader walks the way you point, running when you pull further. Next to something you can use, the "!" button
  in the bottom right corner (or a tap on the "!" above it) examines or talks.

## Gameplay options

Under **Options > Game**:

- **Field Speed** - walking the field 2x to 5x as fast; scenes, talk and menus keep their pace. `--field-speed <n>` for
  one run.
- **Battle Speed** - battles 2x to 5x as fast. `--battle-speed <n>` for one run.
- **Control Hints** - the key help and status overlay.
- **Quit Game** - asks first, then quits (desktop).

**Cheats** (**Options > Cheats**; the port's own, off by default, kept in `settings.ini` with your other options, not in
your saves): Infinite HP, Infinite MP, Max Oz, an EXP Multiplier (2x, 3x, 5x or 10x), Always First Strike, No Random
Battles (the story's battles still come), One-Hit Kills and a Full Break Gauge.

**Trophies:** the Vita release's 16 trophies unlock as you play, whichever copy is the game, with a notification like
the Vita's. Their names and pictures come from the Vita copy when you have it.

## Languages and fan translations

**Language:** the game's own text. The iPad 1.0.1 copy has Japanese and English; the Vita copy carries eight languages
(Japanese, English, French, German, Spanish, Simplified and Traditional Chinese, Korean). `--language <0-8>` starts in
one (`chaosrings --help` lists the numbers).

**Menu Language:** the port's own text - its options, the first start's setup and the Vita and iOS save import - in English,
Japanese, French, German, Spanish, Simplified and Traditional Chinese, Korean and Russian. Auto, the default, follows the
text language (and the fan translation's while it is chosen). The Russian wording is metastigma's; the others are machine
translations, not yet reviewed, so corrections are welcome. A `lang/<code>.po` file in the game folder or the user
folder is used over the built-in one, so you can fix or add a language yourself.

**Fan translation:** metastigma's [Russian translation](https://forum.zoneofgames.ru/topic/72457-chaos-rings/) (a
rePatch for the Vita release, PCSG00497) is a language of its own here rather than a replacement. Put it into
`translation/` in the game folder and choose **Русский** after the game's own languages in **Options > Game >
Language** (or *Text Language*; a translation into a language the game already has is named "... (fan translation)").
English and the rest stay as they were: the game's files aren't touched, and the translation's text and redrawn art
(message window, menu names, titles) are read from it only while it is the language. It works over the iOS copy, the
Vita copy or both (the Vita copy as the game shows its translated title screens too). It can be:

- the translated files themselves - `sys.evt` and the areas' `.evt` files (plus any redrawn `.gxt`) - in a folder named
  by its language, such as `translation/ru/`;
- its rePatch folder (`PCSG00497/`, with `CR1/resources/cr1.psarc` in it);
- the `.7z`, `.rar` or `.zip` it comes in, dropped into `translation/`: unpacked into `translation/ru/` on the next
  start (the archive can then go).

A line the translation lacks shows in English. `--translation <folder or cr1.psarc>` (or `CR_TRANSLATION`) gives one from
elsewhere; `--language 8` starts in it.

## HD textures and HD models

You can make sharper textures and better models from your own copy. They are for personal use: what you make comes from
the game's art, so keep it out of anything you share.

**HD textures**

1. `chaosrings --export-textures` writes every picture to `textures/export/`.
2. `python3 tools/hd_textures.py <game folder>` upscales them into `textures/hd/` with waifu2x or Real-ESRGAN (needs
   Python 3 with NumPy and Pillow). Any upscaler or image editor works too: save the result under the same name.
3. Start the game: with `textures/hd/` present, HD Textures turns on (**Options > Detail**).

**HD models**

`chaosrings --export-models` writes every model as glTF (`.glb`) to `models/export/`, ready for Blender, animations
included. Edit one, keeping its armature, save it to `models/hd/<package>.glb` and switch on **Options > Detail > HD
Models**.

The rules - sizes, names, the Vita's `.cralias` links, what the model loader reads - are in
[docs/HD_ASSETS.md](docs/HD_ASSETS.md).

## Saves

The four pairs share one save, `data.dat`, as 2.2.0 keeps it; the port's earlier per-pair saves (`save1.dat` ...
`save4.dat`) are folded into it once, the files kept. `resume.dat` holds the resume point.

**Vita and iOS saves:** bring your Vita or iPhone / iPad progress over. On the title screen open **Options > Game > Import Vita/iOS Saves**, choose
the folder of your decrypted Vita saves or your iOS saves, and confirm. On Android, which can't pick folders, choose a
`.zip`, `.7z` or `.rar` of that folder instead. Your current saves are backed up first, and no Python is needed. CR1
supports level 100. Details and an optional command-line converter: [docs/VITA_SAVES.md](docs/VITA_SAVES.md).

## Where things are stored

**Your files** - settings (`settings.ini`), saves and the log (`chaosrings.log`) - go in a `user/` folder beside the
program, so deleting the game folder removes them and the folder can be moved or copied whole. Where that folder can't
be written (a system install), for the AppImage, on phones, and for a macOS `.app` unless `user/` is beside it or
`--portable` is given, they go to the per-user folder instead:

| System | Per-user folder |
|---|---|
| Linux | `~/.local/share/preservation/ChaosRingsHD/` |
| Windows | `%APPDATA%\preservation\ChaosRingsHD\` |
| macOS | `~/Library/Application Support/preservation/ChaosRingsHD/` |
| Android | the app's private storage, `/data/user/0/local.preservation.chaosrings/files/` - only the app can reach it (not a file manager or USB, unless the phone is rooted), and uninstalling the app removes it; no `preservation/ChaosRingsHD/` folder is made there or in `Android/data/`, which is the game folder (below), not the save folder |
| iOS | the app's private `Library/Application Support/preservation/ChaosRingsHD/` (not shown in the Files app) |
| Started from [RecompLauncher](https://recomplauncher.com) | `recompdata/` in the game's folder - it wins over all the others |

The first portable start copies the saves (`.dat`) and `settings.ini` of an earlier per-user install (they stay there
too). Under RecompLauncher everything stays in its data folder: settings, saves and the log in it, your copy and the
game folder's places in its `game/`.

With Vulkan, the user folder also keeps `vulkan-pipelines.bin`, so later starts and new screens don't compile the
graphics pipelines again. It is safe to delete; a new GPU or driver starts it afresh.

**The game folder** is the folder holding `chaosrings` (`chaosrings.exe`, the `.AppImage`, or `chaosrings.app`); on
Android `Android/data/local.preservation.chaosrings/files/`, on iOS the app's folder in the Files app, and under
RecompLauncher `recompdata/game/`. To put your copy in by hand instead of the setup, give it one folder per release (the
downloads already have these folders, each with a `README.txt`):

```
<game folder>/
├── ios/          ChaosRingsHD.app/ (iPad 1.0.1), ChaosRings.app/ (iPhone 2.2.0), Payload/... as unpacked - or the .ipa itself, unpacked there when the game starts
├── android/      the OBB and the 1.1.1 APK (or the APK's classes.dex) - or its .xapk / .apks, unpacked there when the game starts
├── vita/         PCSG00497/ as installed - or a NoNpDrm dump's app/ (and addcont/), decrypted there when the game starts
├── translation/  optional: a fan translation, or the archive it comes in
├── fsr4/         optional: AMD FSR 4's files
├── font/         optional: your own fonts
├── textures/     optional: export/ and hd/ for HD textures
├── models/       optional: export/ and hd/ for HD models
└── user/         your settings, saves and log
```

- A hand-placed `.ipa` or Android `.xapk` / `.apks` is unpacked once, under a progress window, by the start that finds
  it - which then goes on with it (listed in that folder's `.cr1.unpacked`, so it isn't unpacked again); it can be deleted
  afterwards. A Vita dump in `vita/` is decrypted the same way and needs room for the decrypted copy.
- `android/` can be shared with the other ports, so a bundle dropped there is unpacked only when it shows it is Chaos
  Rings': the OBB is in it, or the package `com.square_enix.chaosrings.googleplay` is its file name or an entry's name
  (`com.square_enix.chaosrings.googleplay.apk`, `Android/obb/com.square_enix.chaosrings.googleplay/`), or its
  `manifest.json` / `info.json` / `meta.sai_v2.json` names it. Any other (only a `base.apk` in it, under a name of its
  own) is skipped and listed, so it isn't tried again: choose it in the setup instead (its APK is checked there), or
  unpack its APK into `android/` beside the OBB by hand. A bundle's APKs are written under the package's name
  (`com.square_enix.chaosrings.googleplay.base.apk`), so another port's `base.apk` there is left alone.
- Each release may sit one or two folders down (as it was unpacked or installed), and the folder names below `ios/`,
  `android/`, `vita/` and `translation/` don't matter - but for names ending in `.part`, `.old` or `.cr1`, which the
  setups keep for copies being made or set aside: such a folder is never read as a copy, and a `<name>.cr1/` is renamed
  `<name>/` by the next start where that name is free.
- Older places still work too: `dataHD/`, `data/`, `ChaosRingsHD.app/` or `Payload/` straight in the game folder.
- For a copy kept elsewhere, use `--data`, `--vita` or `--android` (below), or pick the folder in **Options > Game**.
- If nothing is found, the game tells you where it looked; put the files in and choose *Look again*.

All four ports (CR1:U, CRO-U, CR2-U, CR3-U) find their copies the same way.

**Command line** (`chaosrings --help` lists everything): `--windowed`, `--fullscreen`, `--borderless`,
`--resolution <W>x<H>` or `--width` / `--height`, `--widescreen`, `--layout auto|ipad|iphone|android`,
`--fill-paintings`, `--fps <n>`, `--no-vsync`, `--renderer vulkan|gl`, `--render-scale`, `--msaa`, `--sharpness`,
`--upscaler off|fsr|fsr4|dlss|metalfx`, `--upscale-mode`, `--hd-textures`, `--smooth-models` and `--original` (for this
run; Options keeps its own); `--language <0-8>`, `--field-speed`, `--battle-speed` and `--no-environment-effects`;
`--data <iOS data>`, `--vita <PCSG00497 folder or cr1.psarc>|none`, `--android <folder>|none` and
`--translation <folder>` (a copy somewhere else; the variables `CR_DATA`, `CR_VITA`, `CR_ANDROID` and `CR_TRANSLATION`
do the same; `none` starts without that add-on); `--portable`, `--per-user` and `--user-dir <folder>` (where your files
go); `--set <key>=<value>` (any `settings.ini` setting for one run, not saved unless you change it in Options); and
`--game <copy>`, which puts a copy in place as the setup does, once, then starts. For launchers,
`--prepare --game=<copy>` does that alone, without a window, printing `progress <0-1> <text>` lines (exit code 0 = set up
or already, 1 = failed or another setup is running, 2 = bad arguments - no copy and none set up, or not a copy of the
game - 3 = cancelled). This is RecompLauncher's setup step.

## Reporting a problem

Some common problems first:

- **"No copy found" / the setup opens every time:** check the folder layout above; the program lists where it looked.
  A release can be one or two folders down, not deeper.
- **A Vita dump isn't picked up:** a dump in `vita/` is decrypted when the game starts and needs room for the decrypted
  copy. An archive (`.zip`, `.rar`, `.7z`, `.vpk`) has to go through the setup.
- **Vulkan doesn't start:** the game falls back to OpenGL by itself; `--renderer gl` forces it.
- **FSR 4 isn't offered:** **Options > Graphics** says why next to the Upscaler, and the game's log says which FSR AMD's
  files picked; without AMD's driver DLL only FSR 3.1 is available.
- **An HD texture doesn't show:** a picture whose shape doesn't fit is skipped, and the log says which and why (see
  [docs/HD_ASSETS.md](docs/HD_ASSETS.md)).

Otherwise open an [issue](https://github.com/DuIslingr/CR1-U/issues) and say what you did, what you expected and what
happened. Attach `chaosrings.log` from your [user folder](#where-things-are-stored) (on iOS it is in the app's folder in
the Files app; on Android in the game folder, `Android/data/local.preservation.chaosrings/files/`, beside `ios/` and
`android/`), say where in the game it happened and, if you can, add a save from just
before it (`data.dat`). Mention which copy of the game you use, your system, GPU and driver.

**Never attach game files** or your copy of the game.

## For developers

CR1:U is C++17 on SDL3, with Vulkan and OpenGL renderers; it builds with CMake for all five systems, and every push is
built by CI. How to build it, the tests, the tools and the reverse-engineering setup are in
**[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)**; the other documents in [docs/](docs/) cover the technical details.

## Legal

CR1:U is a fan preservation project. It is not affiliated with, endorsed or sponsored by Square Enix or Media.Vision.
*Chaos Rings* and all related names, characters and game content are their trademarks and copyrights. This repository
contains no game assets; you supply the game yourself.

## License

CR1:U's own work, by DuIslingr, is under the GNU General Public License, version 2 or (at your option) any later
version - see [LICENSE](LICENSE). The macOS and iOS apps are GPL-3.0, because MoltenVK (and the macOS app's Vulkan
loader), which they carry, are Apache-2.0. A build with DLSS links NVIDIA's proprietary library and is for your own use
only. Third-party components keep their own licences - see [THIRD_PARTY.md](THIRD_PARTY.md).

## Credits

CR1:U stands on a lot of other people's work.

**The base**

- CR1:U is where the engine began. [CRO-U](https://github.com/DuIslingr/CRO-U) (*Chaos Rings Ω*), CR2-U and CR3-U grew
  from it and share it, and fixes travel between them - several here came from CRO-U.

**Contributors**

- **[metastigma](https://github.com/metastigma)** - fixes, reports, testing, the Russian fan translation and the Russian
  menu text; several features came from their forks (the controller hot-plug, F11 / Alt+Enter, the Text Outline option,
  smoother menu fades, the Camp's face boards on Back, the smooth battle loops), and they asked for the Menu Language
  and the plain-file translation.
- **[Xarishark](https://github.com/Xarishark)** - RecompLauncher support: the launcher's setup step, its data folder and
  settings.
- **[aspendable](https://github.com/aspendable)**, who reported the crystal puzzle rooms' taps, and everyone else who
  reported a problem in [Issues](https://github.com/DuIslingr/CR1-U/issues).

**Code used or ported** (each under its own licence, see [THIRD_PARTY.md](THIRD_PARTY.md))

- **FAAD2** 2.11.1 (Nero AG and contributors) - AAC music; **LibAtrac9** by Alex Barney - the Vita's ATRAC9 voices and
  music; **vgmstream**'s HE-VAG prediction table - the Vita's sound effects.
- **AMD FidelityFX / FSR SDK** 2.4.0 - FSR 3.1's GPU passes and FSR 4's API headers; **ffx-vk-linux** - AMD's FSR 4 DLLs
  on Linux.
- **stb** (stb_truetype, stb_vorbis, stb_image, stb_image_write) by Sean Barrett - fonts, the Android release's Ogg
  Vorbis music, the HD models' pictures; **cgltf** by Johannes Kuhlmann - the HD models.
- **SDL** 3.5.0 (commit 59ccf612, built from source on every platform), **zlib**, **libarchive** - the window, input and
  sound; Android's and Windows' compression; the setup's archives.
- **Vulkan loader** and **MoltenVK** (Khronos) - Vulkan on macOS, and MoltenVK on iOS.
- **Vita3K** - the setup's Vita program (SELF) decryption follows its `packages/sce_utils.cpp` (GPL-2.0-or-later). The
  Vita file-system (PFS) decryption is the project's own, written from a description of the format (CR3-U's clean-room
  rewrite).

**Studied** (nothing of theirs is included)

- The iPad 1.0.1 program (with its own symbols), the iPhone 2.2.0 program, the Vita's `eboot.bin` and the Android
  release's native libraries, read from the developers' own copies, and a recording of the Vita release being played -
  what the port is checked against ([docs/REFERENCE_VIDEO_CHECKS.md](docs/REFERENCE_VIDEO_CHECKS.md)).

**Tools** - **[Ghidra](https://ghidra-sre.org/)** and LLVM's `llvm-nm` / `llvm-objdump` (reading the original programs),
**Vita3K** (the reference recording), **Blender** (the HD models' round trip), **waifu2x-ncnn-vulkan** and
**Real-ESRGAN** (the HD texture upscaler), **Python** with NumPy and Pillow.

**Made with AI** - CR1:U was made almost entirely with AI - Claude (Anthropic), through Claude Code - directed, tested
and reviewed by a human.
