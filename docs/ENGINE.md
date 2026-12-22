# CR1:U engine notes

The details behind the README: building, the tools, the asset viewer and debugging switches, and
the full status list - what the port does and from which part of the original. The README has
the quick start and the controls; [DEVELOPMENT.md](DEVELOPMENT.md) the build in short, the tests and the project's layout.

## Building

Targets: **Linux, Windows, macOS, Android**. One codebase: C++17, SDL3 (window, input,
audio, paths). Rendering is **Vulkan 1.3** (default) or OpenGL 3.3 core / OpenGL ES 3.0
(`--renderer gl`, and automatically when Vulkan can't start). The Vulkan back end needs the
Vulkan loader + headers and `glslc` at build time (shaders are compiled to SPIR-V and
embedded); without them CMake builds the OpenGL renderer only. All texture formats are
decoded to RGBA on the CPU, so no GPU-specific formats are needed.

A `Release` (or `MinSizeRel`) build defaults to hiding the viewer's status and key help at the
top of the screen and the key hints under the menus (`CR_RELEASE`). Options, Game, Control
Hints switches them On / Off on every platform; F3 changes the same setting. Both save the
choice as `control_hints` in `settings.ini`. `CR_CAPTURE_HUD=1` keeps the top overlay in a capture
when Control Hints is on.

Debugging switches for captures: `--settle-moving n --settle-fps 60` plays n frames on at that
rate after the capture's moment and `CR_CAPTURE_EVERY=<dir>` saves each of them (sNNNN.bmp: the
frames between the game's steps, as the window shows them); `CR_HD_LOG=1` prints each HD
replacement's hash and `CR_HD_ONLY=<hash>` uses that one alone; `CR_STAGE_LOG=1` prints the stage
camera each room takes; `CR_NPC_TRACE=<id>` (-1: all) prints an NPC's animation clock each frame;
`CR_OP_TRACE=1` prints every script instruction, native call, camera shot and frame effect (with its
record's place and angles).

`CR_SELFTEST_FIELD=1 chaosrings --selftest` runs the focused field checks: all eight party
members' walk / run poses, Confirm after pausing the model viewer, and the Ark, fourth-gate and
tower cutscene backdrops shown on `NpcMdlRead` and at the origin by `Born`, an `Anim` held while
killed, a fade drawing a killed one, and a `Born` showing it as it was left. It also checks that both halves of the loaded release's
dialogue parchment render in Auto, iPad, iPhone, Android and widescreen layouts, including when
the UI atlas comes from an add-on release.

`CR_SELFTEST_CONTROLS=1 chaosrings --selftest` checks that the Game settings toggle hides /
shows the hints and that both it and F3 save their choice and restore it when settings reload.

`CR_SELFTEST_MOBILE=1 chaosrings --selftest` checks Camp swipes, scrollbars, wheel input and
all seven equipment hitboxes in iPad, iPhone and Android layouts, with and without widescreen.
It also checks orientation settings across reloads, rapid dialogue voice replacement, and the
first puzzle's solve/exit sequence on all four routes, before and after loading a save. Run it
with each data source separately and an isolated `XDG_DATA_HOME` (it writes test settings).

Touch follows 2.2.0's primitives (one touch at a time). A message page - the field's, a battle's
talk, the Camp's notices, the title's Progress Tracker notice - turns on the press (`_PrcMsg`'s
`_pad_chk_trg_down`); its skip button is the circle `_pad_chk_circle(460, 16, 20)`. The menus'
controls (`_pad_chk_updw_box`) light while held and run on the box the touch lifts in, however far
it slid on the way (the Camp too); a list's drag, swipe or gauge is its own. In a game frame in
which the finger moved (touchesMoved's G+0x94 / 0x98, cleared at `_gameapp_prc`'s end) no control
lights or takes a lift (`App::fingerMoved`). The battle's own tests (`_pad_chk_trg_up_box0`, the
targets' `ntap1`) have no such gate; its one-tap phases - the victory's hold, the defeat, Analyze's
lines, the results - and a script's tap (Call 2001, `_pad_chk_trg_up`) take the lift.
`CR_SELFTEST_TOUCH=1 chaosrings --selftest` runs just those checks (they are in the full run too).

Vita audio supplies zero-padded superframes for LibAtrac9's Huffman lookahead and uses defined
unsigned bit operations, including zero-bit fields. `ctest --test-dir engine/build -R atrac9-bits`
checks bit reversal, sign extension and bit reads at every width and alignment using synthetic
inputs; the Vita asset checks exercise the actual ATRAC9 clips.

Music decoding (AAC): the system's FAAD2 when pkg-config finds it (Linux), otherwise FAAD2
2.11.1's `libfaad`, bundled in `engine/third_party/faad2` (GPL-2.0; sources only, from the
knik0/faad2 release tarball) and built as a static library - the macOS / Windows path.
`-DCR_BUNDLED_FAAD2=ON` forces the bundled copy; `crtool music <dataHD>` decodes every track
(the two builds agree to within 1 LSB on 0.04% of samples: float rounding).

Temporal upscalers (Vulkan): AMD FSR 3.1 is built from `engine/third_party/fidelityfx` (AMD's
GPU passes, MIT) and always available. NVIDIA DLSS / DLAA is built when
`engine/third_party/dlss` holds the DLSS SDK's NGX headers and `libnvsdk_ngx.a` (Linux x86-64);
the DLSS runtime itself isn't kept in the project - point CMake at it and it is copied next to
the game: `cmake .. -DCR_DLSS_RUNTIME=/path/to/libnvidia-ngx-dlss.so.310.9.1`. DLSS runs only on
NVIDIA RTX GPUs; elsewhere the option says why and the frame renders without it. (The DLSS
path was written against the SDK on an AMD machine: it builds, links and backs off cleanly
there, but hasn't run on an RTX card yet.)

CMake downloads and builds SDL3 (3.5.0, commit 59ccf612) itself, on every platform.

```sh
cd engine
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
build/chaosrings --data "<path to>/ChaosRingsHD.app/dataHD"
build/crtool check "<path to>/ChaosRingsHD.app/dataHD"   # decode-test every texture
```

Game data lookup order: `--data <dir>`, then `$CR_DATA`, then `dataHD/` next to the
executable (desktop) or `Android/data/<package>/files/dataHD` (Android), then (desktop)
`dataHD/`, `ChaosRingsHD.app/dataHD/` or `Payload/ChaosRingsHD.app/dataHD/` under the
current directory, so running it from the unpacked .ipa folder works.

### Platforms

Every push is built for Linux, Windows, macOS and Android by `.github/workflows/build.yml`; the
binaries are that run's artifacts (nothing of the game is in them): an AppImage, a Windows folder,
a universal macOS `.app` and an APK. The Windows build is checked under Wine (Vulkan and OpenGL, the
same frames as Linux's); macOS and Android are built in CI but not yet played on a real machine -
MetalFX, in particular, is compiled but untested.

| Platform | Build | Renderer | The game folder (its `ios/`, `android/`, `vita/`, `textures/`) |
|---|---|---|---|
| Linux | as in the quick start above | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4 (AMD's files in `fsr4/`), DLSS (with the SDK) | the folder holding `chaosrings`, or the AppImage |
| Windows 10+ (x64) | MSVC and Ninja from a Developer prompt, the [Vulkan SDK](https://vulkan.lunarg.com/) for Vulkan - or from Linux with [llvm-mingw](https://github.com/mstorsjo/llvm-mingw): `-DCMAKE_TOOLCHAIN_FILE=engine/cmake/llvm-mingw-x86_64.cmake` (runs under Wine). SDL3 and zlib are built by CMake | Vulkan, OpenGL 3.3; FSR 3.1, FSR 4 (AMD's files in `fsr4/`), DLSS (MSVC, with the SDK) | the folder holding `chaosrings.exe` |
| macOS 11+ (Apple silicon and Intel) | Xcode's command-line tools, Ninja and the [Vulkan SDK](https://vulkan.lunarg.com/) (MoltenVK, copied into the `.app`); add `"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"` for both | Vulkan (MoltenVK), OpenGL 3.3; FSR 3.1, MetalFX (macOS 13+) | the folder holding `chaosrings.app` (or its `Contents/Resources/`) |
| Android 7+ (arm64, x86-64) | the Android SDK and NDK: SDL at the commit `engine/CMakeLists.txt` fetches in `android/SDL` (`git init android/SDL && cd android/SDL && git fetch --depth 1 https://github.com/libsdl-org/SDL.git 59ccf612c1ee00e3845947503ead7da3f46f6615 && git checkout FETCH_HEAD`), then `gradle assembleRelease` in `android/` | OpenGL ES 3.0 | `Android/data/local.preservation.chaosrings/files/` on the shared storage (copy your files there over USB) |
| iOS 15+ (iPhone, iPad; arm64) | macOS with Xcode and the [Vulkan SDK](https://vulkan.lunarg.com/) (for glslc), plus a [MoltenVK release](https://github.com/KhronosGroup/MoltenVK/releases)'s `MoltenVK-ios.tar`: `cmake -S engine -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCR_MOLTENVK=<its MoltenVK folder>`, then build `chaosrings` (unsigned: `CODE_SIGNING_ALLOWED=NO`); the CI's `.ipa` is unsigned - sideload it with AltStore, Sideloadly or the like | Vulkan (MoltenVK, linked in), OpenGL ES 3.0; FSR 3.1, MetalFX (iOS 16+) | the app's Documents: the Files app's *On My iPhone / iPad > Chaos Rings* (or Finder's Files tab) |

`-DCR_GLES=ON` builds the desktop game on OpenGL ES 3.0, as Android runs it (Mesa has it): a way
to test that path without a device. Settings, saves and the log go to `user/` beside the program (portable),
else - a folder that can't be written, the AppImage, a phone, a macOS `.app` without a `user/` beside it -
SDL's per-user folder: `~/.local/share/preservation/ChaosRingsHD/` on Linux, `%APPDATA%\preservation\ChaosRingsHD\`
on Windows, `~/Library/Application Support/preservation/ChaosRingsHD/` on macOS (`cr::saveDir`, `platform/paths.cpp`).
`--portable`, `--per-user` and `--user-dir <folder>` choose; the developer runs (`--selftest`, `--capture`,
`--explore`, the exports) take the per-user folder unless told, and `CR_SAVE_DIR` still moves a run's own files.
A first portable start copies an earlier per-user install's `settings.ini` and `.dat` saves (never moves them).
`--set <key>=<value>` gives a settings.ini setting for one run; `--help` lists the player flags.
With Vulkan the user folder also keeps `vulkan-pipelines.bin`: the graphics driver's compiled
pipelines, so later starts and new screens don't compile them again (safe to delete; another GPU
or a driver update starts it anew).

DLSS: the NGX headers and library from NVIDIA's [DLSS SDK](https://github.com/NVIDIA/DLSS)
(`-DCR_DLSS_SDK=<its checkout>`, or `engine/third_party/dlss/`), its runtime copied next to the
game. CI builds and links it on Linux and Windows to prove it, but never uploads those builds: NGX
is proprietary and the port is GPL, so a DLSS build is for your own use (THIRD_PARTY.md).

FSR 4 (Linux and Windows, an AMD GPU of the RX 6000 series or later): AMD's machine-learning
upscaler, FSR Upscaling 4.1.2, is an Upscaler choice too (`--upscaler fsr4`) once its files are in
`fsr4/` in the game folder. AMD ships it for Vulkan only as its own signed Windows DLLs, whose
licence allows them to be passed on in that form under AMD's terms alone, so they aren't included:
`amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` from AMD's
[FSR SDK 2.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/tag/v2.4.0)
(`Kits/FidelityFX/signedbin/`), `amdvkffx64.dll` - FSR 4 itself - from AMD Software: Adrenalin
Edition 26.10.1 or later (the Windows driver package), and on Linux `libffx_vk_linux.so` from
[ffx-vk-linux](https://github.com/DuIslingr/ffx-vk-linux) (MIT), which maps AMD's DLLs natively, no
Wine. The game's log says which FSR AMD's SDK picked; without the driver DLL it offers only FSR 3.1
and the game says so. `CR_FSR4_DIR` points at the files elsewhere.

## Tools

```sh
tools/dis.sh _read_mdl_mem_mct            # print one function from re/disasm.txt
python3 -I tools/mct.py <out_dir> <*.mct>  # decode textures to PNG (run from tools/ or add it to sys.path)
python3 -I tools/mcm_walk.py <file.bin>    # list a model's 12 sections and records
python3 -I tools/mca.py <file.mca>         # parse animations (run from tools/)
python3 -I tools/anim_check.py <model.bin> # skinning sanity check (edge stretch), run from tools/
python3 -I tools/descx.py re/disasm.txt <binary> <func_hex> [end_hex]   # recover a loader's field tables
python3 -I tools/evt.py <file.evt> [n ...]  # disassemble event scripts (structure only, no message text;
                                            # @<offset> for EvrStart code or a Gosub target)
python3 -I tools/evt.py --check <*.evt>     # decode every script, report errors
python3 -I tools/cmp.py <file.cmp>          # field collision summary
engine/build/crtool events <dataHD> [-v]    # run every touch trigger's script, list the warps
engine/build/crtool trace <dataHD> <area> <script> [map]  # the instructions a script runs
                                            # (CR_TRACE_HOST=1: on past warps, messages and battles)
engine/build/crtool npcloads <dataHD>       # which scripts NpcMdlRead the story NPCs, and their flags
```

To regenerate `re/` from the binary:

```sh
llvm-nm --defined-only -n ChaosRingsHD > re/symbols.txt
llvm-objdump -d --triple=armv7-apple-ios --mattr=+vfp3,+neon ChaosRingsHD > re/disasm.txt
llvm-objdump --macho --indirect-symbols ChaosRingsHD | awk '/^0x/ && NF==3 {print $1, $3}' > re/stubs.txt
python3 -I tools/annotate_stubs.py re/stubs.txt re/disasm.txt
```

## The asset viewer and debugging

`--viewer` (or `--map`, `--model`, `--models`, `--maps`) opens the asset viewer instead of the
game.

Viewer controls (bring-up stage): **Tab** switches textures/models, **Left/Right** browse,
**drag** orbits, **wheel** zooms, **U** toggles Y-up/Z-up, **N/B** next/previous animation
(the rest pose is in the cycle), **Space** pauses, **-/=** halve/double speed, **Esc** quits.
Start directly in model mode with `--models`, map mode with `--maps`, at a model with
`--model <name>`, or on a field with `--map <name>` (e.g. `--map d0108`). **Tab** cycles textures → models → maps. In map mode **C** toggles the
collision overlay: floors green-grey (tinted by surface type), walls tan, with the field's
prop models in place. **B** shows the field as the game composes it: the background, the 3D
scene through the stage camera (the painting the stage record names, behind the models). **M** picks another map that shares the
collision file.

The party leader stands on every field. **W/A/S/D** walk relative to the camera; hold
**Shift** to run. Speeds, the stand/walk/run actions and the wall radius follow
`FieldPCCtrl` (see docs/FORMATS.md, "Field player"). **P** shows or hides the player and **O**
switches between the eight party field models (f001–f008). When you browse to a map, the player starts at
the map's first entrance from the warp table (or, without one, where the camera looks at the
floor). `--no-player` starts with the player hidden.


Walking into an exit takes you through it, the way the game does: the exit's script runs and its
warp loads the next room. **C** also shows the trigger boxes: magenta for exits, yellow for other
touch events. The status line shows the area, the map number and the last warp. Exits fade
the screen out and back in, as in the game. NPCs, treasure boxes and field objects stand where the event file puts them (**N** hides
them). They're solid. The game's round **!** badge appears over the one in reach, and **E** or **Enter**
examines it: chests play their lid animation, show the item you got (**E** to close) and fade
their lid out, and crystals are warp points: each one sends you
to its own entry in the warp table (some to the next room, some back to the town hall). Messages an event shows appear in a dialogue box; **E**/Enter turns the page, and you
can't move while it's open. `--capture … --message <id>` renders one message for checking. Field props are invisible occluders in the background view (translucent grey in the
3D view). `--capture <map> <out.bmp>` accepts `--at x z`, `--no-player` and `--no-props` for
checks. A new-game state
is assumed: no story flags are set, so story-gated triggers behave as at the start of the game.
`--new-game` starts where a new game does (the Ark's hall) and plays the opening. Yes/no
choices and the gate list: **Up/Down** pick, **E**/Enter confirm, Esc answers no / stays.
Entering an area runs its entry script, so first visits play their scenes: actors take their
places and walk, and the speakers' portraits appear beside the dialogue box. `--capture … --frames n`
plays n frames of scripts before capturing (pages turn every 45 frames).

Known viewer limitations: field NPCs, the leader read by Set_Prtyno, effects, unlit
alpha-model / leader materials, battle fighters (`read_mdl2`: unlit, alpha test 1) and battle stages
(`read_mdl_hd`: unlit, d0153bt's order -200 -> 1, no alpha test on RGB / PAL8_RGB8 textures and on
stages 3..6 and 9's textured Appearances) are drawn as the original's loaders leave them (lighting off:
colour 1 alone, or the colour array alone with property bit 6 - hwalSetAppearanceColor_ES1); the
stages' Appearances with user id 2000..2007 scroll their texture as `_mdl_uv` does (FORMATS.md);
nothing in play is lit (only f0000jem02 and m205a..c have lighting's bit 0, and their loaders clear it), so
the full-bright approximation (surface colour = emission + ambient + diffuse) is the model viewer's alone; effects whose colour is animated (fade in/out) are
invisible until material animation is implemented. **F** toggles smooth texture filtering
(the original uses nearest). Playback runs animations a frame a game frame - 20 frames per second, the
game's own rate (FORMATS.md; 30 was an early guess by eye) - and models are Y-up (confirmed by eye on
c101/c102/c104/m207a, 2026-10-12).

## Status in detail

- [x] Binary mapped: unencrypted, unstripped ARMv7, 2,134 named functions
- [x] Compression: HI-LZW (GIF-style LZW) — `tools/hilzw.py`
- [x] Textures (`.mct`): all 441 decode, all 9 pixel formats incl. PVRTC — `tools/mct.py`
- [x] Music (`.caf`): plain AAC-LC, no RE needed
- [x] Model packages (`.bin`) and `MCM_` models: all 12 sections mapped; vertex/index
      buffers, skin data and the render-vertex→position remap decoded. 335/335 packages
      load (4,169 meshes, ~454k triangles) — `crtool models`, viewer model mode
- [x] Skeleton (TransformTree), mesh→node attachment (NodeDeformer), Figure bindings
- [x] Animation playback verified visually: characters move correctly, upright, at natural speed
- [x] Animations (`.mca` and package-embedded): all 205 files / 410 actions parse exactly;
      Hermite/linear/step keys, Euler-in-turns rotations; CPU skinning in the viewer.
      1,402 skeleton animations pose cleanly — `crtool anims`
- [x] Materials (Appearance): texture by id, blending, alpha test, culling, depth test/write,
      texture blend modes, wrap/filter, draw order — 4,109 meshes bound by id
- [x] Models, remaining items settled: every index buffer parses (0 unsupported); material colour
      / texture motion (an Appearance's refGid action: segment 1 RGBA, 6 / 8 UV) plays on NPC
      models as on effects; node visibility tracks never change what's drawn (`crtool visdump`);
      lighting stays full-bright (emission + ambient + diffuse): the packages' Light records (111,
      one each: 83 black, the rest grey / white, a white "type 1" one only in the first
      character's f001 / j001 / n001 / m001 - `crtool matanim`, `crtool lightdump`) can't be lit
      by, or that character would shade unlike the other seven. The NPC model table has 305
      entries (the scenes' bosses and battle models from 197; it was cut at 200, hiding rows
      501.. of every dungeon and town); its 99..197 props are never used by the shipped data
- [x] Field map structure: 2D painting (the stage record's) + collision + props (74 fields)
- [x] Field collision (`.cmp`): 114/114 parse exactly — `crtool maps`, viewer map mode
- [x] Stage records in the event files: camera, view size and background placement rect.
      All 114 maps get a camera; backgrounds line up with the collision (incl. the d05xx
      512-wide tower fields)
- [x] Field player: walk/run on the collision floor with wall push-out (FieldPCCtrl). The
      self-test walks every map: 0 floor losses; 114 maps × 8 directions × 400 frames give 0
      wall crossings
- [x] Event scripts (`.evt`): all sections mapped; the bytecode (61 opcodes plus an
      expression language) decodes completely — `tools/evt.py --check`: 27,010/27,010
      scripts. The engine interpreter runs control flow, expressions, vars/flags and warps,
      skipping presentation opcodes — `crtool events`: 27,010 scripts run without errors
- [x] Room exits: touch-trigger boxes run their scripts, and warps load the destination map,
      position and facing. The self-test fires all 459 exits: all arrive on the right map, on a floor
- [x] Field NPCs and objects: models from the NPC table, flags, treasure-box selection
      (TreasureBoxManager) with their markers; 1,526 drawn across all maps
- [x] Field props are depth-only occluders: the player is hidden behind painted pillars and
      door frames (63–69% behind a frame, 0% in the open)
- [x] Scripts play over time: waits, screen fades, NPC animations and fades, the item window,
      dialogue; the game's "!" badge marks what you can examine
- [x] Sound effects (sndeff.bin, 253 sounds): script sounds (chests, crystals, …) and
      footsteps by floor surface; dialogue and item windows use the game's own window panels
- [x] Music: the 29 AAC tracks (FAAD2 on Linux), looping from the game's repeat points, with
      script BGM changes and fades (a request restarts the track, as `_setbgm_caf` does); the
      entry scripts choose each area's track, and a battle gives back the field's last request.
      The mix is the original's (BGM 0.2, effects 0.3, voices 1.0 of their 80-by-default options,
      raised together), the gauges in steps of 10
- [x] Music on macOS / Windows: the bundled FAAD2 (`engine/third_party/faad2`) builds where no
      system one is found; verified on Linux by forcing it (`-DCR_BUNDLED_FAAD2=ON`: same frames,
      PCM within 1 LSB). Not yet built on an actual Mac or Windows machine
- [x] **The field camera** as the iPad build has it (`FieldCamera`, `fldread_prc`): each field's view
      is doubled, so a painting covers 2048 × 2048 screen pixels (two to a texel) and a
      screen-sized window of it follows the player (`setScrollPlayer`: the head kept centred, the
      window inside the painting's rect). With the camera free the scripts move it: `FrmAdjCam`
      slides to a shot, `FrmPanCam` slides by twice its deltas, `FrmSetCam` centres it,
      `Mapscroll` (op 31, now decoded at its real 4 / 8 bytes) centres an NPC or a point
- [x] **Scene effects** (`ScnEffectRead` / `ScnEffectStart` / `ScnEffectProc`, calls 2020 / 2009): the
      dungeons' weather over the field - the first gate's snow and fog, the second's haze and sun,
      the third's fog, the fourth's rain, p01's fog - each layer a wrapping texture moving by the
      binary's per-frame steps and against half the scroll, some breathing in and out
      (`UpdateRandom`); the tower's Space backdrop (effects 6..8, 12..20: its paintings scrolling
      up, down or still behind the 3D, fog drifting both ways over the top). They go on in
      battles too, the weather with its "(128)" copies; Options' Environment Effects Off leaves
      out the weather and the tower's fog, as the original's does. `--capture … --scene-fx <set> <effect>
      [frames]` turns one on. Effect 1: the concentration lines (`syuutyuusen_hd`, Tex2d slot 47,
      loaded by `tex2d_setup_tex`) on every other frame in four mirrored quarters, as the scripts
      bring a monster on before its battle.
- [x] The game boots as the original does: the boot area's script (j001_t99, EvrStart 0) shows the
      Square Enix, Media.Vision and Mascot Capsule logos, the title picture and music, then the
      title menu (Start / Scenarios / Options, `Util 0`). Start goes on to Character Select and the
      pair's save / load screen (below); **Scenarios** is the story flow chart (`__menuu_History*`,
      flow_hd.mct, every number from the binary's tables): a column per pair, its ten chapters in
      the order that pair meets the gates - "?" until reached, the picture once reached, a star
      when cleared, padlocks on the ways not yet open - the finale across the bottom once all four
      stories are done, the bonus row (each pair's tenth: reached with flag 39 and its nine flags,
      cleared by the tenth) kept below the chart's end and unmarked until 39, the later pairs'
      strips silhouetted until a first story is finished, and
      Achievements % (each chapter's points). It reads every pair's saves together, as the
      original's system data; Up/Down, the wheel or a drag (from the chart's box, tex2d (0, 62)-(480,
      285)) scroll it, the arrows bobbing while there is more (`ComUty_PictMoveDraw`); it fades in over
      4 frames, and Back (SE 3) closes it 7 frames on (`HistoryPrc` 2 / 3: whole that frame and the next, then
      fading). Frame counts follow 2.2.0's state machines: a tap's next state runs the frame after it (the
      Map, Scenarios, staff roll, World Select, last battle's pair choice, Util 3's Yes / No - the script on 7
      frames after the answer -, the title's states, the battle results), windows leave as `ClrWin` / `PrcWin`
      move them (`campWinOn` / `campWinOff`: a whole frame first, then linear), the field Save's "Save
      complete." goes 31 frames after Yes. Options opens the screen
      below in title mode. `--viewer` (or `--map`,
      `--model`, …) opens the asset viewer instead; `--new-game` skips the title
- [x] The Options screen (**V**, or Options on the title), rebuilt from the original's pieces
      (`gfx/menu_painter.cpp`: its label bars, Check / On-Off / Japanese-English buttons, gauges,
      page number and Back) but organised by subject on four denser pages (rows 36 apart, controls
      at 85%): **Game** - Language, Text Language (all eight), Environment Effects, Lock Screen
      Orientation, Instruction Manual, Return to Title; **Sound** - Master, BGM, Sound Effects,
      Voice, Sound Test; **Display** - Resolution, Display, Aspect, Painted Rooms, VSync, Original
      Presentation; **Graphics** - Render Scale, Anti-aliasing, Upscaler, Upscale Mode, Sharpness,
      HD Textures, Smooth Models
      (a line under the rows explains the row under the cursor, and why an option can't run on
      this machine). The original's own settings keep their labels in
      the game's language. Keys: Up/Down, Left/Right, Enter, Q/E or PgUp/PgDn for pages, Esc; by
      touch, as 2.2.0's `_pad_chk_updw_box`, the buttons, a picker's arrows, the page number and Back
      run as the touch lifts on them and light while held, On / Off take the press, a gauge follows
      the finger in steps of 10 and is set (and sounded) as it is let go, its fill sliding to the
      knob over 10 frames. The windows move on OptionPrc's frames (4-frame `WinDispOn / Off`): a page
      turned slides its halves out and the next page's in 5 frames on, Reset Data / Return to Title
      put the page out before Yes / No and the board come, Back closes 8 frames after the tap (input
      waits meanwhile). Saved to settings.ini. From the title
      it is in title mode, as in the original: Reset Data instead of Return to Title. Return to
      Title works (the fade a frame after Yes, the title 16 frames after it). The **Instruction
      Manual** (`__menuu_OptionPrc` 0xf..0x16): the manual items held (439..478, then 501 / 502; new
      data holds 19 of them - `prty_init_all`'s 0xc4fd0) in a layout-0 `MuScrList` as the Camp's
      Items list - the rows under the focus line, the HELP board with the focused topic's text, the
      gauge, the one-part Back; touched as every MuScrList (`scrlist::`, see the Camp's) - a tap on the
      line's row at rest opens it - in from the right as Options' windows go; a topic opens its page (system message 56000 + item - 439, 501 / 502 item - 0x1d2) in the
      standard message window (style 8, at `_mwin[4]` with a picture, else `_mwin[5]`), paged by tap,
      five of them with their tutorial picture (MsgUty_SetMsg's table at 0xbe100), and closes back to
      the list at that topic. The first Options of a game (flag 0x43) open on 56035 "Option" in that
      window alone (OptionSet / OptionPrc 0..2). **Reset Data** (from the title) asks twice ("Erase all the data from your game?",
      then "This will erase all your game data. Are you sure you want to proceed?") and with Yes to
      both removes every pair's save and the resume point (`OptionPrc`: `prty_init_all`,
      `removeSaveData`, `removeContData`). On Android, Lock Screen Orientation holds the current
      landscape direction and restores it on restart; Off allows either landscape direction.
      Desktop windows retain the preference without rotating the display.
- [x] Solid NPCs (chests, crystals, blocks block the player) and examining (**E**/Enter):
      treasure boxes give their item (from the game's item pools, named from sys.evt) and lose
      their lid; crystals are warp points
- [x] Dialogue: message text decoded (area files and sys.evt, English and Japanese, control codes) and
      shown in a dialogue box when an event shows messages (**E**/Enter pages through)
- [x] Entry scripts: each area's script 0 when it loads and the room script (EvrStart 5) on every
      room change, played over time. The self-test plays all 28 area scripts and 523 room
      scripts from a new game to the end: 0 errors, 0 stuck
- [x] Cutscene staging: scene records (section 6) place, walk and turn the actors and the player
      (`FrmSet`/`FrmJmp`/`FrmSetc`/`FrmSetc2`/`FrmAdjc`/`FrmAdjc2`/`SetDir`), `Born`/`Kill` show and
      hide them; speakers' portraits slide and fade in beside the dialogue box (`Tex2d`, read
      from `__EvtTex2d` / `tex2d_img_prc`: 3-frame fade + 32 px slide, flag 0x200 swaps an
      expression in at once and clears that side, 0x40 zooms a centre image 200% -> 100% over 4
      frames; a blend's first step shows on the op's own frame, as `__EvtTex2d` starts its count at 1;
      in widescreen side portraits keep to the screen's edges)
- [x] Saves, as the original keeps them (`game/save.cpp`, a small text file in the save folder):
      one file for the four pairs, as 2.2.0's data.dat (`SaveData_Save`: the shared Oz, flags and
      shared bag, each pair's records, own bag, saved place and "saved" mark; the earlier releases'
      save1.dat .. save4.dat are folded into it once on the first read and left as they are; var 9
      written 0, a puzzle room's save at the room's load point, the resume point removed; a load sets
      flag 0xff7, so the area's entry script aborts its arrival - `_SaveData_Load_init`), saved from the **Camp
      menu** (K on the field, laid out as `__menuu_CampMainPut` draws it: the pair's face
      boards, the clock and the purse, Items / Equip / Genes / Status / Options, and Save) or a script's Util 5/6 - "Save data?" Yes / No, "Save complete.". The
      title's **Start** runs as the boot script has it (j001_t99: Util 0 -> Util 4 -> Util 5):
      **Character Select** (`__menuu_StartPut`: the chara1 art scaled to the screen, plates
      Escher / Eluca at (56 + 232k, 232), Back at (124, 288) - with its arrows, once the later pairs are
      open, the other sheet: `__menuu_StartPrc`'s BackButtonPosSetXYProc -2 / -3; it reopens on the
      second sheet while flag 4092 holds, as Back from Load / New leaves it), then that pair's save / load screen
      (`__menuu_SaveLoadPut`: over the Character Select art again - piece 16 of its sheet at tex2d
      (-32, -64) -, the slot's face boards, its date and play time, the pair's three
      emblems for the stories it has cleared, Load / New at (328, 136 + 48k) - and "Final" once
      every pair is cleared -, "Load data?" / "Begin new game?", or with the pair's clear data
      "Begin new game with your clear data?" then the plain new game). The choice goes to the
      script as the original's kind (var 1: 1 the last battle, 2 new, 3 new with the clear data,
      4 load) with the pair in var 0, so each pair plays its own prologue on d0550 into the Ark
      (97); `--save-screen clear` shows a cleared slot. The script's `LoadPrty` is the original's
      `prty_init_new`: the pair's flags cleared, its members back to level 1 with their
      starting gear, genes and items, on the one save (its Oz, the shared bag - genes, skills,
      the manual, plates - and the other pairs kept), and "with your clear data" also keeps each member's stat bonuses, equipment and
      gene plates and the bag, less the story's items; `ResetFieldFlag_NewGame` clears the pair's
      field flags (its four blocks of 3000..3063, and 3300..3363). The chara2 sheet (the third and
      fourth pairs) opens once a first story is done (flag 32 or 34). The
      **Progress Tracker**: a resume point is written at every scene's end on the field and as an
      encounter starts (the snapshot iOS's `_ContData_Save_set` takes and writes only when the game
      is left - so leaving mid-cutscene keeps the last scene's end); the next title offers "You have
      save data from your last session. Resume game from last saved point?". The title runs on
      the flags `Uty_LoadData` puts in the working block - the resume point's when there is one,
      else the save's: the first offer's "About Progress Tracker" (flag 0x44), the Scenarios chart
      and Options' first notice (0x43); Character Select and the Load's emblems on the save's
      (`__menuu_TitleClr`'s `_Load_SaveData`; none without a save).
      Saved: flags, variables, items, opened boxes, area / map / position / facing, the leader,
      play time, the date. Loading arrives as a warp would (the room's entry scripts run).
      `CR_SAVE_DIR` puts the files elsewhere; `--camp`, `--save-screen save|load`, `--char-select`,
      `--scenarios` (`--at y` scrolls), `--manual` (`--at n p` opens topic n's page p, `--at n nan` the list
      at topic n; `CR_CAPTURE_MANUAL_FRAMES` steps the list's coming), `--volume-menu`
      (`CR_CAPTURE_OPTIONS_FRAMES` steps the page's coming, `CR_CAPTURE_OPTIONS_KEYS` "next step ask ...")
      capture them, `--title-new p` goes through the title as a player would (pair 1 / 2, New)
- [x] **Shops** (Util 2, `__menuu_Shop*`; the Ark's shopkeeper, script 251 of areas 7/13/19/25):
      Talk / Buy / Sell, then Items / Weapons / Armor / Jewel, the list, how many with Yes / No,
      and "Equip it?" after buying gear (any, one worn already too; Yes refills the pair's HP and
      MP, `pcparam_hpmp_recovery`); the buy list's names yellow for what the board's character
      wears, grey past the purse or at 99, "New!" (picture 0x73) on the stock just added
      (`_MuCom_IsShopNewState`: flag 4091, level 3 up); an empty Items / Jewel sale refused (SE 4)
      - laid out from ShopPut and the ComUty_* pieces it calls
      (all its windows sit at 0, 0) and checked against the reference playthrough: the shopkeeper's
      art on the plates' screens; in equipment lists the character's board (`ComUty_StateBoardDraw`:
      face, LV, HP / MP / NEXT bars, EXP and the stats, the highlighted item's change) and
      ◀ Back ▶ to switch between the pair's two characters; the HELP board over the list; the
      message board (picture 12) for the questions. Widescreen keeps the left and right groups to
      the screen's edges, as the later widescreen release does. Stock follows
      `__GetShopItemTbl`: each character's own weapons and armor, more of everything as the
      shop's level (2..7, `MuCom_GetShopBuyLevel`, from story flags) rises; selling pays half.
      Item prices, icons and kinds come from sys.evt (+0x38, 20 bytes per item). Talk plays the
      shopkeeper's EvrStart 4 scene while the shop waits. Back on Talk / Buy / Sell slides the
      windows out the next frame and holds the shop's music 7 frames, then starts its 20-frame
      fade and the frame after closes - `ShopClr` putting the field's track back cuts the fade
      (`__menuu_ShopPrc` 6 - 8, 66208-66229; video 02 240.7 - 241.04 s). Oz and the party (levels, experience,
      equipment; stats from `_pcparam` + level + equipment, `pcparam_max_*`) are saved. Oz comes
      from selling and battles; Sexy Pose's 10% off and the seeds' and genes' stat bonuses apply
      (see Skills).
      `--capture t0108_10.cmp <out> --shop main|category|buy|items|sell|count|equip|talk`
      (`CR_SHOP_LEVEL=n`: the shop at that level with its "New!" marks on)
- [x] Message windows as the script's `Open` picks them (`__EvtOpen` / `PutWin` / `PutMsg`: its
      style byte and lines choose a rect from 0xd3d30 and the look): style 2, the speech, on the
      torn parchment (window_hd 1024,248 1024x280, the name on the blue streak painted into it,
      dark ink); 64 the grey panel (960 x 192 at its rect - one line low, else high; no "next"
      mark); 8 the tutorials' dark band with soft edges (at the top, or the middle for one line,
      the text further left); 32 a black band across the bottom, the speaker's name on its top edge
      (tex2d (16, 236), black edged white - `drawfont_l`); 16 the text alone, outlined in
      black. The ink is black, white for styles with 8 / 0x10 / 0x20 / 0x40 (`FUN_0002bd10`). The
      lines are a 16-point font 24 tex2d apart (`PutMsg` / `CmdFont`: `_setfont_utf16_text` takes the
      size in points, doubled on Retina), the speaker's name 14 points (17 on style 0x20's band, 16
      in Japanese, Chinese and Korean - `PrcMsg` 0x15). Lines marked with code 0x17 flip their
      alignment (centred about the layout's middle; the boxless style centres every line but those -
      a flipped one there starts at x 8 in English, French, German and Spanish), as `CmdFont` does;
      the tutorials' band (8) starts its lines at x 8 in those four languages too. Pages type out a character a
      frame (a centred line from where the whole line starts); a tap brings the rest out at once,
      the next turns the page; code 0x1a pauses the typing, and a message ending in 0x14 closes by
      itself (after the 0x1a before it). `CR_CAPTURE_TYPED=n` captures a page n frames into its
      typing (tests and other captures show pages whole). The page's "next" mark (an olive arrow over a bar on the parchment, white on the bands), and the skip button (top right, or X) that turns the
      scene's pages by itself until it ends (choices still wait); a click turns the page.
      `--capture … --talk-portrait n` captures the n-th hall conversation moment with a portrait
      up, `--event n` starts the room's script n (`--area n` picks the event file where routes
      share a map, `--set-flags a,b` sets story flags first, `--win-battles` wins the battles it
      starts, `CR_CAPTURE_TRACE=1` prints the script's state as it changes, `CR_CAPTURE_UNTIL_MSG=id[:n[:p[:area]]]` ends a `--frames` run n frames (60) after message id comes up, with no taps meanwhile but p of its pages turned (45 frames apart) and only in that area (ids repeat across the areas' files); `CR_CAPTURE_SIZE=WxH` sets the window's size first (e.g. 1280x720 for a phone's 16:9; the logical screen is fitted before any step); `CR_CAPTURE_VARS=k:v,...`
      sets script variables before the map's entry and before `--event`'s script; `CR_CAPTURE_AT=<address>`
      starts `--event`'s script at that address of the area's file instead; `CR_CAPTURE_PRESS=fx,fy` holds a
      touch there - fractions of the frame - for the held looks)
- [x] New game: the opening plays as the original's script stages it (a 3D room filmed by the
      script camera: cuts and moves between shots, framed as `setCamera3D` does - the stage view
      doubled and centred, so the screen shows its middle), then the hall's characters can be talked
      to; speakers get name plates and the listener's portrait dims; yes/no choices (Util 3) and
      the gate choice (Util 1) lead into the first dungeon
- [x] Voiced 2.2.0 iPhone data (`--data …/ChaosRings.app/data`, also found automatically next to
      the executable): Japanese voices play with each voiced page (0x1e cues → voiceevnt.bin) on
      the Voice slider (none at 0: `__voiceplay`); a page's 0x1e met while the story line's slot is
      busy - a line kept over the tap (0x1e 0xffff), one cut in its first 4 frames (it plays them
      out, `__effstop` / `_sound_effprc`), or the two frames after one stopped - holds the page's
      text and clip until it is free (`_PrcMsg` 25446-25457), and battles speak as 2.2.0's do (`_btlvoice_*`, voicebtl.bin): command
      lines as a member's menu opens, attack lines by how the targets fared, hit / down / revive /
      healed reactions, a round's gene and special lines, escaping, the victory (scripted
      battles' own) and defeat - one line per speaker at a time, three variants each. 2.2.0's
      38-byte action records are read as such (they were misread as 1.0.1's 24 before)
- [x] Both screen layouts (Options, Display, Layout: Auto / iPad / iPhone, or `--layout`): the
      iPhone's 3:2 screens as 2.2.0 draws them - the 480 × 320 space filling the screen, corner
      pieces moved to its corners, 2.2.0's own camp, save, message box, staff roll and History
      (half-size, scrolling sideways too) - with either data set; Auto picks the iPhone's for
      2.2.0's data
- [x] The Android release's layout (Options, Display, Layout: Android, or `--layout android`):
      the iPhone's screens at Android's 2x on a 720-tall 16:9 screen (wider in widescreen),
      centred, and with its data (`--android`) the message window's full-width strip,
      `window_cutin_<w>` for the screen's width (docs/ANDROID.md)
- [x] Text in all eight languages (Options, Language / Text Language, or `--language n`: 0 Japanese,
      1 English, 2 French, 3 German, 4 Spanish, 5/6 Chinese simplified/traditional, 7 Korean;
      1.0.1 has Japanese and English). Drawn with system fonts through stb_truetype
      (`engine/third_party/stb`, public domain) in the faces 2.2.0 asks UIKit for (`FUN_000375bc`):
      Japanese in HiraKakuProN-W6 - a CJK font's bold weight (Noto Sans CJK JP Bold on Linux,
      Hiragino W6 on macOS, Yu Gothic Bold / Meiryo Bold on Windows; Regular when there is no bold),
      its line as Hiragino's (the OS/2 ascent, 0.88 em) -; every other language in ArialMT - Arial
      itself on macOS / Windows, Liberation Sans or Arimo (Arial's metrics) on Linux -, the
      Chinese and Korean glyphs it lacks from the CJK font's SC / TC / KR face on its baseline,
      as iOS's font fallback draws them. The CJK font: Noto Sans CJK on Linux, Hiragino / PingFang /
      Apple SD Gothic on macOS, Yu Gothic / MS Gothic / Meiryo on Windows. A fan translation in `translation/`
      (metastigma's Russian rePatch: the Vita's cr1.psarc with the English text replaced in place, each
      file its size, and 16 textures redrawn as bare UBC3 / RGBA GXTs) is a ninth choice: English's
      slot read from its own copy of each script (`EventFile` / `SystemText` keep both; the scripts
      run from the game's), its art over the game's while chosen - English untouched. Fonts in the game folder's `font/`
      take their place (`gfx/font.cpp` `ownFonts`: one with CJK glyphs the CJK font - a
      `...bold...` file its bold, else it too -, one without the Latin one). `CR_FONT=<file>` picks
      the CJK font, `CR_FONT_BOLD=<file>` its bold, `CR_LATIN_FONT=<file>` the Latin one (`none`:
      without - the CJK font draws Latin text then, the messages at 94% of their size, its Latin
      being about 5% wider than Arial's); `CR_FONT=none` keeps the 8x8 font (English and the Latin
      languages, accents folded). At 16 points in Arial's metrics every English, French and Spanish
      message line fits the 480-unit screen from x 36 (the widest English 443.8 tex2d, French 417.9,
      Spanish 420.3); one German line of the Lite edition's ending (j001_d01 2205, 517.6) does not
- [x] Vita assets (Options, Game, Vita Assets: pick your copy's PCSG00497 folder - saved as
      settings.ini's `vita=`, used from the next start - or `--vita <folder | cr1.psarc>`, `CR_VITA`;
      `--vita none` for a run without; Left / Right in Options turns it off - a copy found in `vita/`
      too -, saved as `vita=none`, which leaves a Vita copy that is the whole game in use): from
      your Vita copy the textures and model packages (lossless where the iPad files are PVRTC / RGBA4444: portraits, the UI sheet, many model
      textures; art the Vita redrew for its own screens keeps the iOS version), the scripts (every
      `.evt` but the boot area's, which is Vita-only code: all eight languages and the voice cues,
      also over 1.0.1's data), the voices (48 kHz
      ATRAC9, story and battle, in place of 2.2.0's 20 kHz banks - also with 1.0.1's data) and the
      music (48 kHz ATRAC9, looping sample-exactly; bgm31 stays iOS). ATRAC9 is decoded by the
      bundled LibAtrac9 (`engine/third_party/libatrac9`, MIT); `crtool vitaaudio <folder> [2.2.0
      data]` decodes it all and checks the voices against 2.2.0's
- [x] The Progress Tracker as the Vita keeps it: written as you go - at every scene's end on the field
      (but the first after a load or new game) and as an encounter starts. Leaving the game writes
      nothing of its own: iOS's `_ContData_Save` only writes the snapshot those moments took
      (`_ContData_Save_set`'s pending mark 0x3f6), never the live state - a game left during a
      cutscene resumes at the last scene's end, not on the cutscene's painting
- [x] **Trophies** (`game/trophies.cpp`): CR1's only achievements are the Vita's 16 (NPWR08182_00) -
      iOS 2.2.0 and 1.0.1 link no GameKit and carry no achievement code or text (no "achiev",
      GameCenter or GK class in either binary, none in 2.2.0's system messages), and Android 1.1.1 has
      no `achievement_prc`, `fld_checkAchievements` or `ComUty_ComPlate_GameCenter` (its title,
      0x7bba4, draws no trophy picture). So CRO's achievements (its
      3.1.0 Game Center set, Android 1.1.6's banner and list) have no CR1 counterpart, and the port
      unlocks the Vita's trophies **whatever data is the game** (the owner's choice, as every port's
      achievements; names and pictures from the Vita copy's TROPHY.TRP when it is there). When follows the Vita's code:
      `FUN_8106ae3a` unlocks, in order, 1..8 the gate bosses (any pair's flag 0x462 / 0x463 / 0x476 /
      0x477 / 0x48a / 0x48b / 0x49e / 0x49f, + 0x190 a pair), 9..12 each pair's own primal door
      (0x455 + 0x190 p), 13 Qualia (0x4b9 any pair), 14 the businessman (0x425 any pair), 15 the
      first purchase (G+0x34e3d bit 7, set by `__menuu_ShopPrc` 7 before its check), 0 (Gold) once
      1..15 are in; each a bit of the system data (G+0x34e38, global: here settings.ini's
      `trophies=`, 16 hex digits). Its callers: a script's end (`__EvtReturn` / `__EvtAbort`), Util 6
      (the save on the way to the title), the boot's opcode 0x46 (here the first script's end after a
      load does its job: the port passes the boot's own opcodes by) and the shop's purchase. The
      names, grades and pictures are the trophy pack's (`sce_sys/trophy/NPWR08182_00/TROPHY.TRP` beside
      the copy: TROP.SFM - Japanese only - and TROPnnn.PNG; built in when it's missing). On the Vita
      the system shows an unlocked trophy, not the game: the port draws the notification the
      reference playthrough shows (Part 1 1850.7 s - Vita3K's): a light grey box at the screen's top
      right with the picture, "(Bronze) <name>" and "You have earned a trophy!", sliding in over
      0.23 s, held 1.73 s and out, one at a time. `CR_CAPTURE_TROPHY=n[:seconds]` captures it,
      `CR_SELFTEST_TROPHIES=1` runs its self-test (also part of `--selftest`)
- [x] The Vita's boot when its scripts are used (also over iOS data, so every script's text is the
      Vita's): the health warning, Square Enix and Media.Vision logos (opcodes 0x47..0x4a: faded in,
      held - a tap or confirm cuts it short - and out)
- [x] Your copy found by itself (`platform/paths.hpp`; the README's [Where things are stored](../README.md#where-things-are-stored)): `ios/`,
      `android/` and `vita/` in the game folder (beside the program, the `.app` or the AppImage;
      on Android its folder on the shared storage; the working directory), each the release or it
      up to two folders down - the iOS data the game and the others its add-ons (not written to
      settings.ini), else the Vita copy alone, else the Android release alone; the older places
      (`dataHD/`, `data/`, the `.app`, `Payload/`) still read. HD textures from `textures/hd/` there
      (the older `hd-textures/` beside the executable or in the profile folder while there is none),
      on by themselves unless settings.ini turns them off; `--export-textures` into `textures/export/`.
      The same layout in all four ports
- [x] The Android release alone as the game (`--data` / `--android <folder with the OBB and the APK
      or classes.dex>`, `CR_ANDROID`, a saved Android Assets folder or `android/` beside the build,
      with no iOS data or Vita copy found): every file read from inside the OBB (an iPad-only `_hd`
      name by the plain one), the event files unscrambled as `file_load_malloc` does, the voice
      banks streamed from inside it, its Ogg Vorbis music; as 2.2.0's data (the iPhone layout).
      The self-test passes from it alone; `crtool obb <obb> <apk> --names [dataHD]` compares names
- [x] The Vita copy alone as the game (`--data` or `--vita <PCSG00497 folder>`, `CR_VITA`, or a saved
      Vita Assets folder, with no iOS data found): everything from `cr1.psarc` and `sound/` - the
      textures by their `.gxt` (an iOS `_hd` name the Vita lacks by the plain one), its own
      screens (title, chapter cards, character select: laid out as 2.2.0's), its scripts with the
      boot area's own start-up (its logos skipped), voices, music, and the sound effects from
      `sndeff.bnk` (a SCREAM bank of HE-VAG, decoded by the port; the 128 HE-VAG filters from
      vgmstream, `engine/third_party/hevag`, ISC). `crtool vitasfx <folder> [iOS data]` checks the
      253 effects against `sndeff.bin`'s
- [x] `--explore n`: plays the game by itself through to the end - from the title as a player
      starts (Character Select, the pair's save screen), talking to everyone and walking into every
      trigger not yet tried with the current story flags, answering yes, winning the battles the
      story starts, saving where the game offers, taking each gate in turn and walking back through
      the doors it knows when stuck; each pair's story to its second ending (flags 31..38), then the
      next pair from the title, and with all four done the title's last battle to the final ending
      (flag 39): 3245 actions, 142 rooms, 66 battles (the puzzle rooms taken as solved - it doesn't
      play them). Its saves go to a new folder under the profile (`CR_SAVE_DIR`'s in tests);
      `CR_EXPLORE_SAVES=<folder>` goes on from another run's. It draws nothing, so the Vulkan
      device's deferred frees wait (thousands of images, gigabytes, none of them leaks):
      `CR_EXPLORE_DRAW=1` draws a frame after each action, for measuring what a play holds.
      Debugging: `CR_EXPLORE_FLAGS`,
      `CR_EXPLORE_CANDS=<map>`, `CR_EXPLORE_TRACE=<step>`, `CR_EVENT_STARTS`; captures take
      `CR_CAPTURE_MAP=<n>` (maps sharing a file) and `CR_CAPTURE_NPCS`
- [x] Random encounters as the original counts them (walked distance, rising chance, groups by
      weight and party level, first strike / ambush) and script battles (`Battle`): the battle
      stage, the pair and the enemy group at their formation's places, idling, through battle
      camera 0, with the battle music. `crtool battle` checks every map's table (265 rooms, 112
      groups, 48 monsters, 9 stages). `--no-encounters` turns them off; `--capture … --battle
      <group> <stage>` renders one
- [x] Camp pages (`__MuCamp_NextProc`; its jump tables recovered with
      `FixJumpTable.java` in Ghidra): **Items** - the bag by category (Standard, Event, Weapons,
      Armor, Jewel, Gene Plates; Left/Right), the seeds (a stat point each, up to 5000, how many
      asked) and the MP items used on a member, the item's HELP; **Equip** - a member, weapon /
      armor / jewel, what the bag holds for it with the state board showing the change (2.2.0's bag
      keeps worn gear - `_GetItmCnt` counts it - so the lists, the Items page's counts and the shop's
      "You have" / 99 take the port's spares plus what the pair wears; the member's own worn piece
      listed yellow and refused, the partner's changing hands with no spare; MP over the most brought
      down to it as the Camp or shop opens and after an item or an equipment change -
      `_ComUty_CharInfoInit`);
      **Status** - a member's portrait and board, < > to its equipment and skills; **Genes** - the
      gene plates in the bag on the gene board (n / 6 known, the known entries by name), a plate
      opens its known entries (the plate's picture). As 2.2.0's `__MuCamp_NextProc` runs it: the
      lists on MuScrList's focus line, touched as 2.2.0's `MuScrList_Proc` (`scrlist::`, the table
      at 0xbc1e0): the rows follow a drag pixel for pixel (pulled toward an end from within three rows
      of it by a half / third / quarter), its lift snaps them to a row (20 past one is the next), a
      flick (the last touch move's way: 10 / 20 / 150 points) runs 1 / 2 / 3 rows on 10 a frame, then
      they ease 8 a frame; the gauge's box (448, 68, 32, 208) with 3 rows or more sets them where the
      finger is; a tap over / under the line moves them a row, on it chooses at rest, the pills' boxes
      jump a row past the other end and ease back. Keys and the wheel move the focus a row (a key's
      fresh press wraps at the ends - the Vita's; ○ waits for the rows to rest), the windows' four-frame moves, a page's after
      the main page's, Back the other way. Every state change slides as 2.2.0's states put each
      window off and on (`campSlide`: the view left drawn going, the new one's windows coming at
      their state's frame, input waiting for the state that takes it): Equip's member choice (the
      boards and plates out, five frames of 3's count, then the title, state board and slot list in),
      a slot (the slot list out left, its list in from the right a frame on; a plate slot's gene
      board after the state board goes), wearing / Back / OK (the other way round, OK after 0x1e's
      count), the other member (End, then CategoryChoiceInit from the other side, on the slot last
      chosen - d2fac); Status's member (portrait from the left, the board from the right a frame
      later each), its views (out toward the arrow, in from the other side), its Back; Genes' plate
      entries; Items' categories (the list and its line swapped at once). Items' member choice has
      the Back bar (CampMainPrc 0's 3). The Items list, the slots with two members and the Status
      lists follow a sideways drag (MuScrList's swipe: past 30 they turn as the arrows - the Vita's
      L / R too), the Status board the finger (GetSwipeX). Back on the main page: the windows and
      the mask off the frame after, closed at the eighth; Options: the windows off, Options a frame
      later, all of them back on its return. No mask under 56010 / 56016 (56016 over "Camp" with
      the main page's windows going). The once-only messages 56010 / 56016, the used item's
      board, the Emergency Exit home, a face board's tap to its member's equipment (its plate lit
      while held), a plate's entries with Back | OK. Seed points and worn plates are saved.
      `--capture … --camp --camp-view items|use|equip|slots|wear|status|genes|plate|entries|human`
      renders a page (`human`: the Human Genes slot's list), `open@n` / `back@n` n frames after Items
      is chosen / after Back from it, and any `view@n` n frames after its last key (the views
      `member`, `category`, `switch`, `turn`, `statusback`, `slotsback`, `options` for the changes).
- [x] Genes (`game/genes.cpp`): abilities (items 81-130, battle actions +120), skills (131-186)
      and the 22 gene plates; each member wears the Human Genes and up to three plates (Equip).
      In battle **Genes** lists what the worn plates hold that's known, with its MP (pair mode:
      either member's, both pay); monsters teach genes and leave their plate and items
      (`btlcalc_0505` / `0506`), shown on the results' board. A new game starts as
      `prty_init_new` has it.
- [x] Skills (`chk_skill_btl`, `btlcalc_zoku_0204`, `pcparam_max_*`): the blocks, MP 1/2, regen,
      the critical skills, the attack / resistance / element / herbivore-carnivore scaling, auto
      guard, counters, Boost Recovery / Magic Power, sure escapes, more genes, EXP / OZ +20%,
      post-battle MP, the level-up boosts (saved), the Gates' stat points, Preemptive / Alert on
      encounters and Sexy Pose's 10% off in shops; monsters use their own from level 20; the
      Blaze / Aqua / Gale Resistance armors; Encounter (skill 170: the field menu's switch) and
      Happy Smile (174: EXP banked by walking). Secrets of Stealing and Get More Items have no
      effect in the original either (`btlcalc_0504` checks skill 157 and drops the answer).
- [x] Battles (`game/battle_rules.cpp`, from the Ghidra decompile of `btl_main` and its
      helpers): Solo / Pair commands, Attack, Items, Defend and Escape (Yes / No), targets on
      their plates, the turn order by speed, the original's damage, critical and hit rules,
      the element triangle and monsters' resistances, healing, item and status calcs, the
      enemies' AI lists, the two-enemy pair attacks, the Break gauge and its badge, first
      strikes and ambushes, experience, levels and Oz on the results screen, losing back to
      the title. The HUD is the original's (`menub_mainPut`): the badge, the members' HP / MP
      rows, the command buttons, the action banner and the damage numbers with their labels;
      the cameras are the original's per menu, target, attack and gene / item hit (with their
      roll). Attackers run up to the formation table's spot before their target and back (a
      monster over size 3 swings slot 9 where it stands; the swing slots as `_btlact_attack_init`'s:
      8, j008 and m-models 0x28..0x2a / 0x57 / 0x58 10, the j007 + j008 / m008 pairs' joint 0xd); an
      attack lasts by `_btlact_attack`'s counts, not its clips: the blow's max frame
      (`_btlanm_get_max_frm`, frames - 1; the pair's second's when it is j002 / m002, the joint's
      its slot-0xd hit), the way back over slot 3's max frame (the joint 5 more), then 10; slot 9
      where it stands max frame + 10 + 10; slot 10 fires a shot from home (effect 0x16 / m210's
      0x17 flying over the 2 / 5 frames before the hit, SE 0x51 at 13 and 0x52) and lasts its max
      frame + 1 + 10. The fallen fade out. `--capture … --battle <group> <stage> --battle-view
      top|commands|targets|items|escape|hit<n>|results[@frames][:taps]` renders a screen of it
      (the results that many frames in, after that many taps); `intro@<n>` the opening n battle
      frames in (btl_main 200 at frame 4, the commands at 36), `top@<n>` n frames after the first
      page starts sliding in (its offset printed), `break@<n>` the Break effect's n-th frame
      (`CR_BREAK_FROM=<gauge>` the badge before it, `CR_BREAK_TO=player` the pair taking it),
      `attack@<n>` n frames into the pair's attack (with `--settle-fps 60 --settle-moving <frames>`
      and `CR_CAPTURE_EVERY=<dir>`: every frame drawn between the 20 Hz steps; `CR_BATTLE_SEED=<n>`
      the same cameras and rolls in two builds' captures);
      `CR_BATTLE_CAMLOG=1` prints the shown camera every battle frame, `CR_BATTLE_TURNLOG=1` each
      action's start and end (battle frame, slots, hit, the attack's counts), `CR_BATTLE_SOLO=1`
      has `hit<n>` attack with each member alone instead of the pair. `CR_BATTLE_STRIKE=1|2` starts the
      captured battle as a first strike / an ambush; `CR_CAPTURE_LEADER=c` fights it as character c's
      pair; `CR_BATTLE_BANNERLOG=1` prints the top
      banner's text and the phase each time they change, by battle frame.
- [x] Every action calc (`btlcalcTbl`, 0..36): fixed and split damage, % of HP, down to 1 HP,
      MP damage, Sacrifice, drains (Steal HP / Humor Siphon), Oz theft (won back with the thief),
      monsters running, MP / % heals, full restores, revives, poison (10% a round) and its cure,
      clearing statuses, Analyze (the enemy's weakness), enchanting an element, the counter
      stance, the magic barrier, one-turn invincibility, the Paradise Apples' double EXP / OZ; the
      boss actions use them too. Their messages show in the top bar.
- [x] Battle effects (`eff3d_*`, `eff.bin`'s 98 effect models): hit sparks, criticals, the
      elements' hits, gene bursts (single and over a side), heals, buffs, drains, revives,
      the casting glow and monsters' falls, at the original's attachment points (body, head,
      limbs) and with their materials' colour / fade animation; on a monster at its size class's
      scale (`eff3d_set_btl`: 100 100 100 200 250 300, but for 22, 23 and 30). The motion is the
      package action for the transform tree, never one of the materials' (only segment 1's colour,
      6 / 8's texture offset and scale). `--battle-view effect<id>[@frame]` shows one, with their
      textures' scrolling (the material action's UV offset / scale).
- [x] Field effects (the same models on the field): the puzzle rooms' (gems, teleports, the
      held block's glow, breaks, blocks changing over, the candles' lighting, flames and puffs,
      the crystals coming and going, squashes), the footsteps' dust, the cutscenes' looped
      effects (`FrmPlayEff` / `FrmPlayEff2` on an NPC, the leader or a record's point and angle,
      `FrmStopEff` / `FrmStopEff2`) and the scripts' call 2023 (`Uty_eff3d_set_fld`); `crtool
      effects <dataHD>` lists `eff.bin`
- [x] The battle's pages as 2.2.0's `__menub_mainPrc` / `__menub_mainPut`: **Genes** and **Items** are
      MuScrLists (`MuScrList_Init(0, 4)`: mode 0, as the Camp's and the shop's) - rows at tex2d (192,
      150 + 48k - offset) cut to 76..280, the focus row on the line lit, touched as the Camp's
      (`scrlist::`: the drag, snap, flick, gauge box and taps of `MuScrList_Proc`), the jump pills
      (0x8c / 0x8d at x 280), `ComUty_GuageBarDraw`'s gauge at (456, 72), the HELP board and Back,
      all sliding with the page; keys step the focus, a fresh press wrapping at the ends (the
      Vita's `FUN_8105880a`; the pad's held repeat stops there), ○ taken with the rows at rest. The entry chosen last
      from each list is its focus when it opens again (`FUN_00055ce4` / `FUN_00055d30`), forgotten as
      a target is confirmed (`_MuScrList_BattleClrItem`). Every pick - an attack, a gene, an item, a
      self or whole-side one too - goes to the targets page (state 900, `_btlord_make_select`): the
      scope's fighters (the fallen and the fled left out but for the revivals 0x6c / 0xe6), each with
      its camera and group - a whole side one group, everyone (scope 7) one group under formation +
      0xc, the pair in pair mode one group under 0x1e; every plate of the cursor's group lit;
      "Target: ..." (57066 + scope) in the banner. By touch (0x385) a finger on a plate moves the
      cursor and the camera (eased, held) before the lift confirms it; a touch from off the plates
      pans the 3D (`FUN_00017668`, 48 at most) and, swiped over 48 sideways, steps a group; a tap at x
      92..256 confirms the cursor's. Refusals: a gene the MP won't pay SE 4 alone (`GetChoiceListNo`
      -4); Genes refused only while sealed (+0x8f; the plate dimmed for it alone), an empty list
      opens, Items always opens with SE 2. Escape asks in the banner (57015, slot 11, kept while
      asked) with Yes / No plates at (336, 104) / (336, 160) (`_ComUty_YesNoChoiceDraw`), lit while
      held (for keys the cursor's). Back from the second member stands the first again, back to the
      first page both (`_mdl_set_act_motion(.., 0, 2)`); Defend's guard loop starts once its page has
      slid out (0x66 case 4). Options slides the page out first, then opens, the badge and rows out
      while it is up (the karaok flag). `--battle-view genes[@n]` / `genetarget<id>` (with
      `CR_CAPTURE_GENES=id,id,...` the list's entries) capture them.
- [x] Story battles' line-ups (`btl_prty_init`): a member alone, a guest beside the leader
      (Olgar / Ayuta, level + 5, acting by itself in the original's rotation) or the partner away
      while the story keeps them apart; monsters that act twice a round; Asura Lotus's 2-5
      strikes; Steal Item (once per enemy, kept even when fleeing); the Options button.
- [x] The bosses' staged attacks (`btlact_430`, `432`..`436`): their own motions (the boss
      models' 14th / 15th slots), runs of cameras, effects at points and on the targets,
      sounds, white flashes over the 3D and screen quakes at the original's frames, the hit at
      the end and the wait after. Every landing hit shakes the screen (`StartQuake(3, 100, 0,
      5)`). `--battle-view stage<action>[@frame]` makes the first enemy use one;
      `CR_BATTLE_PAIR=1` puts the pair in pair mode first (a single blow then hits both).
      Effects whose caller clears the model's `+0x56f` keep their own angles instead of facing
      the camera: 430's 0x59 / 0x5a, 434's 0x1e, 435's 0x21.
- [x] A boss's end (`btl_main` 1000 / 0x3de / 0x3e3..0x3e6): a won battle with a strong-growth
      monster, in any formation but 2, turns the camera on it, plays the fallen monsters' down
      motion (`btlanm_boss_dead_anim`) and takes the pair out of sight; m102 .. m105a go under a
      quake and a white-out (their own frames), the rest play the motion out and fade (effect
      0x1b, sound 0x5f). Fallen strong-growth monsters don't fade or burst (`btlcalc_chk_dead`).
      The victory turns the camera on the pair (0x47, or 0x45 + the one standing) and holds 140
      frames or until a tap. Pair mode puts the pair side by side (`_btlinitpos`' second row),
      solo back at the first (`__menub_mainPrc`). `--battle-view bossdown@n` / `won@n` capture n
      frames into the boss's end / the victory.
- [x] The battle's sounds as the original plays them (`__effgo`): each attacker's swing
      (`btlact_attack_init`: 0x4a + the member, a monster's by its model), the bosses' blows and
      casts at their frames (`btlact_attack` 0x76c, `btlact_gene` 1000), a gene's or item's start
      (0x5b / 0x5c), a fall (0x5e), and every calc's own a target at a time - the hits, the
      weapon's element (0x74 + it), the genes' elements (0x64 / 0x65 + 2 x it), the fixed damage,
      heals by the amount (0x57 .. 0x59), revives, the status and stat changes.
- [x] Smaller menu pieces from the playthrough: the event Yes / No (Util 3) as the original's
      plates at (336, 104) / (336, 160) sliding in from the right (`__menuu_EventPut`), not a
      text panel; the battle's Genes list with its HELP board (target and effect); the camp's
      gene plate rows (`ComUty_ComPlate_Equip_GenePlate`: a pip per entry, the unknown ones dim,
      MASTER once all are known, the name yellow when worn, grey while nothing on it is known)
      and the gene slot page's HELP board; the World Select's lists at the shop's rows with its
      scroll bar, the bands with the gate icon (`ComUty_ComPlate_Lvl`). `--battle` captures mark
      the battle tutorials seen (`CR_CAPTURE_TUTORIALS=1` keeps them); `CR_CAPTURE_CHOICE=1` (`=touch`: as after a touch, no plate lit) puts
      the Yes / No over `--message n`
- [x] The Break changing hands (`btlbreak_effect_*`): when a side loses the Break the battle
      waits for "BREAK!! The battle situation changed" (the stripes, "Player" / "Enemy" sliding
      along them, the original's sounds), and half way through the other side takes it at 4 - the
      port used to leave the gauge at 0 to fill again a point at a time
- [x] Checked against the 2.2.0 code (tables byte-compared, the rules read side by side): the
      levels from 20 grow every stat (`pcparam_change_lv`, with 2.2.0's fix for multi-level
      battles), seeds share that 5000; monsters teach the first unknown of all six of their
      plate's genes and leave plate 481 + (model − 13) / 3; items roll before they're chosen;
      the critical roll uses the first target's level; guests' Speed / Luck are their Defense;
      EXP / OZ +20% counts the member queued last out of pair mode; a member down at the end gets
      half the EXP; the resisting armors count as their skills; losing an ordinary battle goes
      back to the pair's Ark with a fifth of the Oz gone (a script's battle still restarts).
      Also 2.2.0's escape timing (30 + 40 frames away, 40 stayed; the line only on success; a
      flight goes to the black at once - `btlact_main`'s 99 - without the round's end), a
      barrier's bounce landing the frame after `0x1004`'s 40 (no glow, no wait), the defeat's
      camera, hidden monsters and voice (a script's battle only) at `0x4b1`, ten frames in, and
      the original's random numbers (`core/random.hpp`: MT19937, its bounded draw and
      `get_random`'s discards, one stream for battles and the field)
- [x] A battle's rounds as 2.2.0's `btl_main` 700-899: `btlord_chk` at 799 ends the battle
      as soon as a side is down - before the round's end (`btlcalc_status_prc`, 899 at +0xae0 28: two frames
      after 800), the commands back through 400 and 499 (35 frames after the action's 9999), so no
      poison, regen or countdown follows a win or a loss, and before it looks at the Break: a
      last blow that also turns the Break gives no "BREAK!!". `btlque_make_que` keeps its state
      per action: Trompe-L'œil's cancel roll and its Break point are once an action (que +0xbe /
      +0xbd), not once a battle; a refused command ("Not enough MP", silenced, no item left, the
      broken pair's gene) ends its record - Asura Lotus's further strikes, a twice-acting
      monster's second go - and no counter follows an action in which anyone fell (que +0xc4);
      the guest's own genes (groups 370 / 372 / 373) cost nothing, as only the menu writes a
      command's MP
      Risk Breaker's quarter of its users' HP is paid only when the first target's final figure
      (after the variance, Invincible and a story boss's last HP) is above 0
      A monster's do-nothing action ("... is watching", 413..429) is `btlact_none`: its name, the
      monster's own camera, no motion or casting glow, sixty frames
      Action 433 (monsters 111..114) is cast as a gene: `btlai_prc` never gives it `btlact_433`'s kind
- [x] The battle's status messages (`btl_add_msgque`): "<name> was poisoned!", the stat ups,
      the barrier, endure, invincible, silence, an element given, a command cancelled and each
      stolen item queue up (one per fighter) and take the banner one at a time for 60 frames,
      the battle waiting for them; the immunities ("The poison didn't work!") show at once. Also
      Risk Breaker (203) and Trompe-L'œil (201)'s own rules, silence-immune monsters, and
      endure / an element given counting for their tutorials
- [x] The battles' talks (`_chk_karaok_*`, from `btl_main` / `PrcEvnt`): a script's `Battle`
      ends its frame and the script waits behind the battle's gate (flag 4095) - in an *event
      battle* (one a running script started) it goes on inside the battle when a story boss's
      moment comes (by group and route: the start, a round, the boss's HP, its fall) until it
      clears the flag, and after the battle it carries on from there (no room entry script).
      Meanwhile the battle waits and its HUD gives way to the portraits and the message box;
      those bosses can't fall before their last moment (`chk_karaok_dmg_hp`: monsters only - the
      pair can still fall) and some heal whole
      each round until it (`btlcalc_status_prc`). In other battles the area's EvrStart 2 shows
      the tutorials the first time each thing happens (the first battle, the Break, an element
      taken, a status, a gene learned, the Genes and Defend commands; flags 4081..4085, 4008,
      4009), with their animated pictures (`battle_0n_hd`, `gene_01_hd`). After a battle that
      wasn't a script's, the room's entry script (EvrStart 5) runs again as the field reloads.
      The battle comes in out of white over its opening (`SetFade`) - its HUD too (`PutMask`
      after `tex2d_prc_2d`), the rows' HP / MP counting up from 0 under it; the results send the
      badge and the rows out to the left over 4 frames, the board's line and mark once it stands. `crtool npcloads <dataHD>`
      finds the scripts that bring in the story NPCs 501..512 and the flags that let them
- [x] The field menu (`menuf_mainPut`): the corner button (or R) slides out Camp, Save, Map and
      — once skill 170 is known — the switch that turns this pair's random encounters off and
      on (J; refused while the story holds it). Skill 174 worn banks 1 EXP every 10 units
      walked, paid into the next win. Both are kept in the save. `--capture … --field-menu
      closed|open|known|off|map[step]` shows it. Map opens the gate's map (`__menuu_Map*`): the
      pair's blinking marker on its field and the story's two markers for where to go next; it fades
      in from the frame after it opens, takes a tap from the fifth frame and closes as the touch
      lifts (`MapPrc`: `pad_chk_updw_box(0, 0, 480, 320)` trg), held whole a frame, then out.
- [x] Script natives: the pair's healing (2018), the music by var (2024 / 2026), the shop ended by
      its script (2025) and its own music (track 19, then the one before), the pair number
      (2027), the loading spinner (2028), the dungeons' area-name banners (`TexDisp`, 2016), the
      puzzle tutorials' animated pictures following the message's pages (`TutoTexDisp`, 2033),
      the "!" over a dimmed screen (2007), the pad's picture (2008), the logos once a run (2029),
      two story battles' stat rises (2030 / 2031); `crtool natives` lists what the scripts call.
      Every native the scripts use is handled
- [x] The World Select (Util 1, `__menuu_WldChoice*`): the title art, the focused gate's picture
      (MAP_01..06), the gates the pair has reached in its own order as plates with their four
      progress pips, "Skip the first half?" where it applies, the level bands (2 + those the pair
      has opened), the board with the gate, band and "Is this okay?", Yes / No and Back; the
      script gets the gate, band, pair and the skip as the original's Clr sets them (it used to
      get the list position, wrong for the other pairs' orders)
- [x] Event scripts' menus (`Util n`): 0 title, 1 world choice, 2 shop, 3 yes / no, 4 character
      select, 5 / 6 save / load, 7 the staff roll (the credits over the ending's picture, the
      corner button / Space to hurry, the end card, a tap to close) and 8 the last battle's pair
      choice (each pair once against the four guardians, its plate named for its leader as the
      reference shows: its camp menu, then Yes / No). `__menuu_LastBtPut` / `WldChoicePut` lay
      out as the camp does (windows at (0, 0), 1.0.1's records: the header at (8, 6) / (8, 4),
      the rules at (0, 56), the picture at (0, 64)); the pairs are a MuScrList (`__LastBt_CharChoiceInit`:
      `SetIdInfo(0xd, 4, 7, 0, 0, 0)`, layout 0, no Back) of `ComUty_ComPlate_LastBt` rows (plate 8 / 9,
      icon 4, the name at (56, 12)) on the focus line at 150, touched as the Camp's lists: a tap over /
      under the line moves them a row, only the line's row at rest is chosen (`__menuu_LastBtPrc` 3)
- [x] **Puzzle rooms** (area 1, maps 114..177 - the map table now has all 178): the 16 teleport
      stages play - the blocks, gems, weigh switches and crystals on their grid, a tap (or T,
      straight ahead) swapping places with a block or gem, the ESP count (at 0 an ability is
      refused with the original's mark), the crystals' scenes (`Uty_WarpCrystalCamera`), F5 the retry script. The 16
      psychokinesis stages play too: T (or a press on a block) lifts it, the arrow keys / WASD
      (or dragging and letting go, past the original's dead zone) send it along its row or column
      to the next block or wall, onto switches; T lets go for free; a block running into the
      leader resets the room. The 16 toughness stages too: a tap (or T) breaks a fragile block,
      or changes every red and blue block over (put-away ones drawn faint and walked through;
      one coming back on the leader resets the room). And the 16 pyrokinesis stages: a tap (or
      T) lights or puts out a candle switch - changing its candle blocks over (stages 48-55) or
      passing it on to its linked switches (56-63, with the original's beam); every switch lit
      brings the crystal. The original's pad: the "Left" count (or infinity) with its swell,
      the Retry button (blinking once the count runs out) and Help, both clickable, the
      punishment mark over a refused tap, and the "Puzzle Start" banner (call 2003) as a
      dungeon leads into a puzzle room; the leader's pose while holding a block and the
      landing quake. `crtool puzzles <dataHD>` lists every stage.
- [x] Field quakes (`Quake`, `FieldCamera::setOffset`): the scripts' Quake op (43) and the puzzle
      blocks' landings move the field view by the quake's whole pixels
- [x] Engine skeleton: SDL3 app callbacks, GL loader, 2D renderer (1024×768 letterboxed), data discovery
- [x] Vulkan renderer (`gfx/vk_device.cpp`) alongside OpenGL (`gfx/gl_device.cpp`) behind one
      interface: same output (captures differ in < 0.05% of pixels, single texels at nearest-
      filter boundaries); the self-test passes on both. Checked under the Khronos validation layer
      with synchronization validation (`VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
      VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true`): no errors or hazards over the self-test and live
      runs with FSR, HD textures, smoothing, MSAA and render scale
- [x] Video options (the Options screen's Display page; saved in settings.ini). The defaults are the
      original presentation - 1024×768 window, 4:3, painted rooms at the original's 2× following
      the player, native resolution, no anti-aliasing, vsync - and "Restore the original
      presentation" brings them back.
      - Resolution 1024×768 … 3840×2160; window, fullscreen (that display mode) or borderless
      - Aspect: 4:3 (original, letterboxed) or widescreen (the window's aspect, up to 21:9):
        battles, 3D rooms and fades widen; full-screen pictures (the title, Character Select's
        and the save screen's art, the script's cards) cover the whole width, cut at the top and
        bottom; the menus keep their left-hand group (headings, boards) to the screen's left edge
        and the right-hand one (plates, lists, Yes / No, the clock and Oz) to its right, as the
        later widescreen release does - the title, Camp, both save screens, shop, battle and its
        results, World Select, Final Battle, the field's corner buttons and a puzzle room's
        counter, taps and clicks following them (the manual's list with the Camp's); the list
        screens (Options, Scenarios), Back, the message boards and dialogue stay centred. The iPhone layout keeps
        its one centred screen
      - Painted rooms: Original (2×, a screen-sized window following the player and the scripts,
        as the game) or Fill (the port's: the same window zoomed until the room's painting covers
        the screen, so a wide screen shows no bars; it still follows the player and the scripts'
        pans). Settings: `painted_fill=0/1` (an old `painted_rooms=2` reads as Fill). The C key shows
        the collision and trigger meshes (off by default)
      - Render scale 50–200% and MSAA 2×/4×/8× (Vulkan): the frame renders offscreen at that
        size and is scaled to the window (bilinear); 200% doubles as supersampling
      - Temporal anti-aliasing / upscaling (Vulkan, the Graphics page): **FSR 3.1** (AMD's
        passes, `gfx/vk_fsr3.cpp` reimplementing the SDK's host side) and **DLSS** (NGX,
        `gfx/vk_dlss.cpp`), at native resolution - **FSR Native AA** / **DLAA** - or upscaling
        from Quality (1.5×), Balanced (1.7×), Performance (2×) or Ultra Performance (3×) per
        side; FSR's RCAS sharpening 0–100%. The scene - paintings, 3D, battles - renders at
        render size into colour + depth + motion vectors + a reactive mask with Halton sub-pixel
        jitter (the scene pipelines: `shaders/*` built with `SCENE`); motion comes from each
        draw's last-frame matrix and, for re-skinned models, last frame's vertices; blended
        surfaces that write depth (most of the game's models) count as solid, see-through ones go
        to the reactive mask. The upscaled frame then gets the UI (dialogue, menus, fades) at full
        resolution. MSAA is off meanwhile; map changes and battles start the history over.
        Measured against a 4×4 supersampled reference (battle, 1024×768): no AA 29.1 dB, MSAA 8×
        29.7, FSR Native AA 36.5, Quality 31.2, Balanced 29.8, Performance 28.1, Ultra 25.1.
        The game renders in ~0.1 ms at 4K on a desktop GPU and FSR costs 0.7–1.7 ms, so here the
        upscaling modes are for weaker GPUs; Native AA / DLAA is the quality option
      - **HD Textures** (Detail page; on by itself when `textures/hd/` is in the game folder - the
        README's [HD textures and HD models](../README.md#hd-textures-and-hd-models)): waifu2x / Real-ESRGAN upscales of every texture, made once on your
        machine and kept outside the project and the game data (they're derived from the game's art -
        personal use only). The engine finds each by the hash of the
        original's pixels and draws it at the original's layout size, with mipmaps and anisotropic
        filtering. To make them:
        `chaosrings --export-textures` (into `textures/export/` in the game folder)
        (676 distinct pictures - 556 lossless, 114 PVRTC, 6 16-bit on the iPad; with the Vita copy
        in `vita/` (Vita Assets on) it starts from the Vita's lossless versions of every picture it has
        alike - all 676 on 1.0.1's data - with `<ios hash>.cralias` files so each upscale also
        serves the iOS picture: the game finds them with or without Vita Assets), then `tools/hd_textures.py <game folder> [--esrgan <realesrgan-ncnn-vulkan folder>]` (into
        `textures/hd/`, where the game reads them) (2× by default, up to 4096 px). `--engine auto` (default) picks per picture by how
        the export says the game stored it: waifu2x CUnet (`waifu2x-ncnn-vulkan` on the PATH, or
        `--waifu2x`) for lossless ones (no denoise) and PVRTC ones (denoise 1), Real-ESRGAN x4plus for
        16-bit ones (it smooths their dithering away; waifu2x keeps it). On the Vita's lossless art
        halved and brought back, waifu2x CUnet measured 33.1 dB PSNR / 0.968 SSIM against Real-
        ESRGAN's 27.7 / 0.919 (Lanczos 30.5 / 0.945): Real-ESRGAN draws outlines and reshapes small
        details that aren't there; waifu2x is also ~15× faster. `--engine waifu2x` / `esrgan` puts
        everything through one; `--noise n` sets waifu2x's level, `--model` Real-ESRGAN's
        (`realesrgan-x4plus`, `-anime` crisper but flattens soft shading, `realesr-animevideov3`
        softest). Colour goes through the network, alpha is resampled from the original after
        see-through pixels take their neighbours' colour. `CR_HD_TEXTURES` points the engine
        elsewhere. Takes effect from the next room; pictures exported before the storage flags
        (older `.crraw`s) take waifu2x denoise 1 - export again for the per-kind choice
      - **Smooth Models** (Graphics page: Off / Smooth / Smoother): PN triangles at load time
        (`scene/smooth.cpp`) for characters, NPCs and monsters - 4× or 9× triangles on cubic
        patches through the original vertices, normals from the faces with a 60° crease, creases
        and mesh borders kept straight, UVs / colours / bone weights interpolated so animation is
        unchanged. `crtool smooth <dataHD> [2|3]` checks all 335 models: no new open edges, the
        original vertices unmoved, weights summing to 1, the rest pose skinning back onto the
        smoothed points, bounding boxes growing at most 2.3%
      - **HD Models** (Detail page; on by itself) - replacement models: the model bridge
        (`assets/gltf_model.cpp`). `--export-models [dir]` writes each package as glTF 2.0 (`.glb`,
        to `models/export/`): the skeleton's nodes (`node_<i>`) at rest as TRS (`computeLocalPoses`),
        skinned meshes in the rest pose with the rest pose's inverse binds, rigid meshes as their
        node's children in its space (an effect's node can rest at scale 0), unlit materials
        `cr_mat_<appearance>` with the textures as PNG (`tex_<k>`), the motions sampled at 20 a
        second (channels that leave the rest pose only). `models/hd/<package>.glb` / `.gltf`
        (`CR_HD_MODELS` elsewhere) stands in for the package's meshes at load (before Smooth
        Models, which leaves it alone): joints by name, the rest positions through the file's own
        skin (world x inverse bind), bound as skinMesh binds them - rigid meshes in their node's
        space, through the world when its rest can be undone - materials by name (pictures of their
        own decoded by stb_image and appended), the package's skeleton, motions and records kept.
        `crtool gltfcheck <data> <model.bin> [file.glb]` skins both in every motion: all 335 models (and 69 particle props aside, through Blender too) land
        exactly on the originals
      - Command line: `--original`, `--resolution 1920x1080`, `--windowed` / `--fullscreen` /
        `--borderless`, `--widescreen`, `--fill-paintings`, `--render-scale 150`, `--msaa 4`,
        `--upscaler off|fsr|fsr4|dlss|metalfx` (FSR 4: AMD's files in `fsr4/` - the README's [Settings](../README.md#settings); `CR_FSR4_DIR` elsewhere), `--upscale-mode native|quality|balanced|performance|ultra`,
        `--sharpness 0-100`, `--hd-textures`, `--smooth-models 2|3`, `--no-vsync`, `--fps n` (the frame rate's
        limit, 0 none); captures and the self-test start from the original
        presentation. `--capture … --settle n` draws the captured moment n times first (the
        upscaler's history converges), `--settle-moving n` draws n frames a game frame (1/20 s)
        apart, `--settle-fps n` 1/n s apart (60: the frames drawn between the game's)
- [x] C++ LZW + MCT/PVRTC decoders — match the Python tools on all formats, 441/441 decode in ~1 s
- [x] Engine: 3D renderer (GLES1.1 fixed-function emulation in shaders), figure system, audio
- [ ] Platform bring-up: Windows, macOS, Android packaging
- [x] Game logic: field, battle, menus, saves

## Field teardown regression check

`CR_SELFTEST_LIFECYCLE=1 chaosrings --selftest` exercises Return to Title during a
puzzle retry for each ability, a room change during an NPC scale animation, and
loading a save during the leader's teleport fade. It uses real room data and the
normal viewer/runtime paths; no player saves are written. Run with each data source
and an isolated `XDG_DATA_HOME` and `CR_SAVE_DIR`.

See [the transition audit](TRANSITION_AUDIT.md) for the original-code evidence,
before/after results, and limits of the crash investigation.

## Interrupted input checks

`ctest --test-dir engine/build -R input-cancel --output-on-failure` checks focus,
cancelled-touch and lifecycle-thread cancellation without game files. CR2/CR3
include the viewer cleanup check in that selection. CR1/Omega additionally use
`CR_SELFTEST_CANCEL=1 chaosrings --selftest` with local data to exercise their SDL
event path and an interrupted psychokinesis drag. See
[interrupted input handling](INPUT_CANCEL.md) for behavior and validation limits.

OpenGL / Android resume recovery is documented in [GRAPHICS_RECOVERY.md](GRAPHICS_RECOVERY.md).
The GL device retains live resource backups and rebuilds them in SDL's replacement
context while preserving scene handles; `gl-context-recovery` exercises actual context loss.

Mobile suspension timing is documented in [LIFECYCLE_TIMING.md](LIFECYCLE_TIMING.md).
Lifecycle clocks exclude background time from scene updates and fades; the
`lifecycle-clock` test checks long pauses, lifecycle threads and resuming.

Scene-owned speech, delayed battle audio, title transitions and unavailable
audio sources are covered by [SCENE_AUDIO.md](SCENE_AUDIO.md). CR2/CR3 include
`audio-player` and `viewer-scene-audio` CTests; CR1/Omega also have
`CR_SELFTEST_SCENE_AUDIO=1 chaosrings --selftest` with local game data.

Title-entry cleanup and the pending-save regression are documented in
[SESSION_UI.md](SESSION_UI.md).

Save-position restoration and load-confirmation follow-up:
[LOAD_STATE.md](LOAD_STATE.md).

Checked save replacement and failure recovery: [STORAGE_SAFETY.md](STORAGE_SAFETY.md).
