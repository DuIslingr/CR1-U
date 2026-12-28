# What CR1:U adds

Everything CR1:U adds on top of the original game, and where to find it. Every addition is an option; the original's
behaviour is the default unless a line says otherwise. **Options > Display > Original Presentation** puts every display and
graphics option back to the original's look. For playing the game, see the [README](../README.md).

## Your copy of the game

- Plays from any one release: the iPad 1.0.1, iPhone 2.2.0, Android 1.1.1 or PlayStation Vita copy - several combine, the
  iOS copy as the game and the others adding to it (**Options > Game > Vita Assets / Android Assets**).
- A first-start setup puts your copy in place: an `.ipa` or `.app`, the APK and OBB (or `.xapk` / `.apks`), Vita3K's
  install, the game's folder or a NoNpDrm dump (decrypted on the spot), on desktops and phones.
- Portable by default: your settings, saves and log in `user/` beside the program.
- Vita and iOS save import (**Options > Game > Import Vita/iOS Saves**, on the title screen).
- RecompLauncher support: one-step setup from the launcher (`--prepare --game=<copy>`), and everything kept in its data
  folder.

## Picture

- Vulkan 1.3 renderer (OpenGL 3.3 / ES 3.0 as well) at any resolution, windowed, fullscreen or borderless (**Options >
  Display**; F11 or Alt+Enter for the session).
- Frame rates of 30, 60, 120, 144 or unlimited, with the movement drawn smoothly between the game's own 20 steps a second
  (**Options > Display > Frame Rate**).
- The layouts of every release: iPad 4:3, iPhone 3:2, Android 16:9, and a wide aspect up to 21:9 with the menus at the
  screen's edges (**Options > Display > Layout / Aspect**).
- Painted rooms zoomed to fill a wide screen (**Options > Display > Painted Rooms: Fill**).
- Upscaling: FSR 3.1, FSR 4 (AMD GPUs, with AMD's files), DLSS (own builds), MetalFX (Apple); render scale, MSAA, FSR
  Native AA or DLAA, sharpness (**Options > Graphics**).
- Anisotropic filtering, sharp or smooth texture filtering, rounder models (**Options > Detail**).
- A smooth, one-pass text outline (**Options > Graphics > Text Outline: Fixed**; the default).
- Phones: the menus kept clear of a camera notch or punch hole, or black bars (**Options > Display > Camera Cutout**);
  the iPhone layout on small screens and the iPad layout on large ones, following a foldable as it folds.
- HD texture replacements, made from your own copy with `--export-textures` and an upscaler (**Options > Detail > HD
  Textures**).
- HD model replacements as glTF 2.0, editable in Blender (**Options > Detail > HD Models**).
- The graphics pipelines kept between starts (`vulkan-pipelines.bin`), so later starts and new screens don't compile
  them again.

## Play

- Field and battle speeds from 2x to 5x (**Options > Game > Field Speed / Battle Speed**).
- Controller support as on the Vita, with ○ / × swappable (**Options > Game > Swap ○ and ×**); every connected pad
  usable, the one pressed last in control.
- Keyboard and mouse controls, touch on phones and touch screens; a right-stick pointer for the puzzle rooms.
- Cheats, the port's own (**Options > Cheats**): Infinite HP, Infinite MP, Max Oz, an EXP Multiplier, Always First Strike,
  No Random Battles, One-Hit Kills, a Full Break Gauge.
- Control hints on screen (**Options > Game > Control Hints**, or F3).
- Quit Game from the Options, asking first (**Options > Game**, desktop).
- The Vita release's 16 trophies, on any copy, with the Vita's notification.

## Text and sound

- The port's own text in nine languages: English, Japanese, French, German, Spanish, Simplified and Traditional Chinese,
  Korean and Russian (**Options > Game > Menu Language**).
- A fan translation of the game's text as an extra language beside the original ones (`translation/`, then **Options >
  Game > Language**).
- Your own fonts (`font/`).
- A master volume and a sound test beside the original's BGM, Sound Effects and Voice levels (**Options > Sound**).

## Command line

- `--help` lists every flag. Every display and graphics option has one, and `--set <key>=<value>` sets any `settings.ini`
  setting for one run.
