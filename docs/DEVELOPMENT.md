# Developing CR1:U

How to build CR1:U, test it, and find your way around the project. For playing it, see the [README](../README.md);
[ENGINE.md](ENGINE.md) has the details behind this page.

## Building

C++17, SDL3 (window, input, audio, paths), Vulkan 1.3 or OpenGL. You need a C++17 compiler; CMake downloads and builds
SDL3 (3.5.0, commit 59ccf612, SDL's development branch) itself on every platform - the system's package isn't used.

```sh
cd engine
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
build/chaosrings
```

Vulkan 1.3 is the default renderer (OpenGL 3.3 / ES 3.0 with `--renderer gl`, or when Vulkan can't start). The Vulkan back
end needs the Vulkan loader and headers and `glslc` at build time; without them CMake builds the OpenGL renderer only. Put
your copy in `engine/build/` (or wherever you start it from), as the README's
[Where things are stored](../README.md#where-things-are-stored) describes.

| Platform | How to build | Renderers and upscalers | The game folder |
|---|---|---|---|
| Linux | as above | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4 (AMD's files in `fsr4/`), DLSS (with the SDK) | the folder holding `chaosrings`, or the AppImage |
| Windows 10+ (x64) | MSVC and Ninja from a Developer prompt, the [Vulkan SDK](https://vulkan.lunarg.com/) for Vulkan - or from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw): `-DCMAKE_TOOLCHAIN_FILE=engine/cmake/llvm-mingw-x86_64.cmake` (runs under Wine). SDL3 and zlib are built by CMake | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4 (AMD's files in `fsr4/`), DLSS (MSVC, with the SDK) | the folder holding `chaosrings.exe` |
| macOS 11+ (Apple silicon and Intel) | Xcode's command-line tools, Ninja and the [Vulkan SDK](https://vulkan.lunarg.com/) (MoltenVK, copied into the `.app`); add `"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"` for both | Vulkan (MoltenVK), OpenGL 3.3; FSR 3.1, MetalFX (macOS 13+) | the folder holding `chaosrings.app` (or its `Contents/Resources/`) |
| Android 7+ (arm64, x86-64) | the Android SDK and NDK: SDL at the commit `engine/CMakeLists.txt` fetches in `android/SDL` (`git init android/SDL && cd android/SDL && git fetch --depth 1 https://github.com/libsdl-org/SDL.git 59ccf612c1ee00e3845947503ead7da3f46f6615 && git checkout FETCH_HEAD`), then `gradle assembleRelease` in `android/` | OpenGL ES 3.0 | `Android/data/local.preservation.chaosrings/files/` on the shared storage |
| iOS 15+ (iPhone, iPad; arm64) | macOS with Xcode and the [Vulkan SDK](https://vulkan.lunarg.com/) (for glslc), plus a [MoltenVK release](https://github.com/KhronosGroup/MoltenVK/releases)'s `MoltenVK-ios.tar`: `cmake -S engine -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCR_MOLTENVK=<its MoltenVK folder>`, then build `chaosrings` (unsigned: `CODE_SIGNING_ALLOWED=NO`). The CI's `.ipa` is unsigned - sideload it with AltStore, Sideloadly or the like | Vulkan (MoltenVK, linked in), OpenGL ES 3.0; FSR 3.1, MetalFX (iOS 16+) | the app's Documents: the Files app's *On My iPhone / iPad > Chaos Rings* |

- `-DCR_GLES=ON` builds the desktop game on OpenGL ES 3.0, as Android runs it (Mesa has it), to test that path without a
  device.
- **DLSS:** NVIDIA's [DLSS SDK](https://github.com/NVIDIA/DLSS) via `-DCR_DLSS_SDK=<its checkout>` (or in
  `engine/third_party/dlss/`), its runtime copied next to the game. CI builds it on Linux and Windows to prove it works
  but never uploads those builds: NGX is proprietary and the port is GPL, so a DLSS build is for your own use
  ([THIRD_PARTY.md](../THIRD_PARTY.md)). It hasn't run on an RTX card yet.
- **FSR 4:** AMD's files in `fsr4/` (the README's [Settings](../README.md#settings) and `packaging/folders/fsr4/README.txt`
  list them); `CR_FSR4_DIR` points elsewhere.
- **Music (AAC):** the system's FAAD2 when pkg-config finds it (Linux), else the bundled FAAD2 2.11.1;
  `-DCR_BUNDLED_FAAD2=ON` forces the bundled copy.
- Every push is built for all five systems by `.github/workflows/build.yml`; a `v*` tag publishes a release with
  `packaging/release-notes.md` as its notes. The files: `CR1-U-linux-x86_64.tar.gz` (the main, portable Linux download)
  with `CR1-U-x86_64.AppImage` beside it, `CR1-U-windows-x64.zip`, `CR1-U-macos-universal.zip` (the universal `.app`),
  `CR1-U-android.apk` and `CR1-U-ios-unsigned.ipa`. Each desktop zip and tarball carries `packaging/folders/` (the game folder's
  `ios/`, `android/`, `vita/` ... with their `README.txt`), `recomplauncher.json`, `tools/import_vita_save.py` and
  `docs/VITA_SAVES.md`.

## Testing

- `ctest --test-dir engine/build` runs the unit tests: the font outline, the Vita save import and its PFS reader, the
  atomic file writer, the interface text and its catalogs (`ui-text`, `ui-strings`), HD textures, Android fonts, GXT
  textures, pose blending, input cancelling, the lifecycle clock, audio and GL context recovery, ATRAC9's bit reader.
- `python3 tools/test_import_vita_save.py` tests the command-line Vita save converter (synthetic saves; CI runs it).
- `chaosrings --selftest` checks the game logic against your own copy; `CR_SELFTEST_FIELD`, `CR_SELFTEST_CONTROLS`,
  `CR_SELFTEST_MOBILE`, `CR_SELFTEST_TOUCH` and the other `CR_SELFTEST_*` switches run one part
  ([ENGINE.md](ENGINE.md#building)). `--explore n` plays the game by itself through to the final ending. Both keep to the
  per-user folder (set `XDG_DATA_HOME` to isolate a run) unless `--user-dir` or `--portable` says otherwise; `CR_SAVE_DIR`
  still moves a run's own files.
- `--capture <map> <out.bmp>` draws one frame headless (`SDL_VIDEODRIVER=offscreen`), with many `--...-view` and
  `CR_CAPTURE_*` aids for menus, battles and scenes; `CR_CAPTURE_SIZE=<W>x<H>` sets its size.
- `crtool check <data>` decode-tests every texture; `crtool gltfcheck <data> <model.bin> [file.glb]` checks an HD model's
  glTF round trip; `crtool music <data>` decodes every track. The other `crtool` commands and the analysis tools are in
  [ENGINE.md](ENGINE.md#tools).
- When a string the interface translates (`tr("...")`) moves or is added, run `python3 tools/ui_strings.py` in
  `engine/`: it brings `engine/lang/template.pot` and the `.po` catalogs up to date, and ctest checks them.
- The asset viewer (`--viewer`, `--map`, `--model`, ...) and the debugging switches are described in
  [ENGINE.md](ENGINE.md#the-asset-viewer-and-debugging).

## Environment variables

For tests and unusual setups (the command-line flags cover the rest):

| Variable | What it does |
|---|---|
| `CR_DATA`, `CR_VITA`, `CR_ANDROID`, `CR_TRANSLATION` | a copy, the Vita copy, the Android copy or a fan translation somewhere else (as `--data`, `--vita`, `--android`, `--translation`) |
| `CR_LANGUAGE`, `CR_UI_LANG` | the text language (as `--language`) and the menu language |
| `CR_RENDERER` | `gl` for OpenGL (as `--renderer`) |
| `CR_FSR4_DIR` | AMD's FSR 4 files somewhere other than `fsr4/` |
| `CR_FONT`, `CR_FONT_BOLD`, `CR_LATIN_FONT` | font files, ahead of `font/` and the system's |
| `CR_HD_TEXTURES`, `CR_HD_MODELS` | HD textures / models from another folder |
| `CR_SAVE_DIR` | saves and settings in another folder (tests) |
| `RECOMPLAUNCHER_DATA` | set by RecompLauncher: its data folder holds everything the port writes, and its `game/` is the only game folder |

The debugging variables (`CR_HD_LOG`, `CR_OP_TRACE`, `CR_CAPTURE_*`, `CR_EXPLORE_*` ...) are in [ENGINE.md](ENGINE.md).
All four ports (CR1:U, CRO-U, CR2-U, CR3-U) find their copies the same way.

## The project

| Path | What's in it |
|---|---|
| [`docs/FEATURES.md`](FEATURES.md) | what the port adds to the original |
| [`docs/ENGINE.md`](ENGINE.md) | building in detail, the tools, debugging switches, and the full status list of what the port does |
| [`docs/HD_ASSETS.md`](HD_ASSETS.md) | HD textures and models in detail |
| [`docs/FORMATS.md`](FORMATS.md) | the game's file formats and systems, as reverse-engineered |
| [`docs/ANDROID.md`](ANDROID.md) | the Android release's APK and screen layout |
| [`docs/VITA_SAVES.md`](VITA_SAVES.md) | importing Vita and iOS saves |
| [`docs/REFERENCE_VIDEO_CHECKS.md`](REFERENCE_VIDEO_CHECKS.md) | what was checked against the reference recording |
| [`docs/TRANSITION_AUDIT.md`](TRANSITION_AUDIT.md), [`LOAD_STATE.md`](LOAD_STATE.md), [`SESSION_UI.md`](SESSION_UI.md), [`STORAGE_SAFETY.md`](STORAGE_SAFETY.md) | audits: field transitions, save loading, the title and session UI, save write failures |
| [`docs/INPUT_CANCEL.md`](INPUT_CANCEL.md), [`LIFECYCLE_TIMING.md`](LIFECYCLE_TIMING.md), [`SCENE_AUDIO.md`](SCENE_AUDIO.md), [`GRAPHICS_RECOVERY.md`](GRAPHICS_RECOVERY.md) | audits: interrupted input, suspended time, scene audio, OpenGL context loss |
| `engine/` | the C++17 / SDL3 engine and `crtool` |
| `tools/` | analysis and extraction tools; they work on your own copy |
| `android/` | the Android project (Gradle) |
| `packaging/` | icons and per-system packaging files, the release notes, and the game folder's `README.txt` files shipped in the downloads |
| `recomplauncher.json` | how RecompLauncher sets the game up and starts it |

## Reverse-engineering setup

Everything is read from your own copies; nothing of them is committed. Local reverse-engineering output (`re/`,
`extracted/`) is never committed or shared.

- **iPad 1.0.1** (`ChaosRingsHD`, not stripped: the reference): `re/` is made from the binary with `llvm-nm` and
  `llvm-objdump` and `tools/annotate_stubs.py` - the commands are in [ENGINE.md](ENGINE.md#tools); `tools/dis.sh <function>`
  prints one function from it.
- **PlayStation Vita** (`eboot.bin`): `tools/vita_self.py` unwraps the decrypted SELF into an ELF, and
  `tools/ghidra/VitaSetup.java` prepares it for Ghidra's headless analyzer (`re/vita/`).
- **Android 1.1.1:** `tools/re_setup_android.sh <unpacked APK folder>` builds `re/android/` (the native libraries and
  `classes.dex`, with Ghidra); [ANDROID.md](ANDROID.md) has the notes.
- The iPhone 2.2.0 binary is read alongside; `tools/ghidra/match_functions.py` and the other Ghidra scripts carry
  function names between builds.

## Contributing

Issues and pull requests are welcome. Keep game data out of everything you send: no files from the game, no screenshots
of its art beyond what a report needs, nothing generated from your copy.
