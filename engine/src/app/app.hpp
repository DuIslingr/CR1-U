#pragma once

#include "platform/vita_import_ui.hpp"
#include <SDL3/SDL.h>
#ifdef SDL_PLATFORM_ANDROID
#include <jni.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <functional>
#include <ctime>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <tuple>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "assets/hd_texture.hpp"
#include "audio/at9.hpp"
#include "scene/smooth.hpp"
#include "assets/gltf_model.hpp"
#include "game/save.hpp"
#include "game/shop.hpp"
#include "assets/animation.hpp"
#include "assets/collision.hpp"
#include "assets/battle_data.hpp"
#include "assets/event.hpp"
#include "assets/gxt.hpp"
#include "assets/psarc.hpp"
#include "assets/obb.hpp"
#include "game/encounter.hpp"
#include "game/event_vm.hpp"
#include "game/field_walker.hpp"
#include "game/stage_tables.hpp"
#include "game/battle_rules.hpp"
#include "game/genes.hpp"
#include "game/puzzle.hpp"
#include "game/treasure.hpp"
#include "game/trophies.hpp"
#include "assets/model.hpp"
#include "assets/texture.hpp"
#include "audio/music.hpp"
#include "audio/sound.hpp"
#include "core/file.hpp"
#include "core/timing.hpp"
#include "core/math.hpp"
#include "gfx/font.hpp"
#include "gfx/hud.hpp"
#include "gfx/menu_painter.hpp"
#include "gfx/renderer.hpp"
#include "platform/paths.hpp"
#include "platform/setup.hpp"
#include "platform/input_cancel.hpp"
#include "platform/atomic_file.hpp"
#include "platform/lifecycle_clock.hpp"
#include "platform/ui_text.hpp"
#include "scene/pose.hpp"

#ifndef SDL_main_h_
extern "C" {
#ifdef SDL_PLATFORM_ANDROID
SDL_DECLSPEC
#endif
SDL_AppResult SDLCALL SDL_AppEvent(void* appstate, SDL_Event* event);
}
#endif

namespace crapp {

using uitext::tr; // the port's own text in the player's language (platform/ui_text.hpp)
using uitext::trf;

enum class Mode { Textures, Models, Maps };

// Original animations are keyed in frames, played a frame a game frame (core/timing.hpp: 20 a second)
using cr::kFramesPerSecond;

struct LoadedModel {
    cr::Model cpu;                       // skeleton, skin data, rest pose
    std::vector<cr::GpuMesh> meshes;
    std::vector<cr::Texture> textures;
    std::vector<cr::Action> actions;     // only those that fit the skeleton
    int builtin = 0;                     // the package's own (slots 0..builtin-1); then <stem>e*.mca
    std::map<std::string, int> loaded;   // LoadAct files already appended: .mca -> action index
    int action = -1;                     // -1 = rest pose
    float time = 0;
    int loopFrom = -1;                   // after its end, frames loopFrom.. again (mdl_set_act_motion_loop); -1 whole
    int loopTo = 0;                      // ... up to this frame (0: its end)
    bool once = false;                   // played once, its end held (Anim's loop from -1)
    cr::MotionBlend blend;               // the 2-frame cross-fade into a new action (the player's)
    std::vector<char> slotOn;            // a battle model's package slots _btl_anm_load loads (empty: all)
    cr::Vec3 center;
    float radius = 1;
    int triangles = 0;
    std::vector<cr::Mat4> world;
    std::vector<float> skinned;
    std::vector<cr::Action> packageActions; // effects: every action, as materials' refGid name them (by gid)
    int materialTable = 0;                  // the action table (package action file) bound to them: _mdl_set_act
    std::vector<float> uvScratch;          // effects: a mesh's scrolled texture coordinates
};

// One playing eff3d effect (eff3d_set_with_pos[_and_ang]): an eff.bin model at a point, scaled
// (percent / 100) and turned about Y; deleted at its action's end unless it loops (until eff3d_delete)
struct Effect {
    int id = 0;
    cr::Vec3 pos;
    float time = 0;
    bool loop = false;
    float scale = 1, yaw = 0;
    float pitch = 0, roll = 0; // FrmPlayEff2: the record's X and Z angles (radians)
    bool faceCamera = false;   // FrmPlayEff at a record's point: turned to the camera each frame (mdl + 0xfc7, as a battle's)
    bool keepAngles = false;   // a battle effect whose +0x56f its caller cleared: its own angles, not the camera's
    int handle = 0;  // for stopping it
    int key = 0;     // FrmPlayEff's (effect + 1) x (actor + 1)
};

// A MuScrList's rows and touch (2.2.0 MuScrList_Proc 0x569b0, layout 0 of the table at 0xbc1e0: rows 48, the ease
// 8 a frame, a flick 10 a frame, the snap 20; the drag area (0, 76, 456, 208), the gauge (448, 68, 32, 208), the taps'
// boxes (192, 76 / 198, 256, 74), the line's (192, 150, 256, 48)). Positive down the list here (the original's d1f50
// is negative), in the list's units (tex2d - the table's boxes); scrlist:: (menus.cpp) runs it
struct ScrList {
    int off = 0;           // the rows' offset (-d1f50): row k on the line 150 at 48 k
    int target = 0;        // where the ease takes it (-d1f58)
    int drag = 0;          // the held drag's way (-d1f4c), added to off as the touch lifts
    int momentum = 0;      // a flick's way still to go (d1f60), 10 a frame
    bool momDown = false;  // (d1f5c == 0: the flick goes down the list)
    int key = -1;          // the list it belongs to (another starts settled on its focus row)
    int focus = 0;         // the focus row last seen (MuScrList_Draw's d1f84: SE 1 as it changes)
    int quiet = 0;         // d1ee0: no focus SE for 4 frames after a pick or Back (__ScrListSelectSePlay)
    bool byKey = false;    // the port's keys moved the focus: the rows ease after it (the focus doesn't follow them)
    enum Hold : uint8_t { None, Rows, Gauge } hold = None; // MuCom_PadChkScroll's touch on the rows, ComUty_PadChkMove's on the gauge
    bool moved = false;    // (d1eec: the touch went from where it started - its lift is no tap)
    float startY = 0;      // (+0x10: where the touch started)
    float lastY = 0;       // where it was at the last move seen
    double lastT = 0;      // and when (s)
    float vel = 0;         // touchesMoved's +0x98: the finger's way up in a 60th of a second (points), the last move's
    int shown() const { return off + drag; }
};
namespace scrlist {
constexpr int kRow = 48, kEase = 8, kFlick = 10, kSnap = 20; // (0xbc1e0 +0 / +4 / +8 / +0xc)
int focusOf(const ScrList& s, int n);          // __MuScrList_GetFocusPos
bool atRest(const ScrList& s);                 // no flick, at its target: a tap on the line chooses
bool rests(const ScrList& s, int key);         // ... and not held (or not stepped yet): a confirm on its row is taken
void settle(ScrList& s, int row);              // FUN_000558d0(row, 1): MuScrList_SetListPosFromItemNo
void jump(ScrList& s, int row);                // FUN_000558d0(row, 0): the pills' jumps
// A list frame: a new list (`key`) settled on `cursor`; a cursor moved by a key brought the rows after it; the ease and
// the flick; `cursor` follows the rows. True as the focus row changes with them (SE 1, MuScrList_Draw)
bool frame(ScrList& s, int key, int& cursor, int n);
bool ready(ScrList& s, int key, int cursor);   // (the frame's first: a new list settled; true then)
bool follow(ScrList& s, int& cursor, int n);   // `cursor` from the rows now (true: changed, SE 1)
float shownBetween(const ScrList& s, int n, float sub); // the rows' offset `sub` of the way to the next frame's (drawing)
void press(ScrList& s, float x, float y, int n, double t); // a touch going down (the list's units; t in s)
void move(ScrList& s, float x, float y, int n, double t);  // ... held there
bool lift(ScrList& s, float x, float y, int n, double t);  // ... lifting: true when it was a tap (scrlist::tap's)
// A tap's lift at (x, y): 0 none of the list's boxes, 1 the list moved (a pill, a row up or down), 2 the line's
// row chosen, 3 the line's while the rows still move (nothing)
int tap(ScrList& s, float x, float y, int n, float rowX = 192);
} // namespace scrlist

struct App {
    crinput::CancelWatch inputCancel;
    crtime::LifecycleClock clock;
    std::atomic<bool> graphicsReset{false};
    SDL_ThreadID gameThread = 0;
    bool pointerCancelled = false;
    bool pointerLast = false;           // the last press a touch / click (no key or pad since): touch play's look
    double inputTime = 0;               // the event being handled's time (s): a list's flick (scrlist::move)
    SDL_Window* window = nullptr;
    bool rendererReady = false;
    cr::Renderer renderer;
    cr::Hud hud;
    std::string status;  // what the title bar shows, also drawn on screen
    std::string dataDir;
    // The Vita release (PCSG00497) as a source of assets (--vita, CR_VITA or settings.ini's vita=):
    // cr1.psarc's textures, model packages and scripts (every .evt: eight languages, the voice
    // cues), its sound/ voices (voiceevnt / voicebtl.psarc) and music (bgm.psarc)
    std::string vitaPath;                  // the setting (applies at the next start)
    std::string vitaLoaded;                // what this run opened
    std::string vitaNote;                  // Options: the last folder chosen's outcome
    std::string vitaFound;                 // the copy found in vita/ (used while vitaPath is "": not written to settings.ini)
    bool vitaNone = false;                 // turned off (settings.ini's vita=none): no Vita assets, not the one found either
    std::string vitaRoot;                  // its CR1 folder (resources/, sound/)
    std::string vitaSound;                 // its sound/ folder (with the trailing '/')
    bool vitaOnly = false;                 // no iOS data: the Vita copy is the whole game
    cr::PsarcArchive vita;
    cr::PsarcArchive vitaBgm, vitaVoice[2];
    int vitaTextures = 0;                // how many images / model packages came from it
    int fanTextures = 0;                 // how many images came from the fan translation's archive (Vita sheets too)
    // The Android release (Google Play) as a source of assets (--android, CR_ANDROID or
    // settings.ini's android=): its expansion file's textures (8-bit palettes where the iPad's
    // are PVRTC) and the art only it has (docs/ANDROID.md), its table read from the APK beside it
    std::string androidPath, androidLoaded, androidNote;
    std::string androidFound;              // the copy found in android/ (used while androidPath is "")
    bool androidNone = false;              // turned off (settings.ini's android=none)
    cr::ObbArchive android;
    bool androidOnly = false;              // no iOS data: the Android release is the whole game
    int androidTextures = 0;
    Mode mode = Mode::Textures;

    std::vector<std::string> textures;
    int texIndex = 0;
    cr::Texture currentTex;
    cr::MctInfo texInfo;

    std::vector<std::string> models;
    std::vector<std::string> animFiles;
    std::vector<std::string> maps;      // field collision meshes (*_10.cmp etc.)
    int mapIndex = 0;
    cr::GpuMesh collision;
    int collisionPolys = 0;
    cr::GpuMesh fieldShadows;            // the field's shadow fans (drawShadowFans)
    std::vector<float> fieldShadowTris; // ... this frame's triangles (xyz x 3 each)
    std::vector<uint8_t> fieldShadowAlpha; // and their vertices' alpha
    int shadowsDrawn = 0;               // (tests: field shadows drawn so far)
    // (tests: the last frame's 2D order - the sequence numbers of its portraits, its front fade and
    // its message text, 0 none)
    struct Order2D { int seq = 0, portrait = 0, frontFade = 0, text = 0; } order2d;
    int frontFadeDrawnAt = -1;          // drawFrontFade: the frame it last drew (once a frame)
    int frameNo = 0;
    cr::Texture charSheet;              // tex2d slot 0x32: window_char (2.2.0: the languages' names, the boards' names)
    bool charSheetTried = false;
    float nearPlane = 11, farPlane = 2000; // setCamera3D's, the last field frame's (tests)
    std::string mapProps;               // the field's alpha model (occluders) shown with the current map, if any
    bool showCollision = false;            // C: the collision and trigger meshes over the field (a debugging aid)
    bool showBackground = false;        // B: show the field's pre-rendered background
    bool hideHud = false;               // --capture renders without the text overlay
    bool padKeyNow = false;             // a key sent for a controller button (padKey): its Esc never quits
    bool viewer = false;                // launched as the viewer (--viewer / --map / --model ...): its map / model stepping keys
#ifdef CR_RELEASE
    bool showHud = false;               // the status / key help at the top: off in a Release build (F3)
#else
    bool showHud = true;
#endif
    cr::Texture background, foreground; // dXXXX-b00a00.mct / dXXXX-f00a00.mct
    cr::StageCamera stageCam;           // the field's camera from its event file
    bool haveStageCam = false;
    std::vector<cr::StageCamera> stageCams; // every map number using this collision file
    std::vector<float> stageFit;            // fraction of collision vertices each camera frames
    int stageCamIndex = 0;
    bool stageCamBorrowed = false;          // no camera of its own: best fit from the same family
    cr::Collision collisionData;           // the current field's collision, for walking on
    int mapNumber = -1, area = -1;         // the field being shown (map 0..129, area = event file)
    cr::EventFile events;                  // the current area's event file
    std::vector<cr::FieldNpc> npcs;        // this map's NPCs and trigger boxes
    std::vector<bool> npcWarps;            // per NPC: its touch script warps (from a trial run)
    cr::GpuMesh triggerMesh;               // trigger boxes, shown with the collision overlay
    cr::GpuMesh puzzleBeams;               // the candle switches' beams (CandleSwitch::draw3D)
    cr::GpuMesh battleShadows;             // the fighters' floor shadows (_btl_shadow's fans)
    cr::GameState game;                    // flags / variables the scripts use (new game)
    int lastKick = 0;                      // G+0x358e4: the touch box last kicked - kept across warps and loads,
                                           // 0 once the leader stands in none (RectWrapper::checkEventKick, 2.2.0 0x3dcfc)
    std::map<int, int> examineLinger;      // FollowWindow / FlagWindow: an NPC's window, frames left after leaving reach (10)
    std::string lastWarp;                  // shown in the status line
    float loadPoint[4] = {};               // prty +0x10..0x1c: where the field last loaded the leader (x, y, z, degrees)
    std::string lastEvent;                 // last examined object / items, for the status line
    cr::Hud dialogueHud, promptHud, itemHud;
    std::array<cr::Hud, 16> lineHud;       // the message window's lines one by one (some centred; _PutMsg's 16 slots)
    cr::EventRunner runner;                // the script being played, a frame at a time
    cr::SoundSystem sound;                 // sndeff.bin through SDL audio
    cr::MusicPlayer music;                 // bgmNN.caf (AAC) through FAAD2 + SDL audio
    // Mixer, 0..100 in steps of 10 like the original's Options gauges (BGM, SE and voice 80 by
    // default - _InitSystemData; master is an addition)
    struct Mix { int master = 100, music = 80, effects = 80, voice = 80; } mix;
    bool optionsOpen = false;              // V: the Options screen (__menuu_Option*, plus our pages)
    int optionsPage = 0;                   // Game, Sound, Display, Graphics
    int optionsRow = 0;                    // the cursor: a row, or kOptionsBackRow
    int optionsScroll = 0;                 // the first row shown (a page of more than kOptVisible scrolls)
    bool optionsBarDrag = false;           // the scroll bar's thumb held
    int optionsAnim = 0;                   // frames since OptionPrc 3 (windows 0 and 5 on; 4, a frame on, 1 and 2)
    // A change of OptionPrc's windows (optionsWindows): kind 1 a page turned (5 -> 6 -> 7: the page's halves off, 5 frames,
    // the new page's on), 2 a question asked (7 -> 8 -> 9 / 0xc), 3 its windows going on No or Reset's second Yes (0xb /
    // 0xe -> 6), 4 going on Return to Title's Yes (0xd: FUN_00071610), 5 Back (0x17 -> 0x19 -> 0x1a: the windows off,
    // Options gone 8 frames on); t frames since the tap, `page` the page left, `ask` the question shown
    struct OptSlide { int kind = 0, t = 0, page = 0, ask = 0; } optionsSlide;
    int optionsBob = 0, optionsBobDir = 1; // ComUty_CmdBack's arrows
    // A gauge a touch holds (FUN_000493b4: ComUty_PadChkMove's 3 - the knob follows the finger in steps of 10; let go
    // or slid out of its box, 2 - __MuOptionSetInfo writes the volume and sounds it): its setting, row and the value shown
    struct OptGauge { int* gauge = nullptr; int row = -1, shown = 0, sound = -1; } optionsGauge;
    // ComUty_SideGuageDraw's fill (+0x14 the knob, +0x1c a count of 10, +0x20 the old knob): the knob moves at once, the
    // blue fill slides from the old knob to the new over 10 frames
    struct GaugeFill { const int* gauge = nullptr; int to = 0, from = 0, count = 0; };
    std::vector<GaugeFill> optionsFills;
    float optionsClock = 0;
    bool environmentEffects = true;        // the original's Environment Effects (weather; stored)
    bool cleanTextOutline = true;          // Text Outline: Fixed (one antialiased pass) or Original (the eight offset copies; stored)
    bool lockLandscapeFlipped = false; // the landscape direction retained by the orientation lock
    bool lockOrientation = true;           // Lock Screen Orientation (stored; on for new data: 2.2.0 71928 sets +0x32163 bit 0)
    cr::MenuPainter menu;
    bool persist = true;                   // settings.ini is written (not by tests and captures)
    // The title: the boot script (j001_t99's EvrStart 0: the logos, the title picture and music,
    // then Util 0's menu - Start / Scenarios / Options)
    bool booting = false;                  // no field behind it; the script ticks on its own
    float bootClock = 0;
    bool titleOpen = false;                // Util 0
    int titleCursor = 0;
    int titleAnim = 0;
    int titleStage = 0;                    // __menuu_TitlePrc: 0 the title's art alone, a tap away (state 1); 1 the plates (2..4);
                                           // 2 Start's plates leaving (5, 0x16 .. 0x18); 3 Scenarios / Options (6 .. 0xb)
    int titleSub = 0;                      // stage 3: 1 Scenarios, 2 Options (opened on the tap's frame + 1)
    int quitAsk = 0, quitConfirm = 1;      // Quit's question (ours: the title's Quit, CRO-U #16; Esc / Back, #17), No under the cursor
    bool titleBack = false;                // stage 1 after a sub-menu: the strip back (TitlePrc 7 / 10), the plates 2 frames on
    int resumeIn = 0;                      // the Progress Tracker's Yes: frames of black left before the load (TitlePrc 0x16 / 0x17)
    int titleReturnIn = 0;                 // Options' Return to Title: frames of black left before the title (OptionPrc 0x18 / 0x19)
    std::string uiLang = "auto";           // the port's own text (platform/ui_text.hpp): "auto" (the text language's) or a code
    cr::Texture titleArt[2];               // __menuu_TitleSet: title1.mct (MuCom slot 0x11), chaos.mct (0x12)
    bool optionsFromTitle = false;         // ModeOptionMenu(1): Reset Data instead of Return to Title
    int resetAsk = 0, resetConfirm = 1;    // Reset Data's two questions (OptionPrc 9 / 10: 1, 2), Return to Title's (0xc / 0xd: 3),
                                           // the desktop's Quit Game (ours: 4); No under the cursor
    bool captureTitle = false;             // --capture ... --title
    // Video. The defaults are the original presentation: a 1024x768 window, 4:3, the paintings at
    // the screen's height, native resolution, no MSAA, vsync
    struct Video {
        int width = 1024, height = 768;    // window size (windowed) or display mode (fullscreen)
        int display = 0;                   // 0 windowed, 1 fullscreen (that mode), 2 borderless (the desktop's)
        int fullscreenKind = 2;            // F11 / Alt+Enter's fullscreen: the last one chosen (1 or 2)
        int savedDisplay = 0;              // settings.ini's display=: Options' choice alone - F11 / Alt+Enter and the
                                           // command line change display for the session (CRO-U #15)
        int toggleKind = 0;                // F11's fullscreen this session (0: fullscreenKind's)
        bool avoidCutout = true;           // phones: the layout kept clear of a camera's notch / punch hole (Options, Display)
        bool cutoutBars = false;           // ... and the picture too: boxed inside the safe area, black bars over the cutout
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
        bool widescreen = true;            // the screen widens to the window (up to 21:9); else 4:3 (a phone's: wide, filling it)
#else
        bool widescreen = false;           // the screen widens to the window (up to 21:9); else 4:3
#endif
        int paintings = 0;                 // painted rooms: 0 the original's (2x, a screen-sized window following
                                           // the player), 1 Fill: the same, zoomed until the room's painting covers
                                           // the screen (no bars on a wide screen) - the port's own
        int renderScale = 100;             // % of the window's pixels (Vulkan)
        int msaa = 1;                      // 1, 2, 4, 8 (Vulkan)
        bool vsync = true;
#ifdef SDL_PLATFORM_IOS
        int frameLimit = 0;                // (an iPhone's ProMotion: 120 - Info.plist's CADisableMinimumFrameDurationOnPhone)
#else
        int frameLimit = 60;               // frames drawn a second at most (0: as many as the display takes); the
                                           // game itself runs at 20 (core/timing.hpp), the frames between show
                                           // it moving
#endif
        int upscaler = 0;                  // 0 off, 1 FSR 3.1, 2 DLSS (Vulkan; MSAA is off meanwhile)
        int upscaleMode = 0;               // kUpscaleModes: 0 native AA (DLAA) .. 4 ultra performance
        int sharpness = 25;                // % (FSR's RCAS pass; 0 = none)
        bool hdTextures = false;           // upscaled replacements from hdDir (what loads next)
        int smoothModels = 0;              // 0 off, 2 / 3: PN-triangle level for characters and monsters
        bool hdModels = false;             // replacement models from modelsDir (glTF; what loads next)
        int anisotropy = 16;               // anisotropic filtering's samples on the mipmapped textures (1 off)
        bool sharpTextures = false;        // those magnified by the nearest texel (square pixels up close)
        int layout = 0;                    // 0 the data's own (2.2.0's iPhone layout for its data), 1 iPad, 2 iPhone, 3 Android
    } video;
    bool phoneData = false;                // the data is a voiced iPhone release's (voiceevnt.bin: 2.2.0)
    std::string hdDir;                     // HD textures: textures/hd/ in the game folder, or CR_HD_TEXTURES
    int hdLoaded = 0, hdMissing = 0;       // replacements found / not found since startup
    std::set<std::string> hdRefused;       // replacements left out (not their pictures' shape): said once
    std::string modelsDir;                 // replacement models: models/hd/ in the game folder, or CR_HD_MODELS
    int hdModelsLoaded = 0;                // since startup
    int language = 1;                      // text language (cr::kLanguageName): English by default
    // A fan translation as a language of its own (cr::kFanLanguage): `language` stays English's (its
    // layout, its font), the messages the translation's own files' and its art over the game's
    bool fanText = false;
    struct FanSource {                     // translation/<code>/: its rePatch's cr1.psarc, or the files themselves loose
        cr::PsarcArchive archive;
        std::unordered_map<std::string, std::string> files; // base name (lower case) -> path
        std::string where, code;           // where it was found; its language ("ru": the folder's name, else its text's)
        bool isOpen() const { return archive.isOpen() || !files.empty(); }
        bool read(const std::string& name, std::vector<uint8_t>& out) const;
    };
    FanSource fanArchive;                  // not open: none
    std::string fanName;                   // its language ("Russian"; settings.ini's choice 8)
    bool englishPatched = false;
    // Options' Cheats page (the port's own; settings.ini's cheats=): the party's HP and MP never run down (in battle
    // the blows still show their numbers), the Oz held at the most there can be, EXP won multiplied, the party
    // striking first in every random battle, no random battles, the party's blows felling a monster at once, the Break
    // the pair's and full all battle long
    struct Cheats {
        bool hp = false, mp = false, oz = false, firstStrike = false, noEncounters = false, oneHit = false, fullBreak = false;
        int exp = 1; // EXP multiplier: 1, 2, 3, 5, 10
    } cheats;
    std::string screenLogged;              // the last "screen:" log line's values (logged again when they change)           // the copy's own English is a fan translation's (patched in place: named so)
    cr::Font font;                         // the game's text in the language's face (applyLanguage: one of these three)
    cr::Font fontLatin;                    // ArialMT's metrics (Arial / Liberation Sans): every language but Japanese
    cr::Font fontCjk;                      // a CJK system font: Chinese / Korean glyphs Arial lacks; the rest without a Latin face
    cr::Font fontCjkBold;                  // its bold weight: Japanese (2.2.0's HiraKakuProN-W6)
    int fontFaceGeneration = -1;           // (the face `font` was assigned at)
    std::vector<std::vector<int>> dialogueVoices; // per page: voice clips it starts (0x1e)
    int dialogueSerial = 0, voicedSerial = -1, voicedPage = -1; // which page's voices were started
    std::vector<int> voiceQueue;           // further clips of the same page (the first too while voiceHold)
    // The story line's slot as _sound_effprc runs it: busy (+0x2c, what _voice_evnt_is_playing reads) from the start
    // until two frames after its sound has stopped (+0x30 = 2, counted down once stopped); a stop asked in its first 4
    // frames (+0x31 = 4, down a frame) waits for them (+0x32): __effstop. tickVoiceLine is the frame's _sound_effprc
    struct VoiceLine { bool busy = false, cutLater = false; int first = 0, tail = 0; } voiceLine;
    bool voiceHold = false;                // PrcMsg's 0x1e met with a line busy (25455-25457): the page's text waits
    bool voiceKeep = false;                // PrcMsg 0x1e 0xffff (G+0x337f0): the clip goes on past the next tap
    bool voiceCloseKeeps = false;          // the message shown ends with 0x13 / 0x14: its close leaves the clip
    int voicesPlayed = 0;                  // for tests
    int soundTestEntry = 0;
    std::vector<int> voiceEntries;         // bank entries marked as voice (sound test, T)
    cr::Hud optionsHud;
    cr::Texture windowTex;                 // window_hd.mct: the game's UI atlas (panels, badges, …)
    bool androidWindow = false;            // this atlas keeps its dialogue parchment in window_cutin_<w>
    cr::Texture parchPaperTex, parchStreakTex; // splitParchment's: the phone parchment's paper and its name streak apart
    unsigned parchSplitFor = ~0u;          // (the window atlas they were made from)
    float parchTop = 0;                    // the split paper's top edge beside the streak (piece units): it stays put as the paper scales
    cr::Texture cutinWideTex;              // window_cutin_<w>.mct (Android, slot 0x30): androidCutin's
    std::string cutinWideName;
    float footPrev = 0;                    // player's animation time last frame (footsteps)
    std::vector<uint32_t> soundLog;        // every sound started (self-test)
    std::vector<uint32_t> menuSoundLog;    // the menus' sounds, latest last (self-test)
    std::string runnerWhat;                // what started it, for the status line
    // Scripts the game starts itself when a field loads (fldread_prc): script 0 when the area's
    // file loads (init_evnt), EvrStart entry 5 on other room changes. Queued until the running
    // script (e.g. the exit that warped here) finishes.
    enum class Entry { None, Area, Room } pendingEntry = Entry::None;
    int entryArea = -1;                    // area whose script 0 last ran
    std::map<int, bool> npcShown;          // Born / Kill in this room (npc 0 = the player)
    struct Move {                          // FrmAdjc / FrmAdjc2 (npc_autoctl_prc), npc 0 = the player
        int npc = 0;
        cr::Vec3 from, to;
        float yawFrom = 0, yawTo = 0;      // radians, when turning
        bool turn = false;
        bool tilt = false;                 // FrmAdjc2 1 / 10 / 20: the x / z angles carried over the move too
        float tiltFrom[2] = {0, 0}, tiltTo[2] = {0, 0};
        int mode = 0;                      // 2: y moves too, else it follows the floor
        int frames = 1, t = 0;
    };
    std::vector<Move> moves;
    struct Rescale {                       // AdjScale (npc_autoctl_set_scale: autoctl mode 3) from -> to over `frames`
        int npc = 0;
        float from[3] = {1, 1, 1}, to[3] = {1, 1, 1};
        int frames = 1, t = 0;
    };
    std::vector<Rescale> rescales;
    std::set<int> placedNpcs;              // actors a script placed or showed: parked slots (y 1000, origin) appear
    std::map<int, std::map<int, int>> actorSlots; // LoadAct: npc -> slot -> action index in its model
    struct ScriptCam {                     // FrmSetCam / FrmAdjCam / FrmPanCam after CameraFree
        bool free = false, set = false;
        cr::Vec3 eye, target, eyeFrom, eyeTo, tgtFrom, tgtTo;
        int frames = 0, t = 0;
    } cam;
    // The painted field's scroll (FieldCamera +4 / +8): the view's centre moved from the screen's,
    // x right and y up; ScrollAutoCtl's slide (FrmAdjCam / FrmPanCam) from -> to over `frames`
    struct FieldScroll {
        float offX = 0, offY = 0;
        // The scroll the scripts set (GetScroll / SetScroll's): not held to the painting - only what is
        // shown is (offX / offY) - so FrmPanCam there and back again over its edge comes back where it was
        float curX = 0, curY = 0;
        bool scripted = false;
        bool followed = false;  // the view has followed the leader since the map's entry (its first follow is at once)
        bool sliding = false;
        float fromX = 0, fromY = 0, toX = 0, toY = 0;
        int t = 0, frames = 0;
        int mapScrolls = 0;                // Mapscroll ops seen (self-test)
    } scroll;
    // Scene effects (ScnEffectRead / ScnEffectStart / ScnEffectProc): a dungeon's weather drawn over
    // the field - fog, snow, rain, sun. The set's textures (Tex2d slots 49..72), which effects are on,
    // their frame counters and UpdateRandom's three fading alpha channels
    struct SceneFx {
        int set = -1;
        std::array<cr::Texture, 24> tex;   // slot 49 + i
        std::array<bool, 21> on{};
        std::array<int, 21> timerA{}, timerB{};
        struct Channel {
            int marker = -1, state = 0, count = 0, holdLen = 0;
            int alpha = 255, inc = 0, fadeIn = 1, fadeOut = 1, hold2 = 1;
        } ch[3];
        int holdMin = 60, holdMax = 120;
        uint32_t rng = 12345;
        int spaceDrift = 0, spaceRise = 0; // 0xddfb8: the fog's drift (0..480); 0xddfb4: the rise (Up +1, Down -1)
    } fx;
    cr::Texture speedLinesTex;             // syuutyuusen_hd.mct (Tex2d slot 47, tex2d_setup_tex): scene effect 1
    struct Portrait {                      // Tex2d slots (+0xbd10 + slot * 0x70 in the original)
        cr::Texture tex;
        int image = -1;
        bool hd = true;                    // read from its _hd file (drawn at half its pixels); else drawn whole
        float x = 0, y = 0, alpha = 0;     // 1024x768 screen pixels
        float home = 0;                    // resting x (left / right / centre)
        int side = 0;                      // -1 left, 1 right: the side it slides from
        float shade = 1;                   // 0x1c in a message dims the listener's side to 128/255
        float xFrom = 0, xTo = 0, yFrom = 0, yTo = 0; // the slide (+0x14..+0x1e): t of frames
        int frames = 0, t = 0;
        float aFrom = 0, aTo = 0;          // the fade (+0x20..+0x26): aT of aFrames
        int aT = 0, aFrames = 0;
        float gFrom = 1, gTo = 1;          // the grey level (+0x28..+0x2e, low bit 0x20) into shade
        int gT = 0, gFrames = 0;
        bool dying = false;                // low bit 2 (+0xbd0c = -1): goes once its fade and slide end
        uint16_t flags = 0;                // the slot's flag word (+0x4): Tex2d flags OR'd in
        float scale = 1;                   // 0x40: centre images zoom from 200% to 100% over 4 frames
        int zoomT = 0, zoomFrames = 0;
    };
    Portrait portraits[16];
    bool itemWindowOpen = false;           // Uty_GetItem
    struct ItemWin {                       // its slot (_Uty_GetItem_Proc / _Put): +0 the slide (the band at
        int slide = 0, fade = 0;           // tex2d y slide x 32 - 32), +2 the fade-out once flag 0 is up
        int icon = -1;                     // +4: the item's icon (GetIconNoFromItemNo - 1), 0x3f the Oz
        int message = 0;                   // FUN_00039a5c(.., 6, n): 57010, 57085 (Oz) or 57094 (item 0x1b6)
        bool oz = false;
    } itemWin;
    // The skip corner: _PrcMsg turns a page (and ends typing) on every frame _pad_chk_circle(476, -16, 20)
    // finds a touch held there - pages turn while it's held and stop with the finger. skipHeld: 1 the X
    // key, 2 the pad's square, 4 a pointer held on the corner; skipScene = any of them
    unsigned skipHeld = 0;
    bool skipScene = false;
    int msgStyle = 2, msgLines = 2;        // the script's last Open: the message window's style and lines
    // The window itself (PrcWin: _SetWin / _ClrWin): 0 none yet, 1 / 2 fading in over 4 frames
    // (the text waits), 3 up, 4 / 5 fading out over 5 frames, 6 gone
    struct MsgWin { int state = 0, t = 0; float alpha = 0; } msgWin;
    bool fieldHidden = false;              // Screen's toggle (gac + 0x39c3e): the field not drawn
    double playSeconds = 0;                // TOTAL PLAYTIME: time on the field and in battles
    // The save / load screen (__menuu_SaveLoad*): from the Camp menu (save) or the title's Start
    // (load / new game). phase 0 choose, 1 confirm (Yes / No), 2 done (a message, then it closes)
    struct SaveScreen {
        bool open = false, load = false, haveSave = false;
        int cursor = 0, phase = 0, confirm = 0, message = 0, timer = 0, anim = 0;
        int pending = 0;                   // what Yes does: 1 save, 2 load, 3 new game
        bool startAfter = false;           // the last battle / clear data's start waits out 57083's 20 frames
        bool toTitle = false;              // Util 6's (SetModeSaveLoadMenu 3 / 4): the title follows, saved or not (SaveLoadClr)
        bool perfect = false;              // mode 4 (Util 6 with flag 0 - after Qualia): d34b7, the "perfect save", no face boards
        bool askLeave = false;             // ... its "return to the title without saving?" (0x3c) after a No
        int kind = 0;                      // the title's choice, var 1 on the way out (SaveLoadClr):
                                           // 1 the last battle, 2 new, 3 new with the clear data, 4 load
        int lines[3] = {};                 // the message board's further lines (system message ids)
        unsigned emblems = 0;              // the pair's three emblems (flags 31 + 2p, 32 + 2p, 39)
        bool allClear = false;             // flags 32, 34, 36, 38: every pair's story cleared
        bool cleared = false;              // flag 40 + p: this pair has clear data to carry over
        cr::SaveData data;                 // the save slot's contents (shown on the left)
    } saveScreen;
    bool campOpen = false;                 // the Camp menu (K on the field)
    // The shop (Util 2, __menuu_Shop*): Talk / Buy / Sell, then a category, the list, how many,
    // Yes / No. Talk hides it and plays the area's EvrStart 4 (the shopkeeper) while the script
    // that opened the shop is parked.
    struct Shop {
        int backIn = 0;                    // ShopPrc 3 / 3-4: frames after the talk before the windows come back
        // Back on Talk / Buy / Sell (ShopPrc 2 -> 6 -> 7 -> 8): frames since the tap + 1, 0 none - the windows go on
        // the next frame, the music fades out (__bgmgo(0x8000000)) on the 7th and ShopClr closes on the 8th
        int out = 0;
        // Member: __Buy_CharChoiceProc's pair (Buy's Weapons / Armor / Jewel, Sell's all but Items)
        enum Phase { Main, Category, Member, List, Count, EquipAsk, Talk } phase = Main;
        bool open = false, selling = false;
        // listCursor: the focus row, on MuScrList's line at y 150; scroll: the rows' offset now, on
        // its way to 48 x the focus 8 a frame (listTop: kept equal to the focus)
        int cursor = 0, category = 0, listCursor = 0, listTop = 0, count = 1, confirm = 0;
        ScrList scroll;
        int mark = 0;                      // the message board's mark (ComUty_PictAnimInit(1, 4, 20): out and back)
        int bob = 0, bobDir = 1;           // ComUty_CmdBack's arrows (0..5 and back)
        int member = 0;                    // the board's character: the pair's first (0) or second
        int bgmBack = 0;                   // ShopSet: var 0, the music to put back as it closes (+0x18)
        bool noBgmRecovery = false;        // SetShopBgmNoRecovery (Uty_EndMenu 2) (+0x1c)
        int anim = 0, timer = 0, message = 0; // message: the board's system message (0 none)
        int level = 2;                     // MuCom_GetShopBuyLevel
        bool talkRunning = false;          // Talk's script is the runner (the shop's own is parked)
        std::vector<int> list;             // the category's items
        cr::Texture keeper;                // c101_L01_hd.mct: the shopkeeper
    } shop;
    cr::EventRunner parkedRunner;          // the script that opened the shop, while Talk runs
    float shopClock = 0;
    cr::ItemTable itemTable;               // sys.evt: item prices, icons, kinds
    // Character Select (Util 4, __menuu_Start*): the boot script's pair choice before the save /
    // load screen; the chosen pair (1..4) goes to var 1 through that screen
    bool scenariosOpen = false;            // Scenarios (the title's; __menuu_History*): the story flow chart
    float scenariosScroll = 0;
    float scenariosHScroll = 0;            // the iPhone layout's (2.2.0): sideways, tex2d 0..-120
    int scenariosAnim = 0;                 // frames since __menuu_HistorySet (HistoryPrc 0's WinDispOn a frame on)
    int scenariosOut = 0;                  // Back (HistoryPrc 1 -> 2): frames since the tap + 1, 0 none
    int scenariosBob = 0, scenariosBobDir = 1; // ComUty_PictMoveDraw's count for the arrows: 0..4 and back, a unit a draw
    float scenariosClock = 0;
    cr::Texture scenariosSheet;            // flow_hd.mct
    cr::GameState scenariosFlags;          // every pair's saves together (the original's system data)
    bool manualOpen = false;               // Options > Instruction Manual
    // The topics' MuScrList (layout 0, as the Camp's Items list): the focus row - the one on the line at 150 -
    // and the rows' offset now, 48 x the focus row once settled, 8 a frame toward it (MuScrList_Proc)
    int manualCursor = 0;
    ScrList manualScroll;
    int manualAnim = 0;                    // frames since the list was started (MuScrList_Start: its windows come)
    int manualFrames = 0;                  // frames since the manual was chosen (Options' windows going: FUN_00071444)
    int manualOut = 0;                     // its Back (OptionPrc 0x11): frames since the list's windows began going + 1, 0 none
    struct ManualPointer {                 // a touch on the list (MuScrList_Proc): a drag scrolls it, the gauge's thumb follows
        bool down = false, dragging = false, bar = false;
        float startX = 0, startY = 0, lastY = 0;
        float curPx = -1e9f, curPy = -1e9f; // where it is now (the frame's pixels): Back lit while held
    } manualPointer;
    int manualIntro = 0;                   // the page shown before a topic is chosen (56035), 0 none
    bool charSelectOpen = false;
    int charSelectCursor = 0, charSelectAnim = 0, chosenPair = 1, charSelectPage = 0;
    cr::Texture charSelectArt;
    struct Camp {                          // the Camp menu's page and cursors (__menuu_CampMain*)
        enum Page { Main, Items, Equip, Status, Genes } page = Main;
        enum Phase { List, Member, Slot, Ask, Entries, Result, Exit } phase = List; // Status: Slot = the member's
                                           // details; Entries: a plate's known-entry list (EquipProc 0x1a-0x1d,
                                           // Genes 4-5); Result: the board after an item is used (CampMainPrc 0's
                                           // 8-10); Exit: the Emergency Exit's frames (0's 7, 0xf-0x12, then
                                           // CampMain 9, 0xd-0x10)
        int cursor = 0;                    // Main: the plate
        int category = 0;                  // Items: campui::kCategoryKind index
        std::vector<int> list;
        int listCursor = 0, listTop = 0;
        int plate = 0;                     // Entries: the plate chosen
        int plateCursor = 0, plateTop = 0; // ... and where the plate list was, for Back
        int member = 0;                    // the pair's first or second
        int slot = 0;                      // Equip: weapon, armor, jewel, Human Genes, gene plates 1-3
        int slotTop = 0;                   // the slot list's first row shown (a MuScrList of seven)
        bool direct = false;               // Equip from a face board's tap (CampMain 7's 5): Back leaves the page
        int count = 1, confirm = 0;        // Items: how many seeds, Yes / No
        int resultItem = 0, resultCount = 0; // Result: the item used and how many
        int exitT = 0;                     // Exit: frames since Yes
        int statusView = 0;                // Status details: 0 the board, 1 the equipment, 2 the skills
        int viewTop[3] = {0, 0, 0};        // ... each list's first row
        int notice = 0;                    // a once-only message up over the Camp (MsgUty: 56010 / 56016), 0 none
        std::string message;
        int messageFrames = 0;
        int anim = 0;                      // game frames (20 Hz) since the page came up: the windows' moves
        // The scrolling list's offset (MuScrList, here positive, in menu units): 48 x the focus row once
        // settled, stepping 8 a frame toward it; scrollKey names the list it belongs to (-1 none yet)
        ScrList scroll;                    // (its key: the list it belongs to - campScrollKey)
        int mark = 0;                      // the message board's mark (one a frame)
        int leaving = 0;                   // Back on the main page: frames of the windows going, then the Camp closes
        // Back from a page to the main page (CampMainPrc's last states, then CampMain 9): frames since the page's
        // windows began going, 0 none - the main page's come back once they have gone (campPageOutFrames)
        int pageOut = 0;
        bool facesStay = false; // Back from Equip's / Status's member choice: the face boards stay (CampMain 9 leaves them)
        // The Items page's states (CampMainPrc 0): the one left takes its windows off, the next puts its own on a
        // frame or two later (campPhaseEase); phaseT counts frames since the change (100: settled)
        Page shownPage = Main;
        Phase shownPhase = List, prevPhase = List;
        int phaseT = 100;
        bool barIn = true;                 // the main page's Back bar (window 4) coming on with it: at the Camp's
                                           // opening and back from Items (the other pages leave it up)
        // A state's change on the Equip, Status and Genes pages, and an Items category's (their ComUty_WinDispOn /
        // Off at the original's frames - campSlide): the windows of the view left (`view`, a copy of what they
        // showed) going, the new view's coming; t counts frames since the change (100: settled), input waits
        // until t reaches `wait` (the original's states that only count frames or wait on a window's move)
        enum Role { RTitle, RSection, RBoard, RGene, RList, RPlates, RFaces, RBar, kRoles };
        struct Move { int at = -1; float dx = 0; bool cut = false; }; // at: its frame (-1 none); cut: gone at once
        struct View {
            Page page = Main;
            Phase phase = List;
            int member = 0, slot = 0, statusView = 0, category = 0, plate = 0, listCursor = 0;
            std::vector<int> list;
            ScrList scroll;
            float swipe = 0;
        };
        struct Slide {
            int t = 100, wait = 0;
            bool was = false;              // the view left drawn (else only the new view's windows come)
            View view;
            std::array<Move, kRoles> out, in;
        } slide;
        // The list (or the Status board) following a finger sideways: MuScrList's d1fa4 (back to 0 by 10 a frame
        // once let go), ComUty_GetSwipeX's offset (d304c)
        float swipe = 0;
        int lastSlot = 0;                  // Equip: the slot last chosen (d2fac) - the other member's list opens on it
        int toOptions = 0;                 // Options chosen: frames since (CampMain 6 takes every window off, 7 opens it)
        bool optionsUp = false;            // ... Options over the Camp: on its return CampMain 9 puts the windows on
        bool headIn = false;               // "Camp" (window 0) fading in with them (back from Options)
        bool mainGone = false;             // the main page's windows already off (the first Items tap's 56016 took them)
        std::array<cr::Texture, 22> plateArt; // gene_m*c.mct, loaded when a board first shows them
        std::array<cr::Texture, 8> statusArt; // the records' Status portraits (j001_L01.. : 0xca490)
    } camp;
    float campClock = 0;
    struct CampPointer {
        bool down = false, dragging = false, bar = false;
        bool sideways = false, upright = false; // a list's drag taken as a swipe (MuScrList d1f9d) or a scroll (d1f9e)
        float startX = 0, startY = 0, lastY = 0;
        float px = 0, py = 0;
        float curPx = -1e9f, curPy = -1e9f; // where it is now (the frame's pixels): the control held lights
        Camp::Page page = Camp::Main;
        Camp::Phase phase = Camp::List;
    } campPointer;
    float saveClock = 0;
    // The title's Progress Tracker offer (__menuu_TitlePrc 0xf..0x18, TitlePut windows 4..7)
    int resumePrompt = 0;                  // 1: "You have save data from your last session" (Yes / No, 0x14); 2: its windows going (0x15..)
    int resumeNotice = 0;                  // 1: "About Progress Tracker" (56036, MsgUty_WinOpen(0x24)) being read (0x10..0x12)
    float resumeWin = 0;                   // windows 4..7 (ComUty_WinDispOn / Off): 0 out .. 1 in
    int resumeMark = 0;                    // the board's tap mark (ComUty_PictAnim: 1 tick a frame, out and back)
    bool resumeYes = false;                // DAT_000d338c: Yes chosen (the music off and the black, then the load)
    bool interruptShown = false;           // DAT_000d3370 (MuTitle_GetInInterruptFlg): the message shown this launch
    // Prompts seen outside a save ("Option", OptionSet's flag 0x43): 2.2.0 sets it in the flags in
    // memory, which only a later save keeps - with no save written after it, it came back each launch.
    // Kept in settings.ini (seen_flags=) too and read as the saves' (allPairsFlags, titleFlags)
    std::vector<int> seenFlags;
    int resumeCursor = 0;
    cr::SaveData resumeData;
    vitaimport::Session saveImport;
    std::string saveDirOverride;           // tests: where save.dat / resume.dat go
    bool trackerArmed = false;             // G+0x34e1d: the Progress Tracker saves from the second scene's end on
    struct Trophies { // game/trophies.hpp: the Vita's 16 (with the Vita copy as the game), kept in settings.ini
        cr::trophies::Flags flags;     // G+0x34e38..: unlocked (0..15) and the shop's purchase (0x2f)
        std::vector<int> queue;        // unlocked, notification not shown yet
        cr::trophies::Notice notice;
        std::array<cr::trophies::Info, cr::trophies::kCount> info; // TROPHY.TRP's names and pictures
        std::array<cr::Texture, cr::trophies::kCount> icons;
        bool packTried = false, packRead = false;
        bool force = false;            // (self-test, captures) on without the Vita copy as the game
        bool live = true;              // unlocked at all (off in the self-test's other checks and in captures)
        bool hold = false;             // (captures) the notification held where it is
        std::vector<int> earnedLog;    // (self-test) every trophy unlocked this run, in order
    } trophy;
    // A controller, as the Vita's buttons (its manual, 56000 / 56025): the D-pad / left stick move
    // and pick, ○ confirms, × cancels (the Japanese release's; padConfirmEast false swaps them), △
    // opens / closes the menu, □ skips text, L / R turn pages; in puzzle rooms START restarts,
    // SELECT shows the help, and □ (no text to skip) uses the ability, which the Vita leaves to touch
    SDL_Gamepad* pad = nullptr;
    // The other controllers connected, open too: SDL sends a controller's buttons and sticks only once it's open,
    // and one pad can come as two (CRO-U #4: a Flydigi Vader 4 Pro listed twice as "Xbox 360 Controller", its
    // input on the second while the first was taken). The one pressed or moved last becomes `pad` (takePad)
    std::vector<SDL_Gamepad*> morePads;
    // The self-test's own controllers (its virtual pads, by joystick id): while it runs, no other is opened or taken -
    // another program's virtual "Xbox 360 Controller" (a session driving an emulator, say) can't take a case over.
    // Empty: every pad
    std::vector<SDL_JoystickID> padAllow;
    bool padConfirmEast = true;
    // CR1:U's own (Options, Game: Field Speed, Battle Speed): the field - while the player walks it,
    // nothing over it - and the battles run this many times as fast (1, or 2 .. 5)
    int fieldSpeed = 1, battleSpeed = 1;
    int padHeld = -1;                      // the direction held for the menus' repeat (0 up 1 down 2 left 3 right)
    float padHeldFor = 0;
    int padCountDir = 0;                   // a count's L / R (or left / right) held: -1 / +1 (_ComUty_NumCountProc)
    float padCountFor = 0;
    // A touch held on a menu (_pad_chk_updw_box, 2.2.0 0x1cdd4): the screen it went down on and where it is
    // now (the frame's pixels). The control under it is lit while held (its held flag); its action runs as
    // it lifts there (trg) - sliding off cancels
    struct Press { bool down = false; int screen = 0; float px = 0, py = 0; } press;
    // touchesMoved (2.2.0 594-608) writes the finger's way to G+0x94 / 0x98, FUN_0001d044 clears it at _gameapp_prc's end
    // (1870): while it is set, _pad_chk_updw_box finds no touch lifting or held (14444-14449) - a menu's control doesn't
    // light, nor run on a lift, in a game frame in which the finger moved (the battle's _pad_chk_trg_up_box0 / box0 and
    // the lists' drags have no such test). Set by a held touch's move, cleared each game frame and by a new touch.
    // Not by a resting finger's tremble (#18): a phone's touch screen reports the finger's contact shifting by a few
    // pixels at 120 - 240 Hz (an iPhone's UIKit, in points, hardly does), so nearly every tap had a move in its last
    // game frame (50 ms) and its lift ran nothing - a tap had to be held still or tried again. A touch moves only once it
    // has gone past kTouchSlop from where it went down (as Android's own tap slop); from then on any move counts
    bool fingerMoved = false;
    bool touchSlid = false;                // (past the slop: a slide, every move counting from then on)
    float touchDownPx = 0, touchDownPy = 0; // (where it went down: the frame's pixels)
    static constexpr float kTouchSlop = 12; // (logical units - 6 of the game's 480 x 320 points; an S23 Ultra's ~6 dp)
    float fingerClock = 0;
    int countHeldSide = 0, countHeldFrames = 0; // a count's < or > held by a touch (_ComUty_NumCountProc's +0x14)
    float countClock = 0;
    crinput::HeldOver padHeldOver;         // (dead after a cancel or a session's end, until let go)
    int itemWindowItem = 0;
    bool tapPending = false;               // action key while a script waits for a tap
    bool tapArmed = false;                 // a touch down for the script's tap: tapPending as it lifts (_pad_chk_trg_up)
    float fadeGrey = 0, fadeFrom = 0, fadeTo = 0; // Screen
    // Screen's op 58 (_SetFade_back: G+0x3a0a0, the shape 0 - the whole screen): over the 3D, under
    // every 2D (the back mask's draw order -100); Wait 0xFFFC waits for it
    struct BackFade { float grey = 0, from = 0, to = 0; int frames = 0, t = 0; } backFade;
    // Anim / Anim2 on npc 0 (the leader's model, gac + 0x83c) while a scene holds the field
    struct PlayerAnim { bool on = false; int action = 0; bool once = false; int loopFrom = 0, loopTo = 0; } playerAnim;
    // The menus' mask (MuCom_MenuSetMask / ClrMask: SetFade_back(black, 0 <-> 0xa0, 400 ms) with
    // G+0x39c60 its shape - 0 the screen, 1 its left past a slant, 2 its right, 3 fading downward)
    struct MenuMask {
        int type = 0, want = -1;           // the shape; the menu asking for it (-1 none)
        int from = 0, to = 0, t = 0, ms = 1; // the fade: from + (to - from) x t / ms, t + 50 a frame
        float clock = 0;
    } menuMask;
    int fadeFrames = 0, fadeT = 0;
    // fldread_prc's states before FieldScene's SetMask2(1) (37590-37875, 14920-14954): frames the reveal waits in the
    // black after a load - a script's Warp (flags 0x22) 7, a battle's return (| 0xd) 9 - and the field's music, due
    // at fldread -1 (bgmDueIn frames on)
    int revealHold = 0;
    uint32_t bgmDue = 0;
    int bgmDueIn = 0;
    cr::SystemText systemText;             // sys.evt: messages >= 51000
    std::vector<std::vector<std::string>> dialogue; // pages of the messages the last event showed
    size_t dialoguePage = 0;
    std::vector<cr::MessageInfo> dialogueInfo; // per page: the speaker's name plate and side
    // PrcMsg's typing: the page's characters out so far (one a frame), a 0x1a pause's or the page
    // turn's frames left, the next pause; dialogueInstant: the typing flag (G+0x337df) down - a tap
    // or the skip corner brought the rest out at once (still held by pauses and line breaks)
    int dialogueTyped = 0, dialogueHold = 0, dialoguePause = 0;
    bool dialogueInstant = false;
    bool typeOn = true;                    // false: pages appear whole (tests, captures)
    int textLimit = 1 << 30;               // drawMessageLines: how many characters it draws
    std::vector<std::string> lastPage;     // the page just read: stays up while a choice asks about it
    bool heldPage = false;                 // ... or because it ended itself (0x14): up until Close (PrcMsg)
    cr::MessageInfo lastPageInfo;
    int choiceFlag = -1;                   // Util 3: the flag a yes/no choice answers (-1 = none open)
    int choiceOut = 0;                     // frames since it was answered while the plates go (WinDispOff), 0 = none
    std::vector<std::string> unsupported;  // battles / menus scripts asked for (--explore reports them)
    cr::BattleData battleData;             // sys.evt: monsters, enemy groups, battle animations and cameras
    cr::BattleActionTable battleActions;   // sys.evt: the actions (attacks, genes, items)
    cr::EncounterCounter encounters;       // this map's random encounters (fldencount_*)
    bool noEncounters = false;             // --no-encounters (the original's unencountflg)
    // _get_random's stream (CRView::setup seeds it with the clock: CFAbsoluteTime's seconds)
    cr::GameRandom rng{uint32_t(std::time(nullptr) - 978307200)};
    struct Battle {                        // btl_main: the stage, the pair and up to three enemies
        bool active = false;
        cr::BattleStart start;
        int flags = 0;                     // Battle's u8 (G+0x354c6)
        int formation = 0;
        LoadedModel stage;
        int bossModel = -1, bossWait = 0;  // the boss's end (btl_main 0x3de / 0x3e3..0x3e6): G+0x202, G+0xa40
        struct Actor {
            std::string model;             // battle model package (cache key)
            int modelId = 0;               // kBattleModelFile index, for its action slots
            bool enemy = false;
            int monster = 0, level = 1;
            uint32_t hp = 0, hpMax = 0;
            std::string name;
            cr::Vec3 pos;
            float yaw = 0;                 // +0x554: the yaw shown (radians)
            // _mdl_put (0x14a70) with FUN_00013734: the shown yaw turns toward the wanted one (+0x540) by
            // turnStep degrees a frame (+0x558: 15, set again once it's there); btlmove_prc turns it home
            // over a setpos_angy move (turnHome: at the move's start)
            float wantYaw = 0, turnStep = 15;
            bool turnHome = false;
            float approachYaw = 0;         // the attack's heading out, turned to on the way back
            bool approached = false;
            int slot = 0, action = -1;     // action slot (BattleAnim) and the package's action index
            float time = 0;
            float scale = 1;               // the model's size (the pair's 1: btl_main's 0.5 at +0x540 is its yaw, half a turn)
            int fighter = -1;              // BattleRules::f index: 0, 1 the pair, 2..4 the enemies
            int then = -1;                 // the slot after this one ends (-1 loop, -2 hold the last frame)
            cr::MotionBlend blend;         // mdl_set_act_motion_nextanm's 2-frame cross-fade into a new slot
            cr::Vec3 home, from, to;       // its place; a move (btlmove_setpos) from -> to
            float homeYaw = 0;
            int moveFrom = 0, moveTo = 0;  // the move's frames of the current slot
            int loopFrom = -1, loopTo = -1; // mdl_set_act_motion_loop's frames (-1: the slot's own)
            bool castRest = false;         // a cast's loop let go (btlact_gene / item 2000): to its end, then the
                                           // idle - the turn's 40 frames don't wait for it
            bool fading = false;           // a fallen monster
            float alpha = 1;
            bool hidden = false;           // the model's +0x55c cleared (a boss's end): not drawn
        };
        std::vector<Actor> actors;
        // Between the battle's frames (as App::Between for the field): each step's actors and
        // camera at its start and end, and how far into the next step the clock is
        struct Between {
            bool valid = false;
            float alpha = 1;
            std::vector<Actor> actors[2];
            cr::Vec3 eye[2], target[2];
            float roll[2] = {};
            int cam[2] = {-1, -1};
        } between;
        std::map<std::string, LoadedModel> models;
        int frames = 0;
        float clock = 0;
        bool requested = false;            // a script's Battle, started once its step ends
        bool eventBattle = false;          // G+0xa4e: a running script started it - it waits, and goes
                                           // on in the battle's talks and after it
        struct BreakFx {                   // btlbreak_effect_*: "BREAK!! The battle situation changed"
            bool on = false;
            int state = 0, t = 0, limit = 90; // +0x98 (0 in, 10 hold, 0x3e6 out), +4, +8
            int pos = -480, alpha = 0, slide = 0; // +0x34 the labels along the stripes, +0x38, +0x3c
        } breakFx;
        cr::BattleStart request;
        int requestFlags = 0;
        // The rules (game/battle_rules.hpp) and the scene around them (btl_main's states)
        cr::BattleRules rules;
        enum Phase { Intro, Command, Acting, WinTalk, BossDown, Won, Results, Lost, Fled, RoundEnd } phase = Intro;
        int phaseFrames = 0;
        bool wonTap = false; // a tap in the victory's hold (state 1099: 140 frames or pad_chk_trg_up)
        bool lostTap = false;    // a tap on the defeat (0x513: at once, or after 40 frames of an event battle's game over picture)
        bool waitLine = false;   // WinTalk held by _btlvoice_special_busy: a story fight's battle line playing on
        bool lostButton = false; // a button (or key) on it: the Vita's 0x513 ends at once
        cr::Texture gameOver;    // btl_main 0x4b0: gameover.mct, drawn fading in over 20 frames for a lost event battle
        bool ending = false;     // btl_main 9000 -> 0x238b: the mask to black over 10 frames (SetMask(0): 500 ms), the music out, 12 frames, then the way out
        int endFrames = 0, pendingExit = 0;
        int idleSince = -1;      // the action's frame its actors came to rest (btlact_attack 1999: ten frames more, then the next)
        enum Menu { Top, Commands, Targets, Items, EscapeAsk, Genes } menu = Top;
        int cursor = 0;
        // The Vita's pad cursors (__menub_mainPrc): the first page's kept for the battle (DAT_81120298,
        // cleared by __menub_mainSet alone), the commands' one a member, cleared as the first page
        // comes in (state 1: DAT_8112029c / DAT_811202a0)
        int topCursor = 0, cmdCursor[2] = {0, 0};
        int member = 0;                    // solo: the member choosing
        cr::BattleCommand cmds[2];
        int pendingItem = 0;               // an item chosen, its target next
        int pendingGene = 0;               // a gene ability chosen, its target next
        int targetAction = 0;
        std::vector<int> picks;            // Targets: fighters; Items: item numbers; Genes: abilities
        // Targets: _btlord_make_select's table (+0x948, 12 apart): each fighter's camera (+0x94a) and group
        // (+0x94c) - the cursor (+0x984) steps from group to group, and every plate of its group is lit
        std::vector<int> pickCam, pickGroup;
        int pick = 0;                      // the cursor; the lists' focus row (the one on MuScrList's line)
        ScrList listScroll;                // the lists' rows (MuScrList_Proc: scrlist::)
        // FUN_00055ce4 / FUN_00055d30 (2.2.0 DAT_000c7824 genes, DAT_000c7820 items): the entry last chosen
        // from each list, its focus row when the list opens again; _MuScrList_BattleClrItem clears both as a
        // target is confirmed (-1 none)
        int lastGene = -1, lastItem = -1;
        int confirm = 0;                   // EscapeAsk: 0 Yes
        // A touch on the battle's pages (its start, in battleClick's units): the lists' drags (MuScrList_Proc),
        // the targets page's mode (+0x986, FUN_0001bff4: 1 down on the plates' column, 2 elsewhere - a swipe
        // steps a group, a drag pans the 3D: FUN_00017668's +0xf0, kept in `pan`)
        struct Touch {
            bool down = false, dragged = false;
            int mode = 0, page = -1;
            float sx = 0, sy = 0, cx = 0;
        } touch;
        float pan = 0;                     // +0xf0 less the screen's centre, in tex2d units (-48..48)
        int guardDue = 0;                  // Defend's guard loop due as the page has slid out (0x66 case 4): a mask of members
        bool optionsDue = false;           // Options chosen: the page slides out first (state 3), then SetOptionMenu
        bool optionsOut = false;           // __menub_mainPrc 2's karaok flag (+0x30) while Options is up: the badge and rows out
        // The pages as drawn (__menub_mainPrc's slides, +0x38): each page comes in from the right (320 -> 0,
        // 80 a frame; 480, 120 in the Android layout: battleSlideDistance) and goes out again before the next
        // comes in; it takes taps only once in. The page the logic is on is `page`; the view follows it
        struct MenuView {
            int page = -1;                 // the page shown (-1 none)
            Menu menu = Top;
            int cursor = 0, member = 0, pick = 0, confirm = 0, targetAction = 0;
            ScrList listScroll;
            bool pair = false;
            std::vector<int> picks, pickGroup;
        } view;
        int page = 0;                      // bumped at each page change
        int viewState = 0;                 // 0 out, 1 coming in, 2 in, 3 going out, 4 held out
        int slide = 320;                   // the view's offset to the right
        int slideHold = 0;                 // frames held out before the next page (Defend's 20: state 199)
        int menuGone = 100;                // frames since the view went out with no page to show (0x270e, then 500 / 600)
        bool roundWait = false;            // the round's first action waits for the menu to go
        bool turnOn = false;               // an action is playing
        cr::BattleTurn turn;
        int turnFrame = 0, hitFrame = 0;
        int strikes[2] = {-1, -1};         // _btlact_attack's que +0xb2 / +0xb4: earlier strikes - spark, sound, flinch, no number
        int bounceAt = -1;                 // a reflected gene's turn: when it comes back (-1 not yet met)
        bool hitsShown = false;
        struct Popup { cr::Vec3 at; int amount = 0, type = 0, timer = 0; bool mp = false, on = false; float y = 0; };
        Popup popups[5];                   // __dmg_set's five slots (+0x988, 0x28 apart; a sixth is dropped), y as last put
        std::string banner;                // the top bar: the action, the target prompt, messages
        int bannerFrames = 0;
        // ... as drawn: a font slot's text shows from the frame after it is set (font_set_utf16; drawfont_btl a
        // frame on)
        std::string bannerShown;
        std::vector<cr::BattleNotice> notices; // G+0xa14: the calcs' messages, one per free banner
        int shownHp[5] = {}, shownMp[5] = {}; // what the HUD shows (changes as the hits land)
        int rollHp[2] = {}, rollMp[2] = {};   // the rows' numbers and bars rolling toward those (+0x60 / +0x68)
        int hudSlide = 0;                     // the left HUD's offset to the left while a talk runs (+0x3c: 120 a frame to 480)
        int gaugeShown = 0;                // the badge's gauge, a step every other frame toward the rules'
        float breakPop = 0;
        uint32_t steps = 0;                // battle steps taken (CRView::prc's +0x3c6a8 count: its parity paces the gauge)
        struct Shadow { int fighter = -1; float alpha = 0; cr::Vec3 at; float rx = 0, rz = 0; }; // _btl_shadow's fans drawn (tests)
        std::vector<Shadow> shadows;
        std::vector<float> shadowTris;     // their triangles this frame (xyz x 3 each)
        uint32_t openSound = 0;            // btl_main 0's opening sound and track (the first battle frame)
        int openTrack = 8;
        int introStep = 300;               // the opening's btl_main state past 200: 300 (the counter), 400, 499 (an ambush's 500);
                                           // the round's end (RoundEnd): 899, 400, 499
        bool roundFirst = false;           // btl_main 500 / 600: the round's first action doesn't wait for the banner
        int handover = 0;                  // frames before the next action's turn (btl_main 700's frame and 799's)
        int tutorialDue = 0;               // the action's tutorial (0xff3..0xff5) for btl_main 700's frame
        int nodeFx = -1;                   // m103's blow: its effect 0x3f (b.effects' index), kept on node 1204
        struct Analyze {                   // btlact_gene 0xc1c..0xc9e: Analyze's lines, each held until a tap
            std::vector<std::string> pages;
            size_t at = 0;
            bool on = false;
            int endAt = -1;                // the turn's frame it ends at (state 2000: 40 frames after the last tap)
        } analyze;
        // the pair flags the action's calculation left (a member's fall ends pair mode, a monster's the enemy
        // pair round), held back until its hit: the original calculates there (_btlcalc_prc at the hit frame,
        // after _btlact_*_init chose the cameras, spots and slots from +0xae8 / +0xaec)
        bool pairHeld = false, pairAfterHit = false, enemyPairAfterHit = false;
        bool breakDue = false;             // a Break lost by the last action: its effect when 799 passes
        std::vector<int> levelled;
        bool settled = false;              // the save has the battle's results
        int exit = 0;                      // 1 back to the field (fled), 2 to the title (lost), 4 won
        struct Result {                    // __menuu_MbResult*: the results' stages (_gstMbResult)
            int stage = 0;                 // 0 counting (3), 1 a level-up's line (5 / 6), 2 an item's (7 / 8), 3 going (10..)
            int count = 0, frames = 0;     // DAT_000e50e0: counting frames left ((most levels + 1) x 60); frames in
            int lineAt = -1;               // the frame the board's line last changed (a tap the next frame on)
            int message = 57007;           // the board's one line: Victory!, then 57008 / 57034, 57010 / 57035
            std::string name;
            int value = 0;
            int character[2] = {-1, -1}, level[2] = {}, levelTo[2] = {}, levels[2] = {}, hp0[2] = {};
            float exp[2] = {}, expTo[2] = {}, expStep[2] = {};
            float shownExp = 0, shownOz = 0, shownPurse = 0;
            int expTotal = 0, ozTotal = 0, purseTo = 0;
            bool tick = true;              // DAT_000d2aea: the count's SE 0x13 every third frame
            std::vector<std::pair<int, int>> ups, items; // (member, levels), (item, how many)
            size_t upNext = 0, itemNext = 0;
            int prc = 3, prcAt = -1;       // MbResultPrc's state from 3 (a tap's from the frame after it: prcAt), 13 done
            int offAt = -1;                // the frame (frames) state 10 took the five windows off
        } result;
        cr::Mat4 vp;                       // the last frame's camera (the damage numbers)
        int cam = -1, camActor = 0, camFrame = 0; // btlcamera_set: the camera (+0xa8e), its actor (+0xa8c), its count (+0xa88)
        int camDur = 0, camHold = 25;      // +0xa8a its frames; +0xae0 as its 10000..10002 read it
        bool camLive = false;              // +0xa80 set: btlcamera_prc still runs it
        bool camHeld = false;              // +0xa90: set held (no easing)
        int camSets = 0;                   // btlcamera_set calls (tests)
        float camEase = 1;                 // +0xfc / +0x100: the shown camera's divisor (5 eased)
        bool camSnapped = false;           // _Clr_evcv this frame: the shown camera cut to the wanted
        float camRoll = 0;                 // +0xf8: degrees about the view (btl_prc's gluLookAt under flag 0x100)
        int attackVariant = -1;            // que +0xc: _btlact_attack_init's random(3) (the camera's variant)
        int attackCam2At = -1;             // que +0x10: the approach's move end (a variant-2 member blow's second camera)
        // _btlact_attack's counts (que +4 / +8): state 1000's end - the blow's max frame, then 0x406 the way back
        // (attackBackAt) - and 1999's ten done (attackEndAt: the next action's hand-over); the joint attack's que +0x14;
        // slot 10's shot (0x6a4 / 0x708): its frame, its frames to the target, its effect's id and handle
        int attackBackAt = -1, attackEndAt = -1;
        bool attackJoint = false;
        int shotAt = -1, shotFrames = 0, shotId = 0, shotFx = 0;
        cr::Vec3 camEye{488, 12, 555}, camTarget{500, 4, 498}, camWantEye{488, 12, 555}, camWantTarget{500, 4, 498};
        std::vector<Effect> effects;       // eff3d: playing effects (32 at most)
        // The voiced releases' battle lines (2.2.0's _btlvoice_*): each fighter's next variant of
        // three (+0xd3), who of a pair speaks this round (+0xd2), the command lines said (+0xafc)
        int voiceVariant[5] = {};
        bool voiceSpeaks[5] = {};
        bool commandSaid[2] = {};
        int voiceRound = -1;
        int voiceStanding[2] = {};         // FUN_00026e5c's count per side (party, monsters) as an action's blows land
        uint32_t voiceRng = 1;
        struct Quake {                     // Quake (StartQuake / EndQuake): the 3D jolts a few pixels
            int mode = 0;                  // 0 still, 1 to its end, 2 held until EndQuake
            float amp = 0, now = 0, from = 0, to = 0; // pixels; percent of them now, from, to
            int frame = 0, frames = 1;
            float off[2] = {};             // this frame's offset (1024 x 768 pixels)
            uint32_t rng = 1;              // its own (the rules' random numbers stay untouched)
        } quake;
        struct Flash {                     // SetFade_back: a colour over the 3D, under the HUD
            bool on = false;
            float from = 0, to = 0, alpha = 0; // 0..255
            int at = 0, total = 1;         // 50 a frame
        } flash;
        int stageAction = 0;               // a boss's staged action playing (btlact_430..436), 0 none
        int stageCams = 0;                 // its cameras so far (+0x2c)
        int stageWait = 0;                 // its frames after the hit
    } battle;
    Battle::Quake fieldQuake;              // the field's (FieldCamera::setOffset: the view moves by it)
    std::vector<uint8_t> effBin;           // eff.bin: 100 effect packages (read when an effect is first needed)
    std::map<int, LoadedModel> effectModels; // eff.bin entries loaded (freed as a battle ends)
    std::vector<Effect> fieldEffects;      // eff3d_set_fld & co. on the field (32 at most)
    int effectHandles = 0;
    std::vector<std::array<int, 3>> frameEffects; // FrmPlayEff's: key (effect + 1) x (actor + 1), effect, handle
    std::array<int, 100> fieldEffectCount{};   // started on the field, by id (tests)
    int frameEffectCalls = 0, scriptEffectCalls = 0, scriptQuakes = 0;
    int texDispCalls = 0, tutoCalls = 0, tutoPage = -1, exclamationCalls = 0; // (tests)
    bool paramUp[2] = {};                  // Uty_Btl_ParamUp02 / 01 waiting for the next battle
    bool logoSeen = false;                 // G+0x1f85e6: the logos played (Uty_ChkLogo_flg)
    bool padArt = false;                   // Uty_DrawController: the pad's picture (flag 0)
    std::map<std::string, int> matAnimDraws;   // NPC models drawn with animated materials (tests)
    int battlesFought = 0;                 // this session (tests, status line)
    std::vector<int16_t> battleVoiceTable; // voiced data's sys.evt section +0x40: [speaker x 1000 + situation - 1] = clip
    cr::Hud battleHud;
    int choiceCursor = 0;                  // 0 = Yes, 1 = No
    int choiceAnim = 0;                    // its window's slide in (frames, 4 to settle)
    bool worldChoiceOpen = false;          // Util 1: pick a gate (_menuu_WldChoice*)
    int worldCursor = 0;
    cr::Hud choiceHud;
    cr::Hud nameHud;
    cr::Hud pageHud;                     // the dialogue's [E] n/m
    float captureAt[2] = {NAN, NAN};       // --capture ... --at x z
    bool showProps = true;                 // --no-props: skip the field's occluder geometry
    int captureMessage = 0;                // --capture ... --message <id>: show that message
    bool captureOptions = false;           // --capture ... --volume-menu
    bool newGame = false;                  // --new-game: start where a new game does
    int captureFrames = 0;                 // --capture ... --frames n: play n frames of scripts first
    int captureSettle = 0;                 // --settle n: draw the same moment n times first (temporal AA)
    bool captureSettleMoving = false;      // --settle-moving n: n frames a game frame apart instead
    int captureSettleFps = 0;              // --settle-fps n: those frames 1/n s apart (60: as drawn between steps)
    int captureEvent = -1;                 // --event n: start the area's script n in the room first
    int captureArea = -1;                  // --area n: the event file for the map (routes share maps)
    std::vector<int> captureFlags;         // --set-flags a,b,...: story flags set before the map loads
    bool captureWinBattles = false;        // --win-battles: a battle the scripts start is won at once
    bool testNoTutorials = false;          // self-test: battles don't stop for their tutorials (EvrStart 2)
    int captureTalk = -1;                  // --talk-portrait n: (new game) the n-th hall conversation showing a portrait
    int lastMessageId = -1;                // the last message a script showed (CR_CAPTURE_UNTIL_MSG)
    int captureMenu = 0;                   // --camp (1), --save-screen (2: save, 3: the title's load / new, 7: cleared), --char-select (4), --scenarios (5), --manual (6), --world-select (8), --last-battle (9)
    std::string captureCampView;           // --camp-view items|use|equip|slots|wear|status
    std::string captureFieldMenu;          // --field-menu closed|open|known|off|map[step]
    std::string captureTouchPad;           // --touch-pad dx,dy[,chest]: the pad held that far from the screen's middle
    int captureSceneFx[3] = {-1, 0, 0};    // --scene-fx set effect [frames]
    std::string captureBattleView;         // --battle-view top|commands|targets|items|escape|hit|results
    std::string captureShop;               // --shop main|category|member|buy|items|sell|count|equip|talk
    int captureTitlePair = 0;              // --title-new p: the title's Start, Character Select pair p, New
    int captureBattle[2] = {-1, -1};       // --capture ... --battle group stage
    bool showNpcs = true;                  // N (map mode): NPCs, treasure boxes, field objects
    struct NpcDraw {
        std::string model;
        cr::Mat4 world;
        int id = 0;
        int index = -1;      // its place in npcs (puzzle rooms repeat ids: every wall is NPC 129)
        int action = 0;      // fitting-action index; 0 = idle (loops), others play once and hold
        float time = 0;
        bool once = false;
        int loopFrom = 0, loopTo = 0; // Anim: loop frames a..b after the first play (0, 0 = whole)
        float alpha = 1, alphaFrom = 1, alphaTo = 1; // NpcFade / mdl_fadein / mdl_fadeout
        int fadeFrames = 0, fadeLeft = 0;
        bool faded = false;  // mdl_set_alpha has run on it: its colour array off for good (fadedMaterial)
        cr::MotionBlend blend; // the 2-frame cross-fade into a new action
        // mdl_set_alpha over frames on a hidden model (+0x55c 0 -> 1, 2.2.0 9683-9685): mdl_put draws it
        // and steps the fade though the NPC is killed, until a Kill or a fade ending at 0 clears it
        bool lit = false;
    };
    std::vector<NpcDraw> npcDraws;         // this map's visible NPCs
    // The models of the map's hidden NPCs (Kill, npc_setup's story actors, a hidden NpcMdlRead: +0x55c = 0):
    // mdl_put leaves them out - not drawn, their action, time and fade not stepped (_mdl_put 10150-10152) - but
    // Anim / Anim2 / NpcFade / UnloadAct act on them all the same, and a Born (__EvtBorn 17816-17868: the
    // hidden bit and the colour alone) shows them as they were left
    std::vector<NpcDraw> npcHeld;
    // A puzzle room (PuzzleManager, game/puzzle.hpp): its objects - the room's NPCs that have
    // NPC table +20 bits - on a grid of 3 layers (0 the floor's switches, 1 blocks and gems, 2
    // the warp crystals), the touch ability's state and the ESP count
    struct Puzzle {
        int stage = -1;                    // -1: not in a puzzle room
        int esp = -1;                      // uses left (-1 no limit)
        int pyroCool = 0;                  // pyrokinesis (FUN_0006e558, +0x1c): frames left before another tap counts (20 after one)
        struct Obj {
            int npc = -1;                  // index in npcs
            int type = 0, layer = 1, row = 0, col = 0;
            bool shown = true;
            int state = 1;                 // 1 idle, 2 gone (moving), 3 back; 0 out of play
            int pending = 0;               // 8: a teleport asked for
            int toRow = 0, toCol = 0, outFrames = 4, inFrames = 4, waitOut = 6, waitIn = 6;
            bool onSwitch = false;         // standing on a weigh switch (+0x30)
            bool on = false;               // a weigh switch pressed
            // NormalBlockPK: 0 idle, 1 rising, 2 held (bobbing), 3 sliding, 4 falling, 5 falling onto a switch
            int pk = 0, pkMsg = 0, pkTimer = 0, bob = 0;
            bool ghost = false;            // RedBlock / BlueBlock put away: drawn at 0x60 alpha, not solid
            int fadeOut = 0;               // killed, still drawn while mdl_set_alpha takes it out (a crystal: 4 frames)
            bool hit = false;              // message 9 (Toughness) / 12 (a candle block's switch) waiting
            // CandleSwitch: 0 out, 1 catching (a neighbour's), 2 lighting, 3 lit, 4 going out
            // (a neighbour's), 5 cooling; csMsg 10 a tap, 11 a neighbour's; the beam from csFrom
            int cs = 0, csMsg = 0, csTimer = 0, csFrom = -1, beamT = 0;
            int flame = 0;                 // its flame's effect (0xc, looped)
            float vx = 0, vy = 0, vz = 0, baseY = 0;
        };
        std::vector<Obj> objs;
        std::vector<int> grid;             // [layer][row][col] -> objs index, -1 empty
        int tpState = 0, tpTimer = 0, tpTarget = -1; // Teleport: 1 vanishing, 2 appearing
        int pkState = 0, pkTarget = -1;    // Psychokinesis: 1 a block held, 2 waiting for it to land
        bool pkPointerCancelled = false; // keep a held block, but require a fresh drag after interruption
        bool pkMoved = false;
        int pkEffect = 0;                  // effect 5 on the leader while a block is held
        float pkFromX = 0, pkFromY = 0;    // where the mouse took hold (screen pixels); -1e9 = by key
        bool busy = false;                 // +0x26: an ability under way
        int scene = 4, sceneTimer = 0;     // PuzzleScene: 4 playing, 2 fading out to reset, 3 fading in
        bool asked[2] = {};                // the two buttons' scripts (EvrStart 6 / 7) running
        int punished = 0;                  // SetPunishmentDispOn: the mark's frames (11), its blink phase (0..2)
        int punishPhase = 0;
        float punishX = 0, punishY = 0;    // its top-left (tex2d), 32 up-left of the touch
        int pop = 0;                       // menuf's +0x44: the count swells for 4 frames when it changes
        int shownEsp = -1000;              // +0x48: the count last shown
        bool hadEsp = false;               // +0x40: it has been above 0 (then the retry button blinks at 0)
        int blink = 0;                     // +0x3c: that blink, 0..10 (shown below 5)
        bool help = true;                  // +0x38 (MfMain_SetPzlHelpState): the pad's two buttons
        float tapX = -1, tapY = -1;        // the touch that asked (tex2d), < 0 from the keyboard
        int clock = 0;                     // frames the room has run (the flames' flicker)
        // _ArrowOn / _ArrowOff (menuf_mainPut draws them): 0 left, 1 up, 2 right, 3 down around a
        // lifted block - on (1) / off (-1), the fade's frames left and kind (2 the slide's, 1 a
        // let-go's), the colour's alpha byte, the screen point (tex2d)
        struct Arrow { int on = -1, timer = 0, mode = 0, alpha = 0xff; float x = 0, y = 0; } arrows[4];
        // CheckTap (teleport / toughness / pyrokinesis): 1 a touch held, 2 a tap (released within
        // 5 frames), 3 held too long; the touch's start (tex2d)
        struct Tap { int state = 0, frames = 0; float x = 0, y = 0; bool released = false; } tap;
        bool pkHeld = false;               // PsychokinesisDetector: the touch that took hold still down
        float pkAtX = 0, pkAtY = 0;        // ... where it is now (tex2d)
        cr::Vec3 leaderWas;                // FieldPCCtrl + 0x28: the leader moved since the last frame
        bool leaderMoved = false;
        int padHold = 0;                   // gac + 0x3cde4 (2.2.0): 3 frames after the touch pad was held (taps refused)
        // ScrollCamera: a second finger within 6 frames of the first scrolls the view to it (state
        // 1, the ability paused) until the next single touch lets it go; phase / count its checkTouch
        struct Scroll { int state = 0, phase = 0, count = 0; float x = 0, y = 0; } scroll;
    } puzzle;
    int padLock = 0;                       // gac + 0x3cde6 (2.2.0): the puzzle pad's buttons and Camp / Save refused while > 0
                                           // (Util 2038 sets it from var 9: FUN_00026d1c)
    struct Fingers {
        int held = 0, fresh = 0; float x = 0, y = 0; // SDL touch (and the mouse's left button): down now, new since the last frame (the last one's frame pixels)
        bool doubleTap = false;                      // a touch with tapCount 2 came down since the last frame (touchesBegan's gac+0 = 2)
        bool mouseHeld = false;                      // the mouse's left button counted in `held`
    } fingers;
    float puzzleStartHeading = 0;          // ... and its heading (FieldPCCtrl::reset)
    float playerAlpha = 1, playerAlphaFrom = 1, playerAlphaTo = 1; // mdl_set_alpha on the leader
    int playerFadeFrames = 0, playerFadeLeft = 0;
    bool playerFaded = false;              // mdl_set_alpha has run on the leader's model (until it is read again)
    cr::Vec3 puzzleStart;                  // where the leader came into the puzzle room (FieldPCCtrl::reset)
    struct CrystalCam { int npc = -1; int phase = 0; } crystalCam; // Uty_WarpCrystalCamera: 0 to the crystal, 1 back
    bool puzzleStartPending = false;
    // G+0x358e0: the last play request __bgmgo took on the field (G+0x2c0 bit 6), the flags with it;
    // __EvtBattle zeroes it. Uty_GetBgmNo reads it and the field plays it again after a battle
    uint32_t bgmNo = 0;
    struct NowLoading { bool on = false; int frame = 0, cell = -1; } nowLoading; // NowLoadProc's spinner (cell: drawn this frame)
    struct VitaLogo {                      // the Vita's boot opcodes 0x47..0x4a: a full-screen logo
        cr::Texture tex[2];                // by slot (0x47's slot + 16 in the original's Tex2d)
        int slot = -1, phase = 0, frame = 0, in = 0, hold = 0, out = 0;
        bool skip = false;                 // a tap / confirm in the hold: on to the fade-out
        bool warning[2] = {false, false};  // (the slot's picture the warning: the whole of its sheet)
        bool fromVita[2] = {false, false}; // (the slot's picture the Vita's own: framed 960 x 640, not the iPad's 1024 x 768)
    } vitaLogo;
    struct TexDisp {                       // Uty_TexDisp (2016): a Tex2d slot's picture faded in, held, out
        bool on = false;
        int g[11] = {};                    // slot, x, y, u, v, w, h, fade-in, hold, fade-out, ?
        int state = 0, counter = 0, alpha = 0;
    } texDisp;
    struct TutoTex {                       // Uty_TutoTexDisp (2033) / MsgUty_TexDisp*: a tutorial's frames
        bool on = false;
        int state = 0, timer = 20, frame = 0, page = -1, pages = 0;
        int row[4] = {}, frames[4] = {};
        float x = 0, y = 0;                // tex2d, the picture's top-left (x2: the HD frame)
        cr::Texture tex;
    } tutoTex;
    struct ManualMsg {                     // the manual's page (OptionPrc 0x12..0x16: MsgUty_WinOpen / SetMsg)
        int state = 0;                     // 0 the list, 1 its windows going (0x12), 2 the message up (0x13 / 0x14),
                                           // 3 its window closing (0x15 / 0x16)
        int count = 0, id = 0;             // 0x12's 4 frames; the message (56000 + item - 439, 56035)
        std::vector<std::vector<std::string>> pages;
        size_t page = 0;
        int typed = 0;                     // the page's characters out (PrcMsg)
        bool picture = false;              // one of MsgUty_SetMsg's five: its picture, the window at _mwin[4]
        MsgWin win;                        // PrcWin: the window's fade
        TutoTex pic;                       // MsgUty_TexDisp*: the picture's pages and frames
        float clock = 0;
    } manualMsg;
    bool exclamation = false;              // Uty_DrawExclamationMark: the dimmed screen and "!" (flag 0)
    struct PuzzleBanner {                  // Uty_PuzzleStart (call 2003): two pieces sliding apart into place
        bool on = false;
        float x1 = 100, y1 = 68, x2 = 156, y2 = 140; // tex2d
        int alpha = 0;
    } puzzleBanner;
    std::map<std::string, struct LoadedModel> npcModels; // NPC model cache by file
    std::map<int, std::vector<cr::TreasureBox>> treasureBoxes; // per area: selected boxes and items
    bool treasureReroll = false;           // G+0x2c0 bit 0x40000000: set by the World Select's choice
    bool showPlayer = true;                // P: the party leader walking on the field
    int playerChar = 0;                    // O: which field model, f001..f008
    LoadedModel player;
    std::string playerName;
    // the leader's model read by Set_Prtyno (read_mdl: unlit) rather than with the map (fldread_prc's
    // read_mdl_set -> mdl_mdl_init -> read_mdl_mem_mcm: lighting as the file has it)
    bool playerByReadMdl = false, playerLoadedByReadMdl = false;
    cr::FieldWalker walker;
    bool havePlayer = false;
    float walkClock = 0;                   // movement runs in fixed 20 Hz steps like the original
    float leaderYaw = 0;                   // the leader model's drawn yaw (slot 1's +0xd90): mdl_put turns it 1/16 turn a frame
    bool leaderYawSet = false;             // unset: it takes the heading at once (a load, a reset, FrmSetc2 flag 0, FrmAdjc2 mode 0)
    // Between the game's frames: each field step's values at its start and its end - the leader,
    // the NPCs drawn, the script's camera, the scroll - and how far into the next step the clock is
    // (alpha). The frames drawn between steps show those values where they are by then (shown*());
    // only a value still as its step left it is shown so: whatever moved it since (a warp, a test
    // stepping the game itself, a new room) is drawn as it is.
    struct Between {
        bool valid = false;
        float alpha = 1;
        cr::Vec3 walker[2];
        float heading[2] = {0, 0}, playerAlpha[2] = {1, 1};
        struct Npc {
            int index = -1, id = 0;
            cr::Mat4 world[2];
            float alpha[2] = {1, 1};
        };
        std::vector<Npc> npcs;
        cr::Vec3 eye[2], target[2];
        float scroll[2][2] = {{0, 0}, {0, 0}};
    } between;
    float walkExpDistance = 0;             // G+0x35520: walked with skill 174 worn, 10 units = 1 EXP banked
    struct FieldMenu {                     // menuf_mainPut / Prc: the corner button and the bar it opens
        bool open = false;                 // G+0x3553c
        int anim = 0;                      // the bar's 4 frames of sliding (in or out)
        int fade = 0;                      // 320 on the field, 0 while a scene runs (never faded: menuf_mainPut skips)
        float clock = 0;
        int cursor = 0;                    // the Vita's: the bar's button under the buttons' cursor (DAT_81113a74)
    } fieldMenu;
    struct StickPointer {                  // a puzzle room's touch from a controller (the PS TV's way: a pointer the
        bool shown = false, down = false;  // right stick moves, R3 the finger): its place in window pixels
        float x = 0, y = 0;
        int stage = -1;                    // the room it was put in (a new room: back to the screen's middle)
    } stickPointer;
    struct TouchPad {                      // CrossKey: the field's touch pad, where a finger went down
        bool down = false;                 // a finger (or the mouse) holds it
        float ox = 0, oy = 0;              // where it went down (tex2d)
        float dx = 0, dy = 0;              // the finger from there (tex2d = the game's touch units)
        int hold = 0;                      // frames before it shows unmoved (5)
        bool shown = false;                // _SetFldMenu_pad_visible
        float knob[2] = {0, 0};            // _fldpad: the knob's offset, easing toward the finger
    } touchPad;
    bool npcNativesPending = false;        // npc_setup: the rows' natives (+8) to run for the room's NPCs as they are created
    bool bigPad = false;                   // the UI atlas has 2.2.0's larger pad (iPhone, Vita, Android)
    float promptX = -1, promptY = -1;      // the "!" bubble's centre as drawn (logical), -1 none
    struct MapScreen {                     // __menuu_Map*: the gate's map, where the pair is, where to go
        bool open = false, closing = false;
        int fade = 0;                      // 4 frames in, 4 out
        int closeWait = 0;                 // MapPrc 2: the closing tap's count 4 down past 0 - 6 frames to the close
        int gate = -1;                     // map_D01..D04 (ReadMapMenu), the one in `tex`
        int readGate = -1;                 // the gate Call 2020 read (var 0: each dungeon's entry script), -1 none yet
        cr::Texture tex;
        float clock = 0;
        int spot[2] = {-1, -1};            // the pair's marker's top-left (tex2d), -1 none
        int marks[2][2] = {{-1, -1}, {-1, -1}}; // the story's two markers
        int markType[2] = {0, 0};          // their table type: 1 drawn over the pair's marker (z -1), else under (-3)
        int blink = 0;                     // ComUty_PictAnimDraw's counter: 2 frames of 6
        int wait = 0;                      // MapPrc 1: 4 frames before taps count (and the pulse runs)
        int pulse = 0, pulseCount = 0;     // MapPrc's d3708 / d3710: the pair's spot fading in and out
        float pulseAlpha = 0;              // d370c (0..255)
    } mapScreen;
    struct StaffRoll {                     // __menuu_StaffRoll* (Util 7): the credits over the ending's picture
        bool open = false;
        int state = 0, mode = 0, timer = 0;
        int next = 21;                     // +0x10: the next of block 9's 336 lines
        int countdown = 0;                 // +0x14: frames after the last line, then the panel goes
        bool fast = false;                 // +0x18: the corner button held (10 x)
        float panel = 0;                   // +0x1c: the black panel's x (tex2d), sliding to -280
        float picY = 0;                    // +0x174: the picture's y (logical pixels), up to -1022
        bool phone = false;                // the iPhone layout (2.2.0): tex2d units, 17 lines, its timing
        float edgeY = 0;                   // the Android phone's edges beyond the 320 (androidEdgeY; 0 else)
        float lineStep = 0;                // the lines' rise a frame (the layout's: kLine, kPhoneLine, Android's)
        struct Line { bool on = false; float y = 0; int entry = 0; } lines[32];
        float win[5] = {}, winTo[5] = {};  // ComUty_WinDispOn / Off: each window's alpha
        int winHold[5] = {};               // WinDispOff's whole frame (ClrWin: PrcWin 4) before the fade
        bool tapped = false;               // state 7's tap, read on the step after the event (8 runs the next)
        cr::Texture tex;                   // EndBack0<mode + 1>_hd.mct
        float clock = 0;
    } staffRoll;
    struct WorldSelect {                   // __menuu_WldChoice* (Util 1): a gate, then its level band
        int state = 0, timer = 0;
        int pair = 0;                      // _MuCom_GetPartyNo
        std::vector<int> worlds;           // the gates offered (0..5) in the pair's order (+0x50 the mask)
        int levels = 2;                    // +0x58: 2 + the pair's eight level flags set
        int cursor = 0, top = 0, levelCursor = 0, levelTop = 0, confirm = 0;
        int world = 0, level = 0;          // +4 the gate focused / chosen, +8 the level band
        bool asking = false;               // +0x25: the board asks "Skip the first half?"
        bool skip = false;                 // +0x26: ... and Yes (flag 1)
        bool cancelled = false;            // +0x24: Back (flag 0)
        float win[11] = {}, winTo[11] = {}, fromX[11] = {}, fromY[11] = {};
        float slide[11] = {};              // the share of fromX / fromY still to go (SetWinXY2: linear)
        int winAt[11] = {-99, -99, -99, -99, -99, -99, -99, -99, -99, -99, -99}; // the frame (mark) of its WinDispOn / Off
        int stateAt = -1;                  // the frame a tap set the state: it runs from the next (PrcMenu's order)
        ScrList scroll, levelScroll;       // MuScrList: the lists' rows (scrlist::)
        int mark = 0;                      // the board's mark (one a frame); the windows' clock
        cr::Texture maps[6];               // MAP_01..06.mct (slots 0x11..)
        float clock = 0;
    } worldSelect;
    struct LastBattle {                    // __menuu_LastBt* (Util 8): which pair meets the next guardian
        bool open = false;
        int state = 0, timer = 0;
        int count = 0, mask = 0;           // rounds done, pairs used (the menu's statics, not saved)
        std::vector<int> pairs;            // those left to choose (0..3)
        int cursor = 0, chosen = -1, confirm = 0;
        ScrList scroll;                    // the pairs' MuScrList (SetIdInfo(0xd, 4, 7, 0, 0, 0): layout 0, no Back): scrlist::
        float win[7] = {}, winTo[7] = {};
        float slide[7] = {};               // the share of its offset still to go (SetWinXY2: linear)
        int winAt[7] = {-99, -99, -99, -99, -99, -99, -99}; // the frame (mark) of its WinDispOn / Off
        int mark = 0, stateAt = -1;        // frames stepped; the frame a tap set the state (it runs from the next)
        cr::Texture tex;                   // hi / mizu / kaze / mu.mct: this round's guardian
        float clock = 0;
    } lastBattle;
    int modelIndex = 0;
    LoadedModel model;
    float yaw = 0.6f, pitch = 0.25f, zoom = 1.0f;
    bool zUp = false, dragging = false;
    bool playing = true;
    bool smoothFilter = false;  // original uses nearest filtering
    float speed = 1.0f;
    Uint64 lastTicks = 0;
    float drawFrames = 0;       // this frame's length in 20 Hz frames (the game's dt)
    int mdlFrame = 0;           // gac+0x3c6a8: +1 a game frame (stepBattle / stepEvents) - _mdl_uv's clock
    float texSpin = 0;          // _mdl_put's _vEuler z: texture 999's turn (0..1)
};

// The skip corner's sources (App::skipHeld): the scene skips while any is held
constexpr unsigned kSkipKey = 1, kSkipPad = 2, kSkipPointer = 4;

// The menus' sounds: __effgo ids (sndeff.bin entries) as the original's *Prc functions use them
namespace se {
constexpr uint32_t kMenuBase = 0; // (Omega's menu sounds sit 0x91 later)
constexpr uint32_t kChoose = 2;  // a plate, button, toggle, Yes or No (ComUty_YesNoChoiceProc's own is 2 too)
constexpr uint32_t kBack = 3;    // the Back bar (ComUty_BackButtonProc); Options' < > page arrows on it as well
constexpr uint32_t kBuzzer = 4;  // refused: nothing to sell (BuySell_CommandProc), a count past its end
                                 // (ComUty_NumCountProc), a pair-only command alone (menub_mainPrc)
constexpr uint32_t kPage = 5;    // the Back bar's < > arrows (StartPrc, MuCamp_NextProc), a list flicked a page
constexpr uint32_t kWinOpen = 6, kWinClose = 7; // a script's message window opening / closing (__EvtOpen / __EvtClose)
constexpr uint32_t kCampOpen = 8, kCampClose = 9; // menuf_mainPrc's Camp button, CampMainPrc's Back bar
constexpr uint32_t kSaved = 11;  // SaveLoadPrc, after SaveData_Save
constexpr uint32_t kLoaded = 12; // SaveLoadPrc: Yes to Load / New
constexpr uint32_t kPaid = 22;   // ShopPrc
constexpr uint32_t kVolume = 40; // MuOptionSetInfo: the SE gauge let go (the BGM gauge is silent)
// iOS is touch-only; a pad's cursor move is the Vita's: __effgo(1) (FUN_810085d8, Vita decomp 5678-5730 - the
// field bar, OptionPrc, StartPrc, the battle's top page, the Yes / No) - not 4, the refusal
constexpr uint32_t kCursor = 1;
// MuScrList_Draw (2.2.0 0x57b28): __effgo(1) whenever another row comes to a list's focus line -
// every MuScrList list (the Camp's, the shop's, the World Select's, the manual's, the battle's)
constexpr uint32_t kListFocus = 1;
} // namespace se

// Control Hints (Options, Game; F3): the port's own menu help. The iPhone layout has no room below.
constexpr int kManualFirstPage = 56000, kOptionIntroPage = kManualFirstPage + 0x23; // (block 5; OptionPrc 0: SetMsg(0x23))

// Field models of the party (the binary names f001/f003/f005/f007, one per route).
inline constexpr const char* kPartyModels[] = {"f001.bin", "f002.bin", "f003.bin", "f004.bin",
                                               "f005.bin", "f006.bin", "f007.bin", "f008.bin"};

// Temporal upscaling: output / render size per axis (FSR's and DLSS's modes)
struct UpscaleMode {
    const char* name;
    float ratio;
};
inline constexpr UpscaleMode kUpscaleModes[] = {
    {N_("Native AA"), 1.0f}, {N_("Quality"), 1.5f}, {N_("Balanced"), 1.7f}, {N_("Performance"), 2.0f}, {N_("Ultra Perf."), 3.0f}};
inline constexpr const char* kUpscalerName[] = {N_("Off"), "FSR 3.1", "DLSS", "MetalFX", "FSR 4"};
inline constexpr cr::Upscaler kUpscaler[] = {cr::Upscaler::Off, cr::Upscaler::Fsr3, cr::Upscaler::Dlss, cr::Upscaler::MetalFx, cr::Upscaler::Fsr4};
constexpr int kUpscalers = 5;
// (MetalFX is Apple's own, FSR 4 - AMD's DLLs in fsr4/ - Linux's and Windows': the options step over the other's slot)
constexpr bool upscalerHere(int u) {
#ifdef __APPLE__
    return u != 4;
#else
    return u != 3;
#endif
}

enum class OptControl { Check, Gauge, Pair, Value };

struct OptRow {
    std::string label;
    OptControl kind = OptControl::Check;
    int words[2] = {-1, -1};     // Pair: word pictures (Japanese / English, On / Off ...), else texts
    std::string texts[2];
    int selected = -1;           // Pair: the lit button
    int* gauge = nullptr;        // Gauge: the 0..100 setting
    int value = 0;
    std::string valueText;       // Value
    const cr::Texture* valueTex = nullptr; // Value: a picture in place of the text (2.2.0's language name)
    float valueUv[4] = {0, 0, 0, 0};
    bool enabled = true;
    std::string hint;             // shown under the rows while the cursor is on this one
    std::function<void(int)> act; // Gauge / Value: -1 / +1 (Value: 0 = Enter); Pair: 0 / 1; Check: 0
    int sound = int(se::kChoose); // played when act runs (OptionPrc: 2 for every button; gauges below)
    bool enterSounds = false;     // act(0) plays a sound of its own (Sound Test), so none from the menu
    std::string checkText;        // Check: our word on its button in place of "Check" (Quit Game's "Quit")
};

constexpr int kOptionPages = 6; // Game, Sound, Display, Detail, Graphics, Cheats
constexpr int kOptionsBackRow = 99;
extern const char* const kOptionPageName[kOptionPages];
// Layout, in menu units
constexpr float kOptRowTop = 52, kOptRowPitch = 36, kOptCtrlX = 224, kOptCtrlScale = 0.85f;
constexpr float kOptBackY = 344, kOptPageY = 350;
// The port's: rows shown at once (the rest scroll, clear of the help line and the Back bar), and
// the scroll bar at the rows' right
constexpr int kOptVisible = 7;
constexpr float kOptBarX = 486, kOptBarW = 8;

// The iPhone layout (2.2.0): the menus' coordinates are its screen's - (0, 0) the corner, not the
// iPad's 512 x 384 menu space - so a menu drawn there sits (+16, +32) menu units further in
struct PhoneMenu {
    cr::MenuPainter& m;
    PhoneMenu(const App& app, cr::MenuPainter& p) : m(p) { m.setOffset(app.renderer.phoneLayout() ? 16.0f : 0.0f, app.renderer.phoneLayout() ? 32.0f : 0.0f); }
    ~PhoneMenu() { m.setOffset(0, 0); }
};

// The port's own screens (the denser Options, the manual), made for the iPad's 512 x 384: in the
// iPhone layout the whole of it scaled to the screen's height (x 0.833), centred
constexpr float kPhoneFitK = 320.0f / 384.0f, kPhoneFitX = 16 + (480 - 512 * kPhoneFitK) / 2, kPhoneFitY = 32;
struct PhoneFit {
    cr::MenuPainter& m;
    PhoneFit(const App& app, cr::MenuPainter& p) : m(p) {
        if (app.renderer.phoneLayout()) m.setFit(kPhoneFitX, kPhoneFitY, kPhoneFitK);
    }
    ~PhoneFit() { m.setFit(0, 0, 1); }
};

// The viewer's side of a running script (see cr::EventHost).
struct ViewerHost : cr::EventHost {
    App& app;
    explicit ViewerHost(App& a) : app(a) {}
    std::vector<App::NpcDraw*> npc(int id);
    void showMessage(int id) override;
    bool messageOpen() override;
    bool tapped() override;
    void showItemWindow(int item, bool oz) override;
    void playAnim(int id, int slot, int loopFrom, int loopTo) override;
    void playAnim2(int id, int slot, int loopFrom, int loopTo, int start, int blend) override;
    void loadAction(int id, int action, int slot) override;
    void unloadAction(int id, int slot) override;
    bool animBusy(int id) override;
    void scaleNpc(int id, const float* s, int frames) override;
    void autoMove(int id, float x, float z, float speed) override;
    void fadeNpc(int id, float from, float to, int frames) override;
    void showNpc(int id, bool shown) override;
    void screenFade(float grey, float from, float to, int frames) override;
    bool screenFading() override;
    void backFade(float grey, float from, float to, int frames) override;
    bool backFading() override;
    void warp(const cr::WarpRequest& w) override;
    void playSound(uint32_t id) override;
    void playMusic(uint32_t v) override;
    void recoverPair() override;
    int bgmNo() override;
    void endMenu(int kind) override;
    int pairNo() override;
    void nowLoading(bool on) override;
    static constexpr float kDeg = 3.14159265f / 180.0f;
    void placeNpc(int id, const float* v, float yawDeg, Facing facing) override;
    void moveNpc(int id, const float* v, float yawDeg, Facing facing, int frames, int mode) override;
    void tiltNpc(int id, float xDeg, float zDeg, bool overMove) override;
    void stopNpcAuto(int id) override;
    void tex2d(int slot, uint16_t f, int image, const int16_t (*extra)[3]) override;
    void loadParty(int pair, bool clearData) override;
    void loadNpc(int id) override;
    void freeCamera(bool on) override;
    void setCamera(const float* eye, const float* target, int frames) override;
    void panCamera(const float* d, int frames) override;
    void sceneEffectSet(int set) override;
    void quake(int amp, int from, int to, int frames) override;
    void vitaLogo(int slot, int picture) override;
    void vitaLogoShow(int slot, int in, int hold, int out) override;
    bool vitaLogoBusy() override;
    void texDisp(const int32_t* g) override;
    void tutoTexDisp(const int32_t* g) override;
    void exclamationMark() override;
    void openWindow(int style, int lines) override;
    void closeWindow() override;
    bool windowClosed() override;
    void toggleFieldHidden() override;
    bool logoSeen() override;
    void loadData() override;
    void setLogoSeen() override;
    void fireWall(int npc) override;
    void padArt() override;
    void battleParamUp(int fighter) override;
    void puzzleStart() override;
    void puzzlePadLock(int n) override;
    void warpCrystalCamera(int npc) override;
    void sceneEffect(bool on, int id) override;
    void frameEffect(int actor, int effect, int scale, const float* v, bool angled) override;
    void stopFrameEffect(int effect, int actor) override;
    void npcEffect(int effect, int npc, int dy) override;
    void mapScroll(int npc, float x, float y, float rate) override;
    void lookAtNpc(int npc) override;
    void battle(int group, int stage, int flags) override;
    bool menu(int n) override;
    void askYesNo(int flag) override;
    bool choiceOpen() override;
    void faceNpc(int id, int target) override;
};

namespace campui {
inline constexpr int kWords[5] = {8, 9, 10, 11, 3};                 // Items, Equip, Genes, Status, Options
inline constexpr bool kReady[5] = {true, true, true, true, true};
constexpr int kEquipSlots = 7;                                 // weapon, armor, jewel, Human Genes, 3 plates
constexpr int kEntries = 6;                                    // and Save (1.0.1's iPad; 2.2.0 has five)
constexpr float kPlateX = 328, kPlateY = 48, kPlateStep = 48;
constexpr float kMemberY = 176, kMemberStep = 56;
constexpr int kCategories = 6;
inline constexpr int kCategoryKind[kCategories] = {14, 3, 6, 7, 8, 10}; // make_item_list (0xbd050)
inline constexpr int kCategoryLabel[kCategories] = {58071, 58072, 58073, 58074, 58075, 58079}; // (0xbd030)
constexpr float kRowX = 192, kRowY = 92, kRowH = 48;
constexpr int kRows = 4;
// MuScrList mode 0: rows at x 192, the focus row's line at y 150, the rows cut to 76..280 (the mask
// quads over 0..76 and 280..356), the gauge at (456, 72), 208 high
constexpr float kFocusY = 150, kListTop = 76, kListBottom = 280, kGaugeX = 456, kGaugeY = 72, kGaugeH = 208;
constexpr float kBackX = 192, kBackY = 344;
constexpr float kPhoneBackY = 286; // 2.2.0's (__MuCamp_NextProc's box (192, 286, 256, 34)); it has no Save plate
// kanIconNoTbl (0xc8740): a plate word's icon + 1
inline constexpr int kIconOfWord[37] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 14, 13, 13, 14, 13,
                                 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26, 27, 28, -1, -1, 14, 14};
constexpr uint32_t kSoundEquip = 21, kSoundUse = 20; // __ChangeEquipItem's 0x15; an item used (__MuCamp_NextProc 6 -> Yes) 0x14
constexpr int kRemove = 200;                                   // the lists' "Remove" entry (item 200, __ChangeEquipItem)
} // namespace campui

namespace staffroll {
constexpr float kLine = 2.826087f, kPic = 0.22217391f, kPicFast = 2.2217391f, kPicEnd = -1022, kPanelEnd = -280;
constexpr int kLines = 336;
// 2.2.0's (tex2d units): 17 lines 20 apart from y 320 (x 16), rising 1.9217 a frame, the next at
// 320 past -20; the picture 0.125 (1.25) a frame up to -575; its block 9 has 434 lines
constexpr float kPhoneLine = 1.92174f, kPhonePic = 0.125f, kPhonePicFast = 1.25f, kPhonePicEnd = -575;
constexpr int kPhoneShown = 17, kPhoneLines = 434, kAndroidLines = 428;
}

namespace mapui {
extern const short kMapSpot[64][2];
extern const short kMapMark[4][25][2][3];
constexpr int kFlagBase = 2601, kFlagStride = 50, kSteps = 25;
} // namespace mapui

constexpr int kManualFirstItem = 439, kManualLastItem = 478;
extern const float kWinMessagePanel[4];
extern const float kWinSmallPanel[4];

// The battle HUD (menub_mainPut and its cmd_* pieces), in the menus' 512 x 384 units: the
// tex2d calls' 480 x 320 space moved by (16, 32). Everything comes from window_hd (slot 44) or
// plain colour (slot 45).
namespace btlui {
constexpr float kButtonX = 344, kButtonY = 128, kButtonStep = 48; // cmd_bottom at tex2d (328, 96 + 48k)
constexpr float kPlateX = 224, kPlateBottom = 312;                 // cmd_bottom_teki: y = 312 - 48 (n - i)
constexpr float kBackX = 208, kBackY = 320;                        // cmd_back at tex2d (192, 288)
// The first menu: Solo, Pair, Escape, Options; then Attack, Genes, Items, Defend (icon, word)
inline constexpr int kTopIcon[4] = {15, 14, 16, 3}, kTopWord[4] = {21, 20, 22, 3};
inline constexpr int kCmdIcon[4] = {18, 10, 8, 19}, kCmdWord[4] = {24, 10, 8, 25};
// The Break badge's eight ring pieces (0xd1fd0): x, y, u, v, 32 x 32 each
inline constexpr short kBreakTick[8][4] = {{4, 4, 96, 120},    {4, 4, 64, 120},    {4, 28, 64, 152},  {4, 28, 96, 152},
                                    {28, 28, 128, 152}, {28, 28, 160, 152}, {28, 4, 160, 120}, {28, 4, 128, 120}};
// __dmg_prc: the digits' hop (0xcb398) and the label's (0xcb390), by (383 - timer) / 16
inline constexpr int kDigitHop[8] = {16, 20, 15, 10, 5, 0, 0, 0}, kLabelHop[8] = {3, 6, 12, 6, 3, 0, 0, 0};
constexpr int kPopupTime = 0x17f; // __dmg_set; 16 off a frame
// The battle's lists (__menub_mainPrc 2 / 3: MuScrList_Init(0, 4) - mode 0 of the table at 0xbc1e0, as the
// Camp's and the shop's): drawn in tex2d units, (16, 32) into battleClick's
constexpr float kListDx = 16, kListDy = 32;
constexpr int kBannerFrames = 40;  // font_set_utf16's 0x28 (the action's name)
constexpr int kMessageFrames = 60; // 0x3c: the calcs' messages and the queued ones
// Action slots (BattleAnim): 0 standing, 1 victory, 3 back to place, 4 defending, 5 hit,
// 6 fallen, 7 getting up; attacks use their class (8-10), genes 11, items 12
constexpr int kSlotIdle = 0, kSlotWin = 1, kSlotReturn = 3, kSlotGuard = 4, kSlotHit = 5, kSlotDown = 6, kSlotRise = 7; // (7: getting up - btlcalc_0424)
} // namespace btlui

constexpr int kIntroWhite = 4; // the steps under the encounter's white before btl_main 200 (10, 100, 199 - then 200)

namespace battletalk {
constexpr int kFlag = 4095;
} // namespace battletalk

// assets_io.cpp
void holdSkip(App& app, unsigned source, bool held);
void clearSkip(App& app);
// A held touch / click (and the skip) let go of without acting: what it holds in a menu, the field's pad, a puzzle's
// CheckTap or lifted block, a scene's script tap - its lift then runs nothing (App::pointerCancelled). For a screen or
// question that opens over them while a finger is still down (Esc / Back's question, Options, the Camp), and for the
// system's cancel (consumeInputCancel)
void dropHeldInput(App& app);
bool skipCorner(const App& app, float lx, float ly);
bool spinsTexture(const cr::Model& m, size_t mesh);
void spinUvs(std::vector<float>& uv, float turns);
void modelDrawn(App& app);
void menuSound(App& app, uint32_t id);
SDL_EnumerationResult SDLCALL collectAssets(void* user, const char*, const char* fname);
int wrap(int i, size_t n);
void updateTitle(App& app);
void showTexture(App& app, int index);
void applyHd(App& app, cr::Image& img);
bool loadImage(App& app, const std::string& mct, cr::Image& img, bool* fromAndroid = nullptr);
bool loadOriginalImage(App& app, const std::string& mct, cr::Image& img, bool* fromAndroid = nullptr);
bool openVita(App& app, const std::string& path);
bool startSound(App& app);
void vitaAudio(App& app);
void chooseVitaFolder(App& app);
void takeVitaFolder(App& app);
bool findAndroid(const std::string& path, cr::ObbArchive& out, std::string* error);
bool openAndroid(App& app, const std::string& path);
void chooseAndroidFolder(App& app);
void takeAndroidFolder(App& app);
std::string storedVitaPath();
std::string storedSetting(const char* key);
void unloadLoaded(App& app, LoadedModel& lm);
void unloadModel(App& app);
std::vector<bool> packageActionsKept(const cr::Model& m);
void loadModelFile(App& app, const std::string& name, LoadedModel& out, bool character);
void mdlMemRules(LoadedModel& lm);
void readMdlRules(LoadedModel& lm, const std::string& name);
void readMdl2Rules(LoadedModel& lm);
void readMdlHdRules(LoadedModel& lm, const std::string& name, int stage);
bool uvScroll(const cr::Material* mt, double frame, float shift[2]);
bool scrollModelUvs(App& app, LoadedModel& lm, double frame);
LoadedModel& npcModel(App& app, const std::string& file);
void showModel(App& app, int index);
void applyMix(App& app);
std::string userDir();
std::string settingsPath();
bool settingOverridesFromArgs(int argc, char** argv, std::string& bad); // --set <key>=<value>: false, `bad`, when malformed
char* loadSettingsFile(size_t* size); // settings.ini with --set's settings in it (SDL_free it), null with neither
void loadMix(App& app);
bool seenFlag(const App& app, int f);
void markSeen(App& app, int f);
bool saveMix(const App& app); // (false: settings.ini couldn't be written - logged)
std::string settingsText(const App& app);

// scene_fx.cpp
void loadSceneEffectSet(App& app, int set);
void endSceneEffects(App& app);
void setSceneEffect(App& app, bool on, int id);
void stepSceneEffects(App& app);
void drawSpaceBackdrop(App& app, bool battle);
void drawSceneLayer(App& app, int slot, float x, float y, float w, float h, float u, float v, int alpha);
void drawSceneEffects(App& app, bool battle = false);
bool paintedField(const App& app);
bool scrollingField(const App& app);
bool vitaLayout(const App& app);
bool autoPhoneLayout(const App& app); // (Layout Auto's iPhone screens: 2.2.0's data, or a small iOS screen)
float fieldViewW(const App& app);
float fieldViewScale(const App& app);
float fieldViewH(const App& app);
float fieldFillZoom(const App& app);
bool fieldViewPoint(const App& app, const cr::Vec3& p, float& vx, float& vy);
void scrollFieldTo(App& app, float vx, float vy, float rate);
void followPlayerScroll(App& app, float dt = 0); // dt <= 0: at once
float drawnHeading(const App& app); // the leader's drawn yaw
void stepFieldScroll(App& app);
bool stepMove(App& app, App::Move& m);
bool stepRescale(App& app, App::Rescale& r);
void stepScriptCam(App& app);
void scriptFieldScroll(App& app, float x, float y, int frames);
void loadVideo(App& app, const char* text);
void loadSavedVideo(App& app);
void applyOrientation(App& app, bool captureDirection = false);
void applyVideo(App& app);
void toggleFullscreen(App& app); // F11 / Alt+Enter (a desktop's): windowed <-> the fullscreen kind last chosen
void adjustVideo(App& app, int row, int dir); // an Options Display-page row stepped (row 1: Display)
std::string sysLabel(const App& app, int id, const char* fallback);
std::vector<OptRow> optionRows(App& app, int page);
void openOptions(App& app, int page);
void optionsScrollFix(App& app, int n, bool follow);
void optionsBarTo(App& app, float my);
void optionsScrollBy(App& app, int rows);
void phoneMenuPoint(const App& app, float& mx, float& my);
float wideLeft(const App& app);
float wideRight(const App& app);
float androidEdgeX(const App& app);
float androidEdgeY(const App& app);
void menuPointAt(const App& app, float lx, float ly, float origin, float& mx, float& my);
void menuPointFit(const App& app, float lx, float ly, float& mx, float& my);
void menuPoint(const App& app, float lx, float ly, float& mx, float& my);
// A menu's held touch (App::press): its screen, and whether it is now inside a control's box - in menu
// units of the group drawn from `origin` (uiX, wideLeft, wideRight)
enum PressScreen { kPressNone = 0, kPressSave, kPressCharSelect, kPressCamp, kPressLastBattle, kPressWorld, kPressShop,
                   kPressBattle, kPressResume, kPressTitle, kPressChoice, kPressHistory, kPressOptions, kPressMap,
                   kPressQuit };
bool pressIn(const App& app, int screen, float origin, float x, float y, float w, float h);
// The keys' and pad's cursor plate: lit without a touch (2.2.0 lights only the plate a finger holds); the
// Vita copy as the game keeps its cursor
bool menuCursorLit(const App& app);
void stepOptions(App& app);
void resetAnswer(App& app, bool yes, bool cancelled = false);
void optionsKey(App& app, SDL_Keycode key);
int optionsBackPart(float mx, float my);
bool optionsPointerDown(App& app, float px, float py);
bool optionsBusy(const App& app);
void optionsTurn(App& app, int dir);
void optionsClose(App& app);
void optionsAsk(App& app, int ask);
void optionsPointerMove(App& app, float px, float py);
int optionsGaugeAt(float design);
int optionsFillAt(const App& app, const int* gauge, int value);
float optRowY(int i);
float optCtrlX(float x);
bool optionsHeld(const App& app, float x0, float y0, float x1, float y1);
int optionsBackHeld(const App& app);
void optionsClick(App& app, float px, float py);
void stepTexDisp(App& app);
void stepVitaLogo(App& app);
void stepTutoTex(App& app);
void stepTutoFrames(App::TutoTex& t);
void drawTutoPicture(App& app, const App::TutoTex& t);
float screenFadeAlpha(const App& app);
float backFadeAlpha(const App& app);
void drawItemBand(App& app);
std::string itemBandText(const App& app);
void updateVoices(App& app);
void tickVoiceLine(App& app);
void startVoiceLine(App& app, int clip);
void cutVoiceLine(App& app);
int androidCutinWidth(float wv);
void drawMessageBox(App& app, const std::vector<std::string>& page, const std::string& speaker, bool next, const std::string& pageNo);
void drawWinPiece(App& app, const float* piece, float x, float y, float w, float h, float alpha = 1);
void selectAction(App& app, int delta);
void fieldDepthRange(const App& app, const cr::Vec3& eye, const cr::Vec3& target, float& zNear, float& zFar);
cr::Mat4 scriptCameraView(const App& app, const cr::Vec3& eye, const cr::Vec3& target);
void loseToArk(App& app);
int menuMaskWanted(const App& app, bool& atOnce);
void settleMenuMask(App& app);
void drawFrame(App& app, bool present = true);
void setMode(App& app, Mode mode);
void step(App& app, int delta);

// menus.cpp
std::string savePath(const App& app, const char* file);
cr::SaveData captureSave(const App& app);
bool applySave(App& app, const cr::SaveData& s);
bool languageSheet(App& app);
const cr::Texture* charSheet(App& app); // (window_char: loaded once; refreshFanArt again)
std::string slotPath(const App& app, int pair);
std::string dataPath(const App& app);
bool readData(const App& app, cr::SaveData& d);
bool saveGame(App& app, bool perfect = false);
bool foldVitaImport(App& app, const std::vector<std::string>& files);
std::string commitVitaImport(App& app, const std::vector<std::string>& files, bool savedSince);
int currentPair(const App& app);
std::vector<int> savePlates(const App& app);
void openSaveScreen(App& app, bool load);
void closeSaveScreen(App& app);
void saveScreenYes(App& app);
void saveScreenStart(App& app);
void saveScreenChoose(App& app, int i);
void drawSaveScreen(App& app);
void stepSaveScreen(App& app);
void saveScreenKey(App& app, SDL_Keycode key);
void saveScreenClick(App& app, float px, float py);
int ownedCount(const App& app, int item);
int heldCount(const App& app, int item);
int boundActionTable(const std::vector<cr::Action>& actions);
int pairHeldCount(const App& app, int item);
void openShop(App& app);
void closeShop(App& app);
void stepShop(App& app);
void shopChooseMain(App& app, int i);
void shopChooseCategory(App& app, int c);
void shopChooseMember(App& app, int k);
void shopChooseItem(App& app, int index);
void shopPay(App& app);
void shopBack(App& app);
std::string shopMessage(const App& app);
void drawShopNumber(cr::MenuPainter& m, int value, float x, float y, int digits, float step, float alpha, int style = 0, bool left = false);
void drawShop(App& app);
void shopKey(App& app, SDL_Keycode key);
void shopClick(App& app, float px, float py);
bool shopPressIn(const App& app, bool right, float x, float y, float w, float h);
bool keyHints(const App& app);
int plateIcon(int word);
int memberPlateWord(const App& app, int c); // a member plate's word (Shea under 0x996 / 0x997)
int campCharacter(const App& app, int member);
int campMembers(const App& app);
void drawClockAndOz(App& app, cr::MenuPainter& m, float a);
void drawFaceBoard(App& app, cr::MenuPainter& m, float x, float y, int c, int hp, int hpMax, int mp, int mpMax, float a, const cr::GameState* gs = nullptr);
void memberHpMp(const App& app, int c, int& hp, int& hpMax, int& mp, int& mpMax, const cr::GameState* gs = nullptr);
float campEase(const App& app);
bool campBusy(const App& app);
std::vector<int> campStatusItems(const App& app, int view);
float campListX(const App& app);
int campScrollCount(const App& app);
bool campScrollable(const App& app);
void campScrollBy(App& app, int rows);
void manualScrollBy(App& app, int rows, bool wrap = false);
int shopUnitPrice(const App& app, int item);
std::vector<int> campItems(const App& app, int category);
std::vector<int> campEquipList(const App& app, int c, int slot);
bool campFreeJewel(const App& app);
bool campCommonSkill(const App& app);
int staffShown(const App::StaffRoll& st);
int campFocus(const App& app);
int campEntries(const App& app);
void openCamp(App& app);
void campNotice(App& app, int id);
void campOpenPage(App& app, int i, bool sound = true);
void campChoose(App& app);
void stepCamp(App& app);
void campKey(App& app, SDL_Keycode key);
bool campArrows(const App& app);
void campClick(App& app, float px, float py);
void campPointerDown(App& app, float px, float py);
void campPointerMove(App& app, float px, float py);
void campPointerUp(App& app, float px, float py);
bool campPressIn(const App& app, float origin, float x, float y, float w, float h);
// A window's move (__SetWinRect's offset, _PrcWin's states): ComUty_WinDispOn at frame `at` puts it at dx, then
// its count 4 .. 0 brings it home over four frames as it fades in (0x24 = 0xff0 - count x 0x3fc); WinDispOff
// (ClrWin) leaves it whole the frame after while the count 0 .. 4 takes it to dx, fading
struct CampWin { float a = 1, dx = 0; };
// (t in frames: a fraction between two steps while drawing - campSubFrame)
inline CampWin campWinOn(float t, int at, float dx) {
    const float e = std::clamp((t - float(at)) / 4.0f, 0.0f, 1.0f);
    return {e, dx * (1 - e)};
}
inline CampWin campWinOff(float t, int at, float dx) {
    return {1 - std::clamp((t - float(at) - 1) / 4.0f, 0.0f, 1.0f), dx * std::clamp((t - float(at)) / 4.0f, 0.0f, 1.0f)};
}
struct OptionsWins { CampWin head, rows, ctrl, back, yesNo, board; int page = 0; }; // Options' windows 0, 1, 2, 5, 9, 10
void optionsWindows(const App& app, OptionsWins& w);
void drawCampRow(App& app, cr::MenuPainter& m, float x, float y, int item, int count, bool lit, float a, int style = 0, const std::string& label = std::string());
float menuFontSize(const App& app); // MuComFont*: 13 pt, 14 in Japanese / Chinese / Korean
void drawCampScrollBar(cr::MenuPainter& m, float scroll, int n, float a);
int staffLines(const App& app);
float staffPicEnd(const App::StaffRoll& st);
void openStaffRoll(App& app, int mode);
std::string staffLine(const App& app, int entry);
void stepStaffRoll(App& app);
void staffRollTap(App& app);
void drawStaffRoll(App& app);
std::string lastBattlePlate(const App& app, int p);
void lbWin(App& app, int w, bool on, bool again = false);
void openLastBattle(App& app);
void lastBattleChoose(App& app, int i);
void lastBattleAnswer(App& app, bool yes, bool cancelled = false);
void stepLastBattle(App& app);
void drawLastBattle(App& app);
void lastBattleKey(App& app, SDL_Keycode key);
void lastBattleClick(App& app, float px, float py);
void worldListPoint(const App& app, float px, float py, float& x, float& y); // a list's units (tex2d, the right-hand group)
void openWorldSelect(App& app);
void closeWorldSelect(App& app);
void worldSelectChoose(App& app, int pos);
void worldSelectLevel(App& app, int n);
void worldSelectAnswer(App& app, bool yes, bool cancelled = false);
void stepWorldSelect(App& app);
void drawWorldSelect(App& app);
void worldSelectKey(App& app, SDL_Keycode key);
void worldSelectClick(App& app, float px, float py);
void drawHelpWindow(App& app, cr::MenuPainter& m, int item, float a, float dx = 0, float dy = 0);
void drawCamp(App& app);
void writeResume(App& app);
void trackerSceneEnd(App& app);
void checkTrophies(App& app);
void setTrophyBit(App& app, int bit);
void loadTrophyPack(App& app);
std::string trophyName(const App& app, int n);
char trophyGrade(const App& app, int n);
void stepTrophies(App& app, float dt);
void drawTrophyNotice(App& app);
void answerResume(App& app, bool yes, bool cancelled = false);
void drawResumePrompt(App& app);
void stepResume(App& app);
void resumeClick(App& app, float px, float py);
void newPairParty(App& app, int pair, bool clearData);
cr::GameState allPairsFlags(const App& app);
cr::GameState titleFlags(const App& app);
void openScenarios(App& app);
void closeScenarios(App& app);
int scenarioState(const cr::GameState& g, int i);
float scenarioLowest(const App& app);
int scenarioPercent(const cr::GameState& g);
void drawScenarios(App& app);
void scenariosScrollBy(App& app, float d);
void scenariosScrollSideways(App& app, float d);
void scenariosKey(App& app, SDL_Keycode key);
void stepScenarios(App& app);
void scenariosBack(App& app);
bool historyDragAt(const App& app, float px, float py);
std::vector<int> manualTopics(const App& app);
std::vector<std::string> manualPage(const App& app, int id);
void manualTap(App& app);
void openManual(App& app, int intro);
void manualChoose(App& app);
void stepManual(App& app);
void drawManual(App& app);
void manualKey(App& app, SDL_Keycode key);
void manualClick(App& app, float px, float py);
void manualPointerDown(App& app, float px, float py);
void manualPointerMove(App& app, float px, float py);
void manualPointerUp(App& app, float px, float py);
void manualBack(App& app);
bool manualPressIn(const App& app, float origin, float x, float y, float w, float h);
float campBackY(const App& app);
void openCharSelect(App& app);
void charSelectTurn(App& app);
void closeCharSelect(App& app, int pair);
void drawCharArt(App& app, float alpha, bool banner, float grey = 1);
void drawCharSelect(App& app);
void charSelectKey(App& app, SDL_Keycode key);
void charSelectClick(App& app, float px, float py);
int charSelectBackPart(const App& app, float px, float py);
bool historyBackAt(const App& app, float px, float py);
void drawTitleMenu(App& app);
void titleStart(App& app);
void titleChoose(App& app, int i);
void titleTap(App& app);
void stepTitle(App& app);
bool titlePlatesLive(const App& app);
struct TitleWins { float logo = 0, strip = 0; CampWin plates{0, 240}; };
TitleWins titleWindows(const App& app);
int timingSelfTest(App& app);
void titleKey(App& app, SDL_Keycode key);
// Quit's question (Esc / Back, the desktop title's Quit: #17, CRO-U #16) - the title's, or over the field
void openQuitAsk(App& app);
bool quitAskOver(const App& app);
void quitAskKey(App& app, SDL_Keycode key);
void quitAskClick(App& app, float px, float py);
void quitAnswer(App& app, bool yes, bool cancelled = false);
void drawQuitAsk(App& app);
float titlePlateY(int i);
void titleClick(App& app, float px, float py);

// field_puzzle.cpp
void showMap(App& app, int index, int forcedMap, int forcedArea);
void showMap(App& app, int index);
bool playerShown(const App& app);
float travelYaw(float dx, float dz); // dir 2000's facing (radians) for a move by (dx, dz)
bool npcActive(const App& app, const cr::FieldNpc& n);
void resetFieldNpcs(App& app);
bool npcVisible(const App& app, size_t index);
void playBgm(App& app, uint32_t v);
void endFieldTasks(App& app);
void enterMap(App& app);
bool performWarp(App& app, const cr::WarpRequest& w, int fromEvent);
const cr::FieldNpc* interactTarget(const App& app);
bool npcExaminable(const App& app, const cr::FieldNpc& n);
bool interact(App& app, bool instant = false);
bool languageUsable(const App& app, int language);
// The text slot the messages are read in: kFanLanguage while the fan translation is chosen, else `language`
int textLanguage(const App& app);
// The Options' language choices: 0..7 the game's languages, 8 the fan translation (English's slot, its text)
int languageChoice(const App& app);
bool choiceUsable(const App& app, int choice);
std::string languageChoiceName(const App& app, int choice);
void setLanguageChoice(App& app, int choice); // (applyLanguage, its art, saved)
// The art a fan translation redrew - the message window's, window_char's names, the titles' - again
// from the right archive (now, where it is on screen; else as it next loads)
void refreshFanArt(App& app);
// The fan translation in translation/ (each game folder's, the profile folder's; `path` first): opened, its text set
bool openFanTranslation(App& app, const std::string& path);
bool cjkTextLanguage(const App& app);
float msgScale(const App& app, float points);
void applyLanguage(App& app);
std::string itemName(const App& app, int item);
void resetTyping(App& app);
void stepMsgWin(App& app);
void stepMsgWin(App::MsgWin& w);
void advanceDialogue(App& app, bool tapped = true);
int pageChars(const std::vector<std::string>& page);
std::vector<std::string> typedPage(const std::vector<std::string>& page, int limit);
const cr::MessageInfo* pageInfo(const App& app);
bool pageTyped(const App& app);
int pauseHold(int frames);
void stepTyping(App& app);
void tapDialogue(App& app);
void answerChoice(App& app, bool yes, bool cancelled = false); // (cancelled: the Vita's × for No - __ComUty_YesNoChoiceProc's SE 3)
void answerWorldChoice(App& app, int pos);
void showMessages(App& app, const std::vector<int>& ids);
bool checkTriggers(App& app, bool instant = false);
void poseWorld(const cr::Skeleton& skel, const std::vector<cr::Action>& actions, const cr::Action* act, float time,
               const cr::MotionBlend& blend, std::vector<cr::Mat4>& world, float loopStart = -1.0f, float loopEnd = -1.0f);
void animate(App& app, LoadedModel& lm, float dt);
void animateModel(App& app, float dt);
void placePlayer(App& app);
void stepPuzzleHud(App& app);
void drawPuzzleBanner(App& app);
int fieldRoute(const App& app);
bool fieldMenuWanted(const App& app);
bool fieldSceneRunning(const App& app);
bool fieldEncountersOff(const App& app);
void stepFieldMenu(App& app);
void fieldButtonPos(const App& app, int k, float& x, float& y);
// The port's own text (platform/ui_text.hpp): its catalogs' folders and, before the settings are read (the
// first start's setup), the language settings.ini names - the system's on a first start; then uiLang's
void startUiText(App& app);
void applyUiLanguage(App& app);
bool fieldButtonShown(const App& app, int k);
void drawFieldMenu(App& app);
bool fieldBarPad(const App& app);
std::vector<int> fieldBarEntries(const App& app);
void toggleFieldMenu(App& app);
bool fieldBarButton(App& app, int b, bool confirm, bool cancel);
void pressFieldButton(App& app, int k);
bool fieldMenuClick(App& app, float px, float py);
void noteWindowAtlas(App& app, const cr::Image& wi);
void easyButtonCentre(const App& app, float& x, float& y);
bool easyButtonShown(const App& app);
bool touchPadDown(App& app, float px, float py);
void touchPadMove(App& app, float px, float py);
void touchPadUp(App& app);
bool touchPadStick(const App& app, float& sx, float& sy, bool& run);
void stepTouchPad(App& app);
void drawTouchPad(App& app);
void openMapScreen(App& app);
void closeMapScreen(App& app);
void stepMapScreen(App& app);
void drawMapScreen(App& app);
int npcEffect(App& app, int id, int npc, bool loop = false);
bool fieldToLogical(const App& app, cr::Vec3 p, float& lx, float& ly);
void logicalToTex2d(const App& app, float lx, float ly, float& tx, float& ty);
namespace puzzle {
const cr::PuzzleStage* stage(const App& app);
bool cleared(const App& app);
int* cellSlot(App& app, int layer, int r, int c);
int objectAt(App& app, int layer, int r, int c);
cr::Vec3 centre(const App& app, int r, int c);
bool cellOf(const App& app, cr::Vec3 p, int& r, int& c);
App::NpcDraw* drawOf(App& app, int npc);
void fade(App& app, int npc, float from, float to, int frames);
void show(App& app, App::Puzzle::Obj& o, bool on);
void place(App& app, App::Puzzle::Obj& o, cr::Vec3 p);
bool allSwitchesOn(App& app);
bool gemsLeft(App& app);
void enter(App& app);
void teleportTo(App& app, int t);
void punish(App& app, int t);
void pkGrab(App& app, int t, float sx = -1e9f, float sy = -1e9f, float fromX = -1e9f, float fromY = -1e9f);
void pkSend(App& app, int dir);
int pkDirection(float dx, float dy); // 1 up, 2 down, 3 left, 4 right
void toughTap(App& app, int t);
bool allCandlesLit(App& app);
void pyroTap(App& app, int t);
void reset(App& app);
bool target(const App& app, const App::Puzzle::Obj& o);
bool inWindow(int type, float dx, float dy);
int pick(App& app, float tx, float ty, float* atX = nullptr, float* atY = nullptr);
void step(App& app);
bool ask(App& app, int k);
int ahead(App& app);
bool click(App& app, float px, float py);
void drag(App& app, float px, float py);
void release(App& app, float px, float py);
void abilityKey(App& app);
void drawFx(App& app, const cr::Mat4& mvp);
} // namespace puzzle
void stepEvents(App& app);
void fieldWalked(App& app, float dist);
void playFootsteps(App& app);
bool same(const cr::Vec3& a, const cr::Vec3& b);
bool same(const cr::Mat4& a, const cr::Mat4& b);
cr::Vec3 lerp(const cr::Vec3& a, const cr::Vec3& b, float k);
float lerpAngle(float a, float b, float k);
cr::FieldWalker shownWalker(const App& app);
float shownPlayerAlpha(const App& app);
void shownCamera(const App& app, cr::Vec3& eye, cr::Vec3& target);
void shownScroll(const App& app, float& x, float& y);
void updatePlayer(App& app, float dt, float camYaw);
cr::Mat4 playerWorld(const cr::FieldWalker& w);
cr::Mat4 npcWorld(const cr::FieldNpc& n);
cr::FieldNpc* findNpc(App& app, int id);
bool actorPos(App& app, int id, cr::Vec3& out);
void setActor(App& app, int id, cr::Vec3 p, const float* yaw, bool keepY);
bool scriptFloor(const App& app, cr::Vec3 p, float r, float& y);
void buildNpcDraws(App& app);
std::vector<cr::WalkBody> walkBodies(const App& app);
void animateNpcs(App& app, float dt);
void drawNpcs(App& app, const cr::Mat4& vp);
void drawLoaded(App& app, const LoadedModel& m, const cr::Mat4& mvp, const cr::Material* override = nullptr, float alpha = 1.0f, float matTime = -1.0f, bool faded = false);
void drawFieldShadows(App& app, const cr::Mat4& vp);

// eff3d (the battle effects section)
// battle.cpp
int partyLevel(const App& app);
std::string sysText(const App& app, int id, const std::string& name = std::string());
int realSlot(const LoadedModel& lm, int slot);
int battleAction(const LoadedModel& lm, int slot);
int battleMaxFrame(App& app, int fighter, int slot);
App::Battle::Actor* battleActor(App& app, int fighter);
float actorDuration(App& app, const App::Battle::Actor& a);
void setBattleCamera(App& app, int id, int actor = 0, bool held = false);
void castCamera(App& app, int kind, int user);
void stepBattleCamera(App& app);
int monsterSize(const App& app, int fighter);
int enemyCameraSlot(const App& app, int fighter);
void cameraForTarget(App& app, int target, bool group, bool cursor = false);
void cameraForTurn(App& app, const cr::BattleTurn& t);
int firstTarget(const cr::BattleTurn& t); // que +0x8e
std::vector<int> turnTargets(const cr::BattleTurn& t);
void hitCamera(App& app, const cr::BattleTurn& t, int target, bool bounce);
bool attackSpot(const App& app, int user, int k, int target, cr::Vec3& out);
int attackSlot(const App& app, const cr::BattleTurn& t, int k, int model, int cls);
void battleVictory(App& app);
LoadedModel* effectModel(App& app, int id);
cr::Vec3 actorPoint(App& app, const App::Battle::Actor& a, int user);
int effectNode(int id); // the table at 0xc7a20: the model node an effect sits on (0 none)
void spawnEffect(App& app, int id, int fighter);
int startEffect(App& app, std::vector<Effect>& list, int id, cr::Vec3 at, bool loop, float scale, float yaw);
void stopEffect(std::vector<Effect>& list, int handle);
void stepEffects(App& app, std::vector<Effect>& list);
void stepEffects(App& app);
const cr::Action* effectMaterialAction(const LoadedModel& lm, const cr::Material* mt);
bool effectUvMotion(const LoadedModel& lm, const cr::Material* mt, float time, float shift[2], float scale[2], int unit = 0);
void drawEffects(App& app, const std::vector<Effect>& list, const cr::Mat4& vp, const cr::Vec3* eye, const cr::Vec3* target);
void drawEffects(App& app, const cr::Mat4& vp, const cr::Vec3& eye, const cr::Vec3& target);
namespace battletalk {
int route(const App& app);
bool on(const App& app);
void rules(App& app);
void first(App& app);
bool end(App& app);
bool tutorial(App& app, int key);
void step(App& app);
} // namespace battletalk
int battleInSound(int g);
void startBattle(App& app, const cr::BattleStart& start, int flags);
void startAnalyze(App& app);          // Analyze's lines (battle.cpp; declared here, not at block scope: MSVC would
void analyzeTap(App& app);            // put a block-scope declaration in the global namespace and fail to link)
void placePair(App& app, bool pair);
void endBattle(App& app, bool won, bool keepMusic = false); // keepMusic: btl_lose's return - the defeat tune plays on
void setBanner(App& app, const std::string& text, int frames = btlui::kBannerFrames);
void battleMenu(App& app, App::Battle::Menu menu);
void battleChooseTop(App& app, int i);
void battleChooseGene(App& app, int ability);
void battleChooseCommand(App& app, int i);
void battleChooseItem(App& app, int item);
void battleChooseTarget(App& app, int fighter);
void battleEscapeAnswer(App& app, bool yes, bool cancelled = false);
void faceFighter(App& app, App::Battle::Actor& a, int target);
void turnActors(App& app);
void turnOver(App::Battle::Actor& a, float want, float frames);
void startQuake(App::Battle::Quake& q, float amp, float from, float to, int frames, bool hold);
void startQuake(App& app, float amp, float from, float to, int frames, bool hold);
void endQuake(App::Battle::Quake& q, float amp, float from, float to, int frames);
void endQuake(App& app, float amp, float from, float to, int frames);
void stepQuake(App::Battle::Quake& q);
void stepQuake(App& app);
namespace btlvoice {
bool on(const App& app);
int speaker(const App& app, int k);
void play(App& app, int k, int a, int b2, int c);
void attack(App& app, const cr::BattleTurn& t);
void command(App& app, int member);
void turn(App& app, int k, int action);
void victory(App& app);
} // namespace btlvoice
void startTurn(App& app);
void showHits(App& app);
void playSlot(App& app, App::Battle::Actor& a, int slot, int then = -1, bool cut = false);
void endIntoIdle(App::Battle::Actor& a);
int hitLabel(int type);
void placePopup(App::Battle& b, int slot, float& x, float& y, float wide);
void rollPartyNumbers(App::Battle& b);
void stepMenuView(App& app);
void startBreakFx(App& app);
bool stepBreakFx(App& app);
void endRound(App& app);
void roundStatuses(App& app);
void battleLost(App& app);
int battleSlideDistance(const App& app);
bool battleMenuReady(const App& app);
void stepBattle(App& app);
void drawBattle(App& app, float dt);
bool battleCursorLit(const App& app);
bool battlePressIn(const App& app, float x, float y, float w, float h);
void resultsTap(App& app);
void resultsSettle(App::Battle::Result& rs);
void battleWon(App& app);
void stepResults(App& app);
void drawBattleHud(App& app, float W, float H);
void battleKey(App& app, SDL_Keycode key);
void battleClick(App& app, float px, float py);
void battlePressDown(App& app, float px, float py); // a touch going down on a battle page (its start)
int geneMpCost(const App& app, int ability);         // a gene's MP in the battle (skill 132 halves it)
void battleTouchStep(App& app);
void battleBack(App& app);
void battleOpenTargets(App& app, int action);

// explore.cpp
int runSelfTest(App& app);
void startNewGame(App& app);
bool bootTitle(App& app); // false: the title's event data didn't load or its script didn't start
int runExplore(App& app, int maxActions);
int runExportModels(App& app, const char* dirArg);
int runExportTextures(App& app, const char* dirArg);
int runCapture(App& app, const char* mapName, const char* outPath);

// main.cpp
bool padField(const App& app);
bool titleTapFront(const App& app);
void padButton(App& app, int b);
bool padLive(App& app);
bool stickPointerWanted(const App& app);
void stickPointerRelease(App& app);
void stickPointerStep(App& app, float dt);
void drawStickPointer(App& app);
void padStep(App& app, float dt);
int pressScreen(const App& app);
void pressRelease(App& app, int screen, float px, float py);
void pressCountStep(App& app, float dt);

} // namespace crapp
