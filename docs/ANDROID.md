# The Android release (1.1.1)

Notes from the Android APK (Chaos Rings 1.1.1), read with `tools/re_setup_android.sh <unpacked
APK>` (Ghidra; output in `re/android/`, never committed). Nothing of the APK is in this repository.

## What the APK holds

| File | What it is |
|---|---|
| `lib/armeabi/libchaosrings_native.so` | the game: the iOS code base, Thumb (GCC), **1660 functions exported by name** - ~455 of them names 1.0.1's symbols lack (the voiced release's battle voices, statics) |
| `lib/armeabi/libmc_eruption_for_android_jni.so` | MascotCapsule eruption, the 3D engine (as on iOS) |
| `lib/armeabi/libsobridge.so`, `assets/libparser.so` | a loader and an encrypted library it unpacks at run time (entropy 8.0; licence / anti-tamper, not read here) |
| `classes.dex` | the Java shell: the activity, Google Play licensing (LVL) and the APK Expansion downloader |
| `assets/00000`, `00001` | two OpenType (CFF) fonts (the same as Omega's APK) |
| `assets/loading.mct` | the loading picture |

The game's data is **not** in the APK: it comes as a Google Play expansion file
(`main.100.com.square_enix.chaosrings.googleplay.obb`, 1,018,269,756 bytes): the game's 1380 files
one after another, **with no table of its own**. The table is in `classes.dex`: a Java class's
constructor fills a `String[1380]` with the names, one const-string at a time, and two `int[1380]`
arrays (fill-array-data payloads) hold each file's size and CRC-16; a file's offset is the sizes
before it added up, and they add up to the OBB exactly. `cr::ObbArchive`
(`engine/src/assets/obb.cpp`) reads the table out of your APK at run time; `crtool obb <obb> <apk>
[name -o out]` lists, checks or extracts. `FileDownLoadAndCheckProc` is empty here.

The event files (the 27 areas' `.evt` and `sys.evt`) are stored scrambled: `file_load_malloc`
(0x39980; `fldread_evt_init2`, the `sys.evt` load) XORs every other byte from 0x1000 on with a
21-byte key (61 19 4a ed 04 a7 a1 48 5a 6f 44 b9 d9 ed 74 da 75 9c d8 f5 3f, in turn: byte 0x1000 + 2k
with key[k % 21]); `file_load_malloc2` (everything else) reads as stored. `ObbArchive::read` does
the same, so an `.evt` comes out as 2.2.0's (the scripts decode: `tools/evt.py --check`).

The files: the voiced, multi-language 2.2.0 data plus 148 `_15` pictures (the 1.5x screens' art),
`window_cutin_480 .. 1366`, and the iPhone's own art; every texture as RGB / RGBA or a palette - no
PVRTC - and the music as `j001m01.mca` .. `j001m30.mca` (29: no 07), Ogg Vorbis after a 1 KB header (the other
`.mca` files are animations, as on iOS).

`--android <folder | main.*.obb>` (or `CR_ANDROID`, or Options, Game, Android Assets; saved as
`android=`; Left / Right there turns it off - the copy found in `android/` too -, saved as `android=none`,
which leaves an Android copy that is the whole game in use) adds it as a source: a picture the data lacks, or one of the same size, comes from it,
and a model package's textures when it holds as many of the same sizes (the meshes stay the
data's); the music plays from its Ogg Vorbis tracks (stb_vorbis) before the iPad's AAC (the Vita's
ATRAC9 still first), looping at the Android build's own points (`setbgm_caf`'s table at 0x98f70,
the sample `SndBgmPlayerCallback` seeks back to; -1: bgm30 and bgm31 play once - and Android has
no bgm31, which stays the iPad's). The folder must hold the OBB and the APK (or the APK's `classes.dex`); the one whose table adds up to the OBB is the
one used.

With no iOS data (and no Vita copy) the same folder is the whole game (`--data` or `--android`):
the files by their names, an iPad-only `_hd` picture by the plain one, the voice banks streamed
from inside the OBB (`SoundSystem::setLocator`), the music its Ogg Vorbis; it runs as 2.2.0's data,
with the iPhone layout. Missing next to the iPad: the debug areas `j001_t91` / `j001_d91` (unused)
and the iPad's AAC music (the Ogg tracks stand in, bgm31 aside).

## The screen

As Omega's Android build (`docs/ANDROID.md` of CRO-U has the details): `is_iPadDisplay` 0 (the
iPhone code path), the 480 x 320 screen at 1.0, 1.5 (`_15` art, from 720 x 480) or 2.0 (`_hd`,
from 960 x 640) and centred; the message window's cut-in strip per screen width
(`window_cutin_854`, `_1280`, ...), `window_15`, `window_char_15`.

The port's Layout: Android (Options, Display, or `--layout android`) draws the iPhone layout
centred on a 16:9 screen (the window's aspect in widescreen) as a 720-tall phone at 2x would,
and, with `--android`, the message window's strip as `draw_win` does: `window_cutin_<w>` for
the screen's width 1:1 from its left edge at y 2 y + 20 (`get_draw_win_point`), the parchment's
name streak (512, 120, 196, 40) over it at (x, y + 16) (`get_draw_namewin_point`); none above
1366 wide in the original. The port stretches the largest strip for wider screens. The Android
atlas needs this separate parchment in every layout, including Auto / iPhone and when used as
an add-on over iOS data; its atlas alone has only the name streak and a partial panel.

Not everything is centred: `_menub_mainPut` (decomp.c 39354) adds or subtracts the centring
offset over the 2D scale (gac +0x3d14c / +0x3d150 over +0x3d154; (80, 20) tex2d units on a
1280 x 720 phone) so the battle's Break badge (- ox, - oy: top left), the pair's rows (- ox,
+ oy: bottom left) and the banner (- oy: top) sit on the phone's own edges, as Omega's 1.1.6
does. The port's Android layout does the same through `androidEdgeX` / `androidEdgeY` (0 in the
other layouts). `btlbreak_effect_prc` (22931) puts the first stripe and "Player" at (- ox, - oy)
and the second and "Enemy" at (+ ox, + oy), as the port now does; the command pages slide 480,
120 a frame (`_menub_mainPrc` on a Retina, iPad or 720 x 480 screen; 320 below). Not done yet: the
field's corner pieces, the message's marks, the side portraits and the like (Omega's list) are
unchecked in 1.1.1.

## Other differences

- The voiced release: `btl_voice_*`, `voicebtl.bin` / `voiceevnt.bin`, `NDKGetLanguage`.
- Stereoscopic 3D (`getStereoDevice`, `setStereoMode`), the back key, pause / resume.
- Names 1.0.1's symbols lack, among them `btlcalc_attack_hit`, `btlcalc_zoku_0203`,
  `btlcalc_zoku_dmg`, `btlcalc_rand_dmg`, `btlcalc_steal_item_add`, `btlai_make`, `chk_gene2`,
  `fldencount_encount_debug`, `TreasureBoxManager::*`, the puzzle classes. Carried to 2.2.0 by
  `tools/ghidra/match_functions.py --cross`, they name 121 more of its functions than 1.0.1's
  names do (cross-compiler matching: check a name against the code before trusting it).
