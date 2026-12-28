// Chaos Rings HD reimplementation — entry point.
//
// Bring-up stage: an asset browser over the original dataHD files, which exercises
// the whole pipeline (data discovery, LZW, textures, models, GL, input) on every
// platform before any game logic exists.
//
// Controls:
//   Tab              switch between texture and model browsing
//   Left / Right     previous / next asset (or tap left/right half in texture mode)
//   PgUp / PgDn      jump 10 assets           --model <name>  start at that model
//   Mouse drag       orbit the model          Mouse wheel   zoom
//   U                toggle model up-axis (Y-up / Z-up)
//   F                toggle smooth texture filtering (original: nearest)
//   N / B            next / previous animation (includes the rest pose)
//   Space            confirm on the field; pause / resume in the model viewer
//   - / =            slower / faster
//   W A S D          walk the party leader on a field (Shift: run)
//   P / O            player on/off / next party character (f001-f008)
//   Esc              quit

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <SDL3/SDL_main.h>
#include "app/app.hpp"
#include "platform/atomic_file.hpp"
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace crapp {

// Video settings from the command line (after settings.ini): --original, --resolution WxH (or --width / --height),
// --windowed / --fullscreen / --borderless, --widescreen, --fill-paintings, --render-scale %,
// --msaa n, --no-vsync
void videoArgs(App& app, int argc, char** argv) {
    App::Video& v = app.video;
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* next = i + 1 < argc ? argv[i + 1] : nullptr;
        if (SDL_strcmp(a, "--original") == 0) v = App::Video();
        else if (SDL_strcmp(a, "--resolution") == 0 && next) {
            int w = 0, h = 0;
            if (SDL_sscanf(next, "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) {
                v.width = std::min(w, 3840);
                v.height = std::min(h, 2160);
            }
        } else if (SDL_strcmp(a, "--width") == 0 && next) v.width = std::clamp(SDL_atoi(next), 320, 3840);
        else if (SDL_strcmp(a, "--height") == 0 && next) v.height = std::clamp(SDL_atoi(next), 240, 2160);
        else if (SDL_strcmp(a, "--windowed") == 0) v.display = 0;
        else if (SDL_strcmp(a, "--fullscreen") == 0) v.display = 1;
        else if (SDL_strcmp(a, "--borderless") == 0) v.display = 2;
        else if (SDL_strcmp(a, "--widescreen") == 0) v.widescreen = true;
        else if (SDL_strcmp(a, "--layout") == 0 && i + 1 < argc) // --layout auto | ipad | iphone | android
            v.layout = SDL_strcmp(argv[i + 1], "android") == 0 ? 3 : SDL_strcmp(argv[i + 1], "iphone") == 0 ? 2
                     : SDL_strcmp(argv[i + 1], "ipad") == 0 ? 1 : 0;
        else if (SDL_strcmp(a, "--zoom-paintings") == 0 || SDL_strcmp(a, "--fill-paintings") == 0) v.paintings = 1;
        else if (SDL_strcmp(a, "--render-scale") == 0 && next) v.renderScale = std::clamp(SDL_atoi(next), 25, 400);
        else if (SDL_strcmp(a, "--msaa") == 0 && next) v.msaa = std::clamp(SDL_atoi(next), 1, 8);
        else if (SDL_strcmp(a, "--no-vsync") == 0) v.vsync = false;
        else if (SDL_strcmp(a, "--fps") == 0 && next) v.frameLimit = std::clamp(SDL_atoi(next), 0, 1000); // 0: unlimited
        else if (SDL_strcmp(a, "--upscaler") == 0 && next) // off | fsr | fsr4 | dlss | metalfx
            v.upscaler = SDL_strcmp(next, "fsr") == 0 || SDL_strcmp(next, "fsr3") == 0 ? 1 : SDL_strcmp(next, "dlss") == 0 ? 2
                       : SDL_strcmp(next, "metalfx") == 0 ? 3 : SDL_strcmp(next, "fsr4") == 0 ? 4 : 0;
        else if (SDL_strcmp(a, "--upscale-mode") == 0 && next) { // native | quality | balanced | performance | ultra
            static const char* const kModes[] = {"native", "quality", "balanced", "performance", "ultra"};
            for (int k = 0; k < 5; ++k)
                if (SDL_strcmp(next, kModes[k]) == 0) v.upscaleMode = k;
        } else if (SDL_strcmp(a, "--sharpness") == 0 && next) v.sharpness = std::clamp(SDL_atoi(next), 0, 100);
        else if (SDL_strcmp(a, "--hd-textures") == 0) v.hdTextures = true;
        else if (SDL_strcmp(a, "--smooth-models") == 0 && next) {
            const int l = SDL_atoi(next);
            v.smoothModels = l == 2 || l == 3 ? l : 0;
        }
    }
}

// ---- A controller (the Vita's buttons) ----
// A screen that takes the cursor keys (else, on the field, the stick walks and the arrows would be
// the viewer's own keys)
bool padMenus(const App& app) {
    return app.quitAsk || app.optionsOpen || app.manualOpen || app.scenariosOpen || app.saveScreen.open || app.charSelectOpen || app.campOpen ||
           app.lastBattle.open || (app.shop.open && app.shop.phase != App::Shop::Talk) || app.resumePrompt ||
           (app.mode == Mode::Maps && (app.titleOpen || app.battle.active || app.worldChoiceOpen || app.choiceFlag >= 0)) ||
           app.puzzle.pkState == 1;
}
bool padField(const App& app) { // the field itself, nothing over it
    return app.mode == Mode::Maps && app.havePlayer && !app.titleOpen && !app.booting && !app.runner.running() &&
           app.dialogue.empty() && !app.battle.active && !app.itemWindowOpen && !padMenus(app);
}
// The menu a touch goes down on (the mouse-down's order)
int pressScreen(const App& app) {
    if (quitAskOver(app)) return kPressQuit; // (over everything: Esc / Back's question)
    if (app.saveScreen.open) return kPressSave;
    if (app.charSelectOpen) return kPressCharSelect;
    if (app.campOpen) return kPressCamp;
    if (app.lastBattle.open) return kPressLastBattle;
    if (app.worldChoiceOpen) return kPressWorld;
    if (app.shop.open && app.shop.phase != App::Shop::Talk) return kPressShop;
    if (app.mode == Mode::Maps && app.battle.active) return kPressBattle;
    if (app.resumePrompt) return kPressResume;
    if (app.mode == Mode::Maps && app.titleOpen) return kPressTitle;
    return kPressNone;
}
// A battle's touch held for its menus (the command pages, lists, targets, the escape question:
// __menub_mainPrc's _pad_chk_trg_up_box0 - the lift: drags and swipes from where it went down)
bool battleMenuPress(const App& app) { return !battletalk::on(app) && app.battle.phase == App::Battle::Command; }
// The touch lifting on screen `screen`: its click there (the clicks test their boxes, so a touch slid
// off the control it went down on does nothing - _pad_chk_updw_box's trg)
void pressRelease(App& app, int screen, float px, float py) {
    switch (screen) {
    case kPressSave: saveScreenClick(app, px, py); break;
    case kPressCharSelect: charSelectClick(app, px, py); break;
    case kPressLastBattle: lastBattleClick(app, px, py); break;
    case kPressWorld: worldSelectClick(app, px, py); break;
    case kPressShop: shopClick(app, px, py); break;
    case kPressBattle: // (a talk begun meanwhile turns its pages on a press: _PrcMsg's _pad_chk_trg_down)
        if (!battletalk::on(app)) battleClick(app, px, py);
        break;
    case kPressResume: resumeClick(app, px, py); break;
    case kPressTitle: titleClick(app, px, py); break;
    case kPressChoice: { // an event's Yes / No plates (0x88 x 0x28): __menuu_EventPrc's ComUty_YesNoChoiceProc trg
        float lx, ly, mx, my;
        app.renderer.toLogical(px, py, lx, ly);
        menuPoint(app, lx, ly, mx, my);
        if (mx >= 336 && mx < 472 && my >= 104 && my < 144) answerChoice(app, true);
        else if (mx >= 336 && mx < 472 && my >= 160 && my < 200) answerChoice(app, false);
        break;
    }
    case kPressHistory: // its Back: __menuu_HistoryPrc's ComUty_BackButtonProc(1) trg
        if (historyBackAt(app, px, py)) scenariosBack(app);
        break;
    case kPressOptions: optionsClick(app, px, py); break;
    case kPressMap: closeMapScreen(app); break; // (__menuu_MapPrc 1: the whole screen's box)
    case kPressQuit: quitAskClick(app, px, py); break; // Quit's question: Yes / No
    default: break;
    }
}
// _ComUty_NumCountProc (2.2.0 0x4a040): a touch held on a count's < or > steps it as it goes down, then -
// its counter past 0x14 - one a frame; let go, it starts over (the shop's count, the Camp's seeds)
void pressCountStep(App& app, float dt) {
    int side = 0;
    bool shop = false; // (shopPressIn / campPressIn: nothing held while the finger moves - App::fingerMoved)
    if (app.shop.open && app.shop.phase == App::Shop::Count) {
        shop = true;
        side = shopPressIn(app, true, 336, 60, 36, 31) ? -1 : shopPressIn(app, true, 436, 60, 36, 31) ? 1 : 0;
    } else if (app.campOpen && app.camp.page == App::Camp::Items && app.camp.phase == App::Camp::Ask && !app.camp.list.empty()) {
        const int item = app.camp.list[size_t(std::clamp(app.camp.listCursor, 0, int(app.camp.list.size()) - 1))];
        if (item >= 3 && item <= 6)
            side = campPressIn(app, wideRight(app), 336, 60, 36, 31) ? -1 : campPressIn(app, wideRight(app), 436, 60, 36, 31) ? 1 : 0;
    }
    const SDL_Keycode k = side < 0 ? SDLK_LEFT : SDLK_RIGHT;
    auto stepIt = [&] { if (shop) shopKey(app, k); else campKey(app, k); };
    if (side != app.countHeldSide) { // (held now: a step at once - its counter 0 -> 1)
        app.countHeldSide = side, app.countHeldFrames = 0, app.countClock = 0;
        if (side) stepIt();
        return;
    }
    if (!side) return;
    for (app.countClock += dt; app.countClock >= 1.0f / kFramesPerSecond; app.countClock -= 1.0f / kFramesPerSecond)
        if (++app.countHeldFrames >= 20) stepIt(); // (the counter past 0x14: one a frame)
}
void padKey(App& app, SDL_Keycode key) { // the button as its key, through the same handling
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = key;
    e.key.down = true;
    const bool keep = app.padKeyNow;
    app.padKeyNow = true; // (its Esc never quits)
    SDL_AppEvent(&app, &e);
    app.padKeyNow = keep;
}
// The title's "touch to start" in front, nothing over it (Quit's question there, Esc / Back's: its × is No, not a start's
// Enter that would take Yes - CodeRabbit, PR #20)
bool titleTapFront(const App& app) {
    return app.mode == Mode::Maps && app.titleOpen && app.titleStage == 0 && !app.quitAsk && !app.resumePrompt && !app.resumeNotice &&
           !app.optionsOpen && !app.manualOpen && !app.scenariosOpen && !app.saveScreen.open && !app.charSelectOpen;
}
void padButton(App& app, int b) {
    const bool east = b == SDL_GAMEPAD_BUTTON_EAST, south = b == SDL_GAMEPAD_BUTTON_SOUTH;
    const bool confirm = app.padConfirmEast ? east : south, cancel = app.padConfirmEast ? south : east;
    const bool puzzle = app.puzzle.stage >= 0 && fieldMenuWanted(app) && !fieldSceneRunning(app);
    if (app.vitaLogo.phase) { if (confirm && app.vitaLogo.phase == 2) app.vitaLogo.skip = true; return; }
    if (fieldBarButton(app, b, confirm, cancel)) return;
    const bool face = confirm || cancel || b == SDL_GAMEPAD_BUTTON_WEST || b == SDL_GAMEPAD_BUTTON_NORTH || b == SDL_GAMEPAD_BUTTON_START;
    // a defeat (the Vita's _btl_main 0x513: FUN_8106c116 of □ × ○ △ START) ends on any of them
    if (face && app.mode == Mode::Maps && app.battle.active && app.battle.phase == App::Battle::Lost) {
        app.battle.lostButton = true;
        return;
    }
    // the Vita's title (__menuu_TitlePrc 1: FUN_8100876a, 0xf008 - □ △ ○ × START) starts on any of them
    if (face && titleTapFront(app)) {
        padKey(app, SDLK_RETURN);
        return;
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: if (padMenus(app)) padKey(app, SDLK_UP); return;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: if (padMenus(app)) padKey(app, SDLK_DOWN); return;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: if (padMenus(app)) padKey(app, SDLK_LEFT); return;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: if (padMenus(app)) padKey(app, SDLK_RIGHT); return;
    case SDL_GAMEPAD_BUTTON_NORTH: // △: the menu
        if (app.campOpen) { // (the Vita's Camp reads no △ - __menuu_CampMainPrc 5: ○ and ×; × closes it there)
            if (!fieldBarPad(app)) app.campOpen = false, menuSound(app, se::kCampClose);
        }
        else if (padField(app) && fieldBarPad(app)) { // (the Vita's △, button 0x1000: the bar, as the corner button)
            if (fieldMenuWanted(app) && !fieldSceneRunning(app) && app.fieldMenu.fade > 0) toggleFieldMenu(app);
        } else if (padField(app)) padKey(app, SDLK_K);
        return;
    case SDL_GAMEPAD_BUTTON_WEST: // □: text skipped; in a puzzle room, the ability
        if (padField(app) && puzzle) padKey(app, SDLK_T);
        else if (app.mode == Mode::Maps && app.runner.running() && !app.quitAsk) holdSkip(app, kSkipPad, true); // (up: SDL_EVENT_GAMEPAD_BUTTON_UP)
        return;
    // L / R: a page back / on (Options' arrows), the Camp's and the shop's arrows and counts (ComUty_BackButtonProc
    // mode 2, _ComUty_NumCountProc: 0x100 / 0x200); the field leaves them be (the viewer's map stepping)
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: padKey(app, SDLK_PAGEUP); return;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: padKey(app, SDLK_PAGEDOWN); return;
    case SDL_GAMEPAD_BUTTON_START: // START: a puzzle restarted; elsewhere the Options
        if (puzzle) padKey(app, SDLK_F5);
        else if (padField(app) || app.optionsOpen) padKey(app, SDLK_V);
        return;
    case SDL_GAMEPAD_BUTTON_BACK: // SELECT: a puzzle's help; on the field the corner bar
        if (puzzle) padKey(app, SDLK_F6);
        else if (padField(app)) padKey(app, SDLK_R);
        return;
    default: break;
    }
    if (confirm) padKey(app, SDLK_RETURN);
    else if (cancel && (padMenus(app) || app.mapScreen.open || app.staffRoll.open)) padKey(app, SDLK_ESCAPE); // (not on the field: Esc asks to quit)
}
bool padLive(App& app) {
    if (!app.pad) return false;
    const float lx = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
    const float ly = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f;
    bool held = std::sqrt(lx * lx + ly * ly) >= 0.25f; // (the dead zone)
    for (auto button : {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT})
        held = held || SDL_GetGamepadButton(app.pad, button);
    return app.padHeldOver.live(held);
}
// ---- A puzzle room's touch from a controller ----
// The puzzles are touch play (the Vita release's too: a PS TV puts a pointer on the screen for them).
// Here the right stick moves a pointer in a puzzle room and R3 held is the finger on the glass: a
// press, its slide and its release go through as the mouse's, so every touch the room takes - a
// block lifted and swiped, the ability's button, the panel, the field's pad - works the same.
bool stickPointerWanted(const App& app) {
    return app.pad && app.mode == Mode::Maps && app.puzzle.stage >= 0 && fieldMenuWanted(app) && !fieldSceneRunning(app) &&
           !app.fieldMenu.open;
}
void stickPointerEvent(App& app, Uint32 type) {
    App::StickPointer& p = app.stickPointer;
    SDL_Event e{};
    e.type = type;
    if (type == SDL_EVENT_MOUSE_MOTION) e.motion.x = p.x, e.motion.y = p.y, e.motion.state = p.down ? SDL_BUTTON_LMASK : 0;
    else e.button.x = p.x, e.button.y = p.y, e.button.button = SDL_BUTTON_LEFT, e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    SDL_AppEvent(&app, &e);
}
void stickPointerRelease(App& app) { // the room left or covered: a finger still down lifts, the pointer goes
    App::StickPointer& p = app.stickPointer;
    if (p.down) p.down = false, stickPointerEvent(app, SDL_EVENT_MOUSE_BUTTON_UP);
    p.shown = false;
}
void stickPointerButton(App& app, bool down) { // R3
    App::StickPointer& p = app.stickPointer;
    if (down) {
        if (!stickPointerWanted(app) || p.down) return;
        if (!p.shown || p.stage != app.puzzle.stage) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            if (p.stage != app.puzzle.stage) p.x = float(ww) / 2, p.y = float(wh) / 2;
            p.stage = app.puzzle.stage, p.shown = true;
        }
        p.down = true;
        stickPointerEvent(app, SDL_EVENT_MOUSE_BUTTON_DOWN);
    } else if (p.down) {
        p.down = false;
        stickPointerEvent(app, SDL_EVENT_MOUSE_BUTTON_UP);
    }
}
// Each frame: the stick moves the pointer (a dead zone of a quarter; all the way over, the window's
// height a second, gentler near the middle), the move sent as the mouse's
void stickPointerStep(App& app, float dt) {
    App::StickPointer& p = app.stickPointer;
    if (!stickPointerWanted(app)) {
        if (p.shown || p.down) stickPointerRelease(app);
        return;
    }
    const float sx = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTX)) / 32767.0f;
    const float sy = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_RIGHTY)) / 32767.0f;
    const float mag = std::sqrt(sx * sx + sy * sy);
    if (mag < 0.25f) return;
    int ww = 0, wh = 0;
    SDL_GetWindowSize(app.window, &ww, &wh);
    if (p.stage != app.puzzle.stage) p.x = float(ww) / 2, p.y = float(wh) / 2, p.stage = app.puzzle.stage;
    p.shown = true;
    const float k = (mag - 0.25f) / 0.75f, speed = float(wh) * std::min(1.0f, k) * std::min(1.0f, k) * std::min(dt, 0.1f) / mag;
    p.x = std::clamp(p.x + sx * speed, 0.0f, float(std::max(ww - 1, 0)));
    p.y = std::clamp(p.y + sy * speed, 0.0f, float(std::max(wh - 1, 0)));
    stickPointerEvent(app, SDL_EVENT_MOUSE_MOTION);
}
// The pointer: a small cyan cross, ringed dark, a size of its own whatever the screen
void drawStickPointer(App& app) {
    const App::StickPointer& p = app.stickPointer;
    if (!p.shown || !stickPointerWanted(app)) return;
    cr::Renderer& r = app.renderer;
    int ww = 0, wh = 0;
    SDL_GetWindowSize(app.window, &ww, &wh);
    float lx, ly;
    r.toLogical(p.x * (ww > 0 ? float(r.frameWidth()) / float(ww) : 1.0f), p.y * (wh > 0 ? float(r.frameHeight()) / float(wh) : 1.0f), lx, ly);
    r.setOrigin(0);
    const float a = p.down ? 1.0f : 0.85f, arm = p.down ? 13.0f : 16.0f;
    r.fillRect(lx - arm - 2, ly - 4, 2 * arm + 4, 8, 0.02f, 0.06f, 0.1f, 0.8f * a);
    r.fillRect(lx - 4, ly - arm - 2, 8, 2 * arm + 4, 0.02f, 0.06f, 0.1f, 0.8f * a);
    r.fillRect(lx - arm, ly - 2, 2 * arm, 4, 0.3f, 0.95f, 1.0f, a);
    r.fillRect(lx - 2, ly - arm, 4, 2 * arm, 0.3f, 0.95f, 1.0f, a);
}

// The scroll list in focus (MuScrList: the only menus whose held direction repeats on the Vita -
// FUN_81008500(6, 3) from its pad handler FUN_8105880a): its cursor and length; false for anything else
bool padListFocus(const App& app, int& cur, int& n) {
    const App::Battle& b = app.battle;
    if (app.mode == Mode::Maps && b.active) {
        if (b.menu != App::Battle::Genes && b.menu != App::Battle::Items) return false;
        cur = b.pick, n = int(b.picks.size());
        return true;
    }
    if (app.campOpen) { // (the Items list, the equipment slots and lists, the plates' entries, the Status lists)
        if (app.camp.notice || !campScrollable(app)) return false;
        cur = campFocus(app), n = campScrollCount(app);
        return true;
    }
    if (app.shop.open && app.shop.phase == App::Shop::List) { cur = app.shop.listCursor, n = int(app.shop.list.size()); return true; }
    if (app.lastBattle.open && app.lastBattle.state == 3) { cur = app.lastBattle.cursor, n = int(app.lastBattle.pairs.size()); return true; }
    if (app.mode == Mode::Maps && app.worldChoiceOpen) {
        const App::WorldSelect& ws = app.worldSelect;
        if (ws.state == 1) { cur = ws.cursor, n = int(ws.worlds.size()); return true; }
        if (ws.state == 6) { cur = ws.levelCursor, n = ws.levels; return true; }
        return false;
    }
    if (app.manualOpen && app.manualMsg.state == 0) { cur = app.manualCursor, n = int(manualTopics(app).size()); return true; }
    return false;
}

void padStep(App& app, float dt) {
    // The Vita's field bar open (__menuf_mainPrc): the stick moves its cursor as the D-pad does, a step
    // a push (the reader, FUN_8106bafc, turns an axis past 0.5 into a D-pad press - its trg bits, +0x30;
    // the bar has no repeat)
    if (app.pad && fieldBarPad(app) && app.fieldMenu.open && !padMenus(app)) {
        const float bx = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
        const float by = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f;
        int dir = -1;
        if (std::max(std::fabs(bx), std::fabs(by)) > 0.5f)
            dir = std::fabs(by) >= std::fabs(bx) ? (by < 0 ? 0 : 1) : (bx < 0 ? 2 : 3);
        static const int kBarDir[4] = {SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
                                       SDL_GAMEPAD_BUTTON_DPAD_RIGHT};
        if (dir != app.padHeld) {
            app.padHeld = dir, app.padHeldFor = 0;
            if (dir >= 0) fieldBarButton(app, kBarDir[dir], false, false);
        }
        return;
    }
    if (!padLive(app) || !padMenus(app)) { app.padHeld = -1, app.padCountDir = 0; return; }
    // Scenarios (the Vita's HistoryPrc 1, 59945-59963): the chart pans while held - the stick (each axis zeroed under
    // 0.2549, FUN_8106bafc) x 4 a frame, else the D-pad 4 a frame - clamped as a drag is
    if (app.scenariosOpen) {
        if (app.scenariosOut) return;
        auto axis = [&](SDL_GamepadAxis a) {
            const float v = float(SDL_GetGamepadAxis(app.pad, a)) / 32767.0f;
            return std::fabs(v) < 0.2549f ? 0.0f : std::clamp(v, -1.0f, 1.0f);
        };
        float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
        if (x == 0 && y == 0) {
            x = float(SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) - float(SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT));
            y = float(SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) - float(SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_UP));
        }
        const float frames = dt * kFramesPerSecond;
        if (x != 0) scenariosScrollSideways(app, -x * 4 * frames);
        if (y != 0) scenariosScrollBy(app, -y * 4 * frames);
        app.padHeld = -1;
        return;
    }
    // A count (the shop's, the Camp's seeds - _ComUty_NumCountProc, FUN_8105199e): L / R held change it
    // a step a press, then - its counter past 0x14 - one a frame (left / right the same here)
    {
        bool count = app.shop.open && app.shop.phase == App::Shop::Count;
        if (app.campOpen && app.camp.page == App::Camp::Items && app.camp.phase == App::Camp::Ask && !app.camp.list.empty()) {
            const int item = app.camp.list[size_t(std::clamp(app.camp.listCursor, 0, int(app.camp.list.size()) - 1))];
            count = item >= 3 && item <= 6;
        }
        int cd = 0;
        if (count) {
            if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) cd = -1;
            else if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) || SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) cd = 1;
        }
        if (cd != app.padCountDir) app.padCountDir = cd, app.padCountFor = 0; // (the press itself came as its button)
        else if (cd) {
            constexpr float kFrame = 1.0f / kFramesPerSecond;
            const float before = app.padCountFor;
            app.padCountFor += dt;
            if (app.padCountFor >= 20 * kFrame && std::floor((app.padCountFor - 20 * kFrame) / kFrame) != std::floor((before - 20 * kFrame) / kFrame))
                padKey(app, cd < 0 ? SDLK_LEFT : SDLK_RIGHT);
        }
    }
    const float lx = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
    const float ly = float(SDL_GetGamepadAxis(app.pad, SDL_GAMEPAD_AXIS_LEFTY)) / 32767.0f;
    int dir = -1;
    if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_UP)) dir = 0;
    else if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) dir = 1;
    else if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) dir = 2;
    else if (SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) dir = 3;
    const bool fromPad = dir >= 0;
    if (!fromPad && std::max(std::fabs(lx), std::fabs(ly)) > 0.5f) // (the Vita's reader, FUN_8106bafc: past half, a direction)
        dir = std::fabs(ly) >= std::fabs(lx) ? (ly < 0 ? 0 : 1) : (lx < 0 ? 2 : 3);
    static const SDL_Keycode kDir[4] = {SDLK_UP, SDLK_DOWN, SDLK_LEFT, SDLK_RIGHT};
    if (dir != app.padHeld) {
        app.padHeld = dir, app.padHeldFor = 0;
        if (dir >= 0 && !fromPad) padKey(app, kDir[dir]); // (the D-pad's first press came as its button event)
        return;
    }
    if (dir < 0) return;
    // Held: only a scroll list's up / down repeat (FUN_81008500(6, 3): after 6 frames, then every 3 -
    // 0.30 / 0.15 s), and a repeat stops at the list's end (FUN_8105880a: only a fresh press wraps)
    int cur = 0, n = 0;
    if (dir > 1 || !padListFocus(app, cur, n)) return;
    const float before = app.padHeldFor;
    app.padHeldFor += dt;
    if (app.padHeldFor >= 0.30f && std::floor((app.padHeldFor - 0.30f) / 0.15f) != std::floor((before - 0.30f) / 0.15f) &&
        (dir == 0 ? cur > 0 : cur < n - 1))
        padKey(app, kDir[dir]);
}

// Called only on the game thread. Lifecycle-thread notifications merely set inputCancel.
void consumeInputCancel(App& app) {
    if (SDL_GetCurrentThreadID() != app.gameThread || !app.inputCancel.consume()) return;
    dropHeldInput(app);
    app.padHeld = -1, app.padHeldFor = 0;
    app.padHeldOver.cancel();
    app.fingers = App::Fingers();
}

// SDL's mobile callbacks may arrive off-thread. Rebuild GL objects only on
// the game thread, before another input event can upload or draw anything.
bool consumeGraphicsReset(App& app) {
    if (SDL_GetCurrentThreadID() != app.gameThread || !app.graphicsReset.exchange(false)) return true;
    if (app.renderer.restoreAfterContextLoss()) return true;
    SDL_LogError(SDL_LOG_CATEGORY_RENDER, "Unable to restore the OpenGL context");
    return false;
}

} // namespace crapp

using namespace crapp;

// The game as the setup (platform/setup.hpp) knows it: the first start's on a PC, a Vita dump copied
// into vita/ on any start
// The desktop builds' log file (a WIN32 GUI build has no console, nor has a double-click launch elsewhere): SDL's log
// teed into chaosrings.log in the profile folder (cr::saveDir), the previous start's kept as chaosrings.prev.log; not
// for the tests, captures or exports (their output is their own). Chains to the output function before it.
// iOS's too: into the app's Documents (the game folder, seen in the Files app and over USB) - no console there. Android's
// too, into its game folder (Android/data/local.preservation.chaosrings/files/, seen in a file manager and over USB):
// logcat needs a computer and adb, and a start that shows nothing (CR1-U #10's black screen) left the player no log
static FILE* gLogFile = nullptr;
static SDL_LogOutputFunction gLogNext = nullptr;
static void* gLogNextData = nullptr;
static void logTee(void* data, int category, SDL_LogPriority priority, const char* message) {
    if (gLogFile) {
        static const char* const kLevel[] = {"", "TRACE", "VERBOSE", "DEBUG", "INFO", "WARN", "ERROR", "CRITICAL"};
        const int lv = int(priority);
        std::fprintf(gLogFile, "%s%s%s\n", lv > 4 && lv < 8 ? kLevel[lv] : "", lv > 4 && lv < 8 ? ": " : "", message);
        std::fflush(gLogFile);
    }
    if (gLogNext) gLogNext(gLogNextData, category, priority, message);
    (void)data;
}
static void startLogFile(int argc, char** argv) {
    if (gLogFile) return; // (a start run again - after the setup, Look again -: the same log)
    for (int i = 1; i < argc; ++i)
        for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
            if (SDL_strcmp(argv[i], f) == 0) return;
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    const std::vector<std::string> g = cr::gameFolders();
    const std::string dir = g.empty() ? cr::saveDir() : g.front();
#else
    const std::string dir = cr::saveDir();
#endif
    const std::string log = dir + "chaosrings.log", prev = dir + "chaosrings.prev.log";
    std::remove(prev.c_str());
    std::rename(log.c_str(), prev.c_str());
    gLogFile = std::fopen(log.c_str(), "w");
    if (!gLogFile) return;
    SDL_GetLogOutputFunction(&gLogNext, &gLogNextData);
    SDL_SetLogOutputFunction(logTee, nullptr);
}

static cr::SetupGame crSetupGame() {
    cr::SetupGame setup;
    setup.title = "Chaos Rings", setup.port = "CR1:U", setup.vitaId = "PCSG00497", setup.trilogyDir = "CR1";
    setup.trilogyAddon = "DIESEL1000ADDCON"; // (the Prequel Trilogy keeps the game's data in its add-on)
    setup.obbHint = "main.100.com.square_enix.chaosrings.googleplay.obb";
    setup.package = "com.square_enix.chaosrings.googleplay";
    setup.iosApps = {"ChaosRingsHD.app", "ChaosRings.app"}; // (the iPad's, the iPhone's)
    setup.iosOk = [](const std::string& p) {
        const char* args[] = {"chaosrings", "--data", p.c_str()};
        return !cr::findDataDir(3, const_cast<char**>(args)).empty();
    };
    setup.androidOk = [](const std::string& p) {
        cr::ObbArchive probe;
        return findAndroid(p, probe, nullptr);
    };
    setup.vitaOk = [](const std::string& p) {
        for (const char* rel : {"CR1/resources/cr1.psarc", "resources/cr1.psarc", "cr1.psarc"})
            if (SDL_GetPathInfo((p + rel).c_str(), nullptr)) return true;
        return false;
    };
    // A fan translation (the Russian one: a rePatch PCSG00497/ with the whole cr1.psarc, its English
    // text replaced): a language of its own beside the release's (openFanTranslation), never asked
    // for in the setup - a .7z / .rar / .zip dropped into translation/ unpacked there (translation/ru/)
    // (or the translated files themselves, loose: sys.evt and the areas' .evt - CRO-U #11)
    static const char* const kFanFiles[] = {"CR1/resources/cr1.psarc", "resources/cr1.psarc", "cr1.psarc", "sys.evt",
                                           "CR1/resources/sys.evt", "resources/sys.evt"};
    setup.patchOk = [](const std::string& p) {
        for (const char* rel : kFanFiles)
            if (SDL_GetPathInfo((p + rel).c_str(), nullptr)) return true;
        return false;
    };
    setup.untranslated = [](const std::string&) { return false; };
    setup.patchName = [](const std::string& p) {
        for (const char* rel : kFanFiles) {
            std::vector<uint8_t> sys;
            if (SDL_strstr(rel, ".psarc")) {
                cr::PsarcArchive a;
                if (!a.open(p + rel) || !a.read("sys.evt", sys)) continue;
            } else if (!cr::readFile(p + rel, sys)) continue;
            return std::string(cr::fanLanguageName(sys) == "Russian" ? "ru" : "");
        }
        return std::string();
    };
    return setup;
}

// --game <copy> (or --game=<copy>): the player's copy given - any one the first start's setup takes
// (cr::importCopy) -, put in place in the game folder before the start finds it, once: prepared.txt
// there names what it came from, so a start again with the same copy goes straight on. With
// --prepare, RecompLauncher's setup step: that alone, without a window or a question, its progress
// as `progress <0-1> <text>` lines on stdout, exit 0 set up (or already), else 1 with the reason
// last (`wrong-input game ...` when it isn't a copy of the game). Under RecompLauncher the game
// folder is its data folder's game/ (cr::gameFolders)
static const char* gameArg(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (SDL_strncmp(argv[i], "--game=", 7) == 0) return argv[i] + 7;
        if (SDL_strcmp(argv[i], "--game") == 0 && i + 1 < argc) return argv[i + 1];
    }
    return nullptr;
}

namespace {
// one setup at a time in a game folder: its prepare.lock (platform/setup.hpp)
using PrepareLock = cr::FileLock;

// a Vita copy of this game in a game folder's vita/ - not the Prequel Trilogy's PCSG00457/ alone, the other ports' games
// in it (CRO-U's, CR2-U's, CR3-U's: one game folder, an AppImage's, /Applications)
bool vitaInPlace() {
    const cr::SetupGame g = crSetupGame();
    for (const std::string& f : cr::gameFolders())
        if (cr::vitaHoldsCopy(g, f)) return true;
    return false;
}

// what a copy is, as prepared.txt keeps it: its path, and a file's size and time - a folder's, what is in it at the top
// (each one's name, size and time: other contents put at the same path are another copy, set up again) - not the
// setup's own there (the game folder picked: its prepared.txt, rewritten after this is read, prepare.lock, the picks
// copied in - .cr1.picked/, any port's .<tag>.picked/, an earlier build's .picked/ -, replaceFile's .cr-save-*; a vita/
// picked: the trilogy's PCSG00457.lock), or the same copy would never match again
std::string copyIdentity(const std::string& copy) {
    namespace fs = std::filesystem;
    SDL_PathInfo info{};
    if (!SDL_GetPathInfo(copy.c_str(), &info)) return {};
    std::string id = "copy=" + copy + "\n";
    if (info.type == SDL_PATHTYPE_FILE) id += "size=" + std::to_string(info.size) + "\nmodified=" + std::to_string(info.modify_time) + "\n";
    else if (info.type == SDL_PATHTYPE_DIRECTORY) {
        std::vector<std::string> rows;
        std::error_code ec;
        for (fs::directory_iterator it(fs::u8path(copy), ec), end; !ec && it != end; it.increment(ec)) {
            SDL_PathInfo e{};
            const std::string name = it->path().filename().u8string();
            const bool picks = name.size() >= 7 && name[0] == '.' && name.compare(name.size() - 7, 7, ".picked") == 0;
            if (name == "prepared.txt" || name == "prepare.lock" || name == "PCSG00457.lock" || picks || name.compare(0, 9, ".cr-save-") == 0)
                continue;
            if (SDL_GetPathInfo(it->path().u8string().c_str(), &e))
                rows.push_back("entry=" + it->path().filename().u8string() + " " + std::to_string(e.size) + " " + std::to_string(e.modify_time) + "\n");
        }
        std::sort(rows.begin(), rows.end()); // (the system's listing order isn't kept)
        for (const std::string& r : rows) id += r;
    }
    return id;
}

// 1 put in place now, 0 there already, -1 not (`why`; `notACopy` it isn't a copy of the game), -2 no copy given and
// none set up
int setUpCopy(const char* copy, bool locked, std::string& why, bool& notACopy, const std::function<void(const std::string&, double)>& progress) {
    namespace fs = std::filesystem;
    notACopy = false;
    const std::vector<std::string> g = cr::gameFolders();
    if (g.empty()) return why = "No game folder to set the copy up in.", -1;
    const std::string folder = g.front();
    std::error_code ec;
    fs::create_directories(fs::u8path(folder), ec);
    std::unique_ptr<PrepareLock> lock;
    if (locked) {
        lock = std::make_unique<PrepareLock>(folder + "prepare.lock");
        if (!lock->held) return why = "Another setup of the game is running. Let it finish, then try again.", -1;
        // (a run cut short - cancelled, the PC turned off -: put right, as on any start - this port's leftovers alone: the
        // game folder can be the other ports' too, platform/setup.hpp's names)
        cr::sweepLeftovers(crSetupGame(), folder);
    }
    const std::string doneFile = folder + "prepared.txt";
    std::string was;
    if (char* text = static_cast<char*>(SDL_LoadFile(doneFile.c_str(), nullptr))) was = text, SDL_free(text);
    const char* noArgs[] = {"chaosrings"};
    const bool inPlace = !cr::findDataDir(1, const_cast<char**>(noArgs)).empty() || vitaInPlace() || !cr::releaseFolders("android").empty();
    const std::string identity = copy ? copyIdentity(copy) : std::string();
    std::string error;
    if (!was.empty() && inPlace && (!copy || was == identity)) return 0;
    // (a folder set up by an earlier version: its marker the path alone - the same folder, taken as set up, the
    // marker brought up to date rather than the copy imported again)
    if (!was.empty() && inPlace && copy && !identity.empty() && was == "copy=" + std::string(copy) + "\n" && was != identity) { // (a copy gone: not, importCopy says so - the marker kept)
        if (!crstorage::replaceFile(doneFile, identity, &error)) SDL_Log("setup: %s: %s", doneFile.c_str(), error.c_str());
        return 0;
    }
    if (!copy) return why = "Your copy of Chaos Rings isn't set up yet. Choose it again.", -2;
    // (prepared.txt marked pending till this run's is written: the setup may replace the copy it names, and a run cut
    // short - a Cancel, exit 3 at once; the PC turned off - leaves a marker that names no copy. A start without a copy
    // given still goes on with what is in place - inPlace -, not asks for it again; a copy given is set up again, never
    // taken for set up by an earlier one's marker)
    static const std::string kPending = "pending\n";
    const bool pending = was.compare(0, kPending.size(), kPending) == 0;
    if (!was.empty() && !pending && !crstorage::replaceFile(doneFile, kPending + was, &error) && !SDL_RemovePath(doneFile.c_str()))
        return why = doneFile + " couldn't be written (" + error + "). Make sure the game folder can be written, then try again.", -1;
    if (progress) progress("Checking your copy ...", 0); // (before the setup's steps: a start's window opens here)
    cr::SetupResult got;
    if (!cr::importCopy(crSetupGame(), copy, folder, got, why, notACopy, progress)) {
        // (a failed pick - not a copy, a broken archive - puts nothing in place: what was set up before is left set up,
        // its marker as it was, when it still is)
        const bool still = !cr::findDataDir(1, const_cast<char**>(noArgs)).empty() || vitaInPlace() || !cr::releaseFolders("android").empty();
        if (!was.empty() && !pending && still && crstorage::replaceFile(doneFile, was, &error)) return -1;
        if (!was.empty() && !(pending && still)) SDL_RemovePath(doneFile.c_str());
        return -1;
    }
    // (the copy as it was read before the setup - a source changed meanwhile is another copy -; but a pick inside the
    // game folder gains what was unpacked there: as the setup left it, so the same pick again matches)
    const bool inside = [&] {
        std::string c = copy, f = folder;
        while (c.size() > 1 && (c.back() == '/' || c.back() == '\\')) c.pop_back();
        while (f.size() > 1 && (f.back() == '/' || f.back() == '\\')) f.pop_back();
        std::error_code e1, e2;
        const fs::path rel = fs::weakly_canonical(fs::u8path(c), e1).lexically_relative(fs::weakly_canonical(fs::u8path(f), e2));
        return !e1 && !e2 && !rel.empty() && rel.begin()->u8string() != "..";
    }();
    const std::string after = inside ? copyIdentity(copy) : identity;
    if (!crstorage::replaceFile(doneFile, after.empty() ? identity : after, &error)) { // (put in place, but not recorded: not reported set up)
        SDL_Log("setup: %s: %s", doneFile.c_str(), error.c_str());
        SDL_RemovePath(doneFile.c_str()); // (the earlier copy's marker no longer names what is there)
        return why = "Your copy was put in place, but " + doneFile + " couldn't be written (" + error + "). Make sure the game folder can be written, then try again.", -1;
    }
    SDL_Log("setup: from %s - iOS %s, Android %s, Vita %s", copy, got.ios.c_str(), got.android.c_str(), got.vita.c_str());
    return 1;
}

// A start's setup writing - a setup cut short put right, the files dropped into ios/, android/, vita/ and translation/
// unpacked, the first start's setup - under one lock, held from the first till the last (startLock, then
// releaseStartLock): the game folder's prepare.lock (--prepare's, a launcher's, as setUpCopy takes it), else - a game
// folder that can't hold one (a system install: the first start's setup copies into the user folder) - the user
// folder's. Not two runs writing at once - nor one's recovery taking the other's work in course (its .cr1.part, its
// android/.cr1.replacing) for one cut short. Null: another run holds it - nothing of the kind written this start
std::unique_ptr<PrepareLock>& startLockHeld() {
    static std::unique_ptr<PrepareLock> lock;
    return lock;
}
std::string& startLockFolder() { // (the folder whose prepare.lock startLock holds)
    static std::string folder;
    return folder;
}
const PrepareLock* startLock() {
    std::unique_ptr<PrepareLock>& lock = startLockHeld();
    if (!lock) { // (once a start: one not had is not tried again till releaseStartLock)
        const std::vector<std::string> g = cr::gameFolders();
        std::string folder = g.empty() ? cr::saveDir() : g.front();
        lock = std::make_unique<PrepareLock>(folder + "prepare.lock");
        if (!lock->held && !lock->busy && folder != cr::saveDir()) folder = cr::saveDir(), lock = std::make_unique<PrepareLock>(folder + "prepare.lock");
        startLockFolder() = folder;
        if (!lock->held)
            SDL_Log("setup: prepare.lock not held (%s) - nothing set up, unpacked or put right this start",
                    lock->busy ? "another setup of the game is under way" : "neither the game folder nor the user folder can be written");
    }
    return lock->held ? lock.get() : nullptr;
}
// a folder as one key, however it is written (a trailing separator, a link to it): two of its locks in one run would
// take each other for another run's
std::string folderKey(std::string f) {
    while (f.size() > 1 && (f.back() == '/' || f.back() == '\\')) f.pop_back();
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::weakly_canonical(std::filesystem::u8path(f), ec);
    return ec ? f : p.u8string();
}
std::map<std::string, std::unique_ptr<PrepareLock>>& rootLocksHeld() {
    static std::map<std::string, std::unique_ptr<PrepareLock>> locks;
    return locks;
}
// A start's writing in a folder other than startLock's - a cut-short setup put right there, a file dropped there
// unpacked, the first start's setup falling back on the user folder - under that folder's own prepare.lock too: that
// folder (the working directory, the user folder) may be another run's first, its --prepare under way in it, which the
// start lock - this run's first folder's - doesn't keep out. Held from then till releaseStartLock; false: startLock not
// held, another run's setup in that folder (busy), or a folder that can't hold one - nothing written there this start.
// `kind`: only where the folder has one (ios/, android/, vita/, translation/) - no lock file left where the game never
// writes (a working directory)
bool rootLocked(const std::string& root, const char* kind = nullptr) {
    if (!startLock()) return false;
    const std::string key = folderKey(root);
    if (key == folderKey(startLockFolder())) return true;
    if (kind) {
        SDL_PathInfo info{};
        if (!SDL_GetPathInfo((root + kind).c_str(), &info) || info.type != SDL_PATHTYPE_DIRECTORY) return false;
    }
    std::unique_ptr<PrepareLock>& lock = rootLocksHeld()[key];
    if (!lock) { // (once a start, as startLock)
        lock = std::make_unique<PrepareLock>(root + "prepare.lock");
        if (!lock->held)
            SDL_Log("setup: %sprepare.lock not held (%s) - nothing set up, unpacked or put right there this start", root.c_str(),
                    lock->busy ? "another setup of the game is under way there" : "it can't be written");
    }
    return lock->held;
}
void releaseStartLock() { rootLocksHeld().clear(), startLockHeld().reset(); }

// a setup cut short put right (cr::sweepLeftovers) in each place a setup writes - the game folders, the user folder the
// first start's falls back on -, where there is something to, before the copy is looked for. Under startLock(), and each
// folder under its own lock as well (rootLocked: one another run's setup is under way in left as it is)
void putRightCutShort() {
    std::vector<std::string> roots = cr::gameFolders();
    if (roots.empty()) return;
    if (std::find(roots.begin(), roots.end(), cr::saveDir()) == roots.end()) roots.push_back(cr::saveDir());
    for (const std::string& r : roots)
        if (cr::setupCutShort(crSetupGame(), r) && rootLocked(r)) SDL_Log("setup: a setup cut short in %s put right", r.c_str()), cr::sweepLeftovers(crSetupGame(), r);
}

// (a launcher's Cancel - SIGINT / SIGTERM - during the setup: exit 3. The lock goes with the process, and the
// cut-short run's .cr1.part folders are cleared at the next)
extern "C" void prepareCancelled(int) { std::_Exit(3); }

SDL_AppResult runPrepare(const char* copy) {
    std::signal(SIGINT, prepareCancelled);
    std::signal(SIGTERM, prepareCancelled);
    auto say = [](double f, const std::string& text) {
        std::printf("progress %.3f %s\n", f, text.c_str());
        std::fflush(stdout);
    };
    say(0, copy ? "Setting up your copy" : "Checking the game");
    std::string why;
    bool notACopy = false;
    const int got = setUpCopy(copy, true, why, notACopy, [&](const std::string& what, double f) { say(f, what); });
    if (got >= 0) {
        say(1, got ? "Your copy is set up" : "Already set up");
        return SDL_APP_SUCCESS;
    }
    std::printf("%s%s\n", notACopy ? "wrong-input game " : "", why.c_str());
    std::fflush(stdout);
    if (notACopy || got == -2) std::exit(2); // (bad arguments: a pick that isn't a copy, or none with nothing set up)
    return SDL_APP_FAILURE; // (1: the setup failed, or another holds the lock)
}
} // namespace

// --help: every flag a player (or a launcher) may give
static void printHelp() {
    std::printf(
        "Chaos Rings (CR1:U) - a reimplementation that plays your own copy of Chaos Rings.\n"
        "\n"
        "Usage: chaosrings [flags]\n"
        "With no flags the game starts; its first start asks for your copy and sets it up.\n"
        "\n"
        "Your copy:\n"
        "  --game <copy>            set up this copy first, once (the iOS .ipa or .app, a Vita dump packed or as a\n"
        "                           folder, or the Android release's APK + OBB or their folder), then start\n"
        "  --prepare [--game <copy>]  set the copy up without a window and exit (for launchers): `progress <0-1>\n"
        "                           <text>` lines; exit 0 set up (or already), 1 failed (or another setup is running),\n"
        "                           2 bad arguments (no copy and none set up, or not a copy of the game), 3 cancelled\n"
        "  --data <folder>          the iOS release's data folder (the one holding sys.evt)\n"
        "  --vita <folder|cr1.psarc|none>   the Vita release (PCSG00497) as a source of assets\n"
        "  --android <folder>       the Android release's files (its APK and OBB)\n"
        "  --translation <folder>   a fan translation's files, a language of its own\n"
        "\n"
        "Where saves, settings.ini and the log go:\n"
        "  (default)                user/ beside the program; where that can't be written (a system install, the\n"
        "                           AppImage), the per-user folder. A first portable start copies the saves and\n"
        "                           settings of an earlier per-user install (they stay there too)\n"
        "  --portable               user/ beside the program (the AppImage's: beside the .AppImage)\n"
        "  --per-user               the per-user folder (%s)\n"
        "  --user-dir <folder>      that folder\n"
        "  (RECOMPLAUNCHER_DATA, set by RecompLauncher, wins over these)\n"
        "\n"
        "Window and picture (they apply to this run; Options keeps its own):\n"
        "  --windowed | --fullscreen | --borderless\n"
        "  --resolution <W>x<H>     the window's size (or --width <px> --height <px>)\n"
        "  --widescreen             wide, not 4:3\n"
        "  --layout auto|ipad|iphone|android\n"
        "  --fill-paintings         painted rooms zoomed to fill a wide screen\n"
        "  --fps <n>                frames drawn a second at most (0: as many as the display takes)\n"
        "  --no-vsync\n"
        "  --renderer vulkan|gl\n"
        "  --render-scale <25-400>  --msaa <1-8>  --sharpness <0-100>\n"
        "  --upscaler off|fsr|fsr4|dlss|metalfx   --upscale-mode native|quality|balanced|performance|ultra\n"
        "  --hd-textures            --smooth-models 0|2|3\n"
        "  --original               the original's picture (every video setting as it was)\n"
        "\n"
        "Game:\n"
        "  --language <0-8>         text: 0 Japanese, 1 English, 2 French, 3 German, 4 Spanish, 5 Simplified\n"
        "                           Chinese, 6 Traditional Chinese, 7 Korean, 8 the fan translation\n"
        "  --field-speed <1-5>      --battle-speed <1-5>\n"
        "  --no-environment-effects\n"
        "  --set <key>=<value>      any settings.ini setting for this run (repeatable), e.g. --set pad_confirm=south\n"
        "\n"
        "  --help                   this list\n"
        "\n"
        "Developer flags (viewers, captures, the self-test: --viewer, --map, --model, --capture, --selftest,\n"
        "--explore, --export-textures, --export-models and others) are described in docs/ENGINE.md; with them the\n"
        "per-user folder is used unless --user-dir or --portable is given.\n",
        cr::peekPerUserDir().c_str());
}

static bool gPrepare = false; // --prepare, as readCommandLine read it (not a value of another flag's: --user-dir --prepare)
// The command line read before anything is written: --help, where the user folder is, --set. -1 to go on,
// else the exit code (0 --help, 2 bad arguments)
static int readCommandLine(int argc, char** argv) {
    bool prepare = false, developer = false;
    int choices = 0;
    cr::UserDirChoice choice = cr::UserDirChoice::Auto;
    std::string dir, bad;
    for (int i = 1; i < argc && bad.empty(); ++i) {
        const char* a = argv[i];
        if (SDL_strcmp(a, "--help") == 0 || SDL_strcmp(a, "-h") == 0 || SDL_strcmp(a, "-?") == 0 || SDL_strcmp(a, "/?") == 0) {
            printHelp();
            return 0;
        }
        if (SDL_strcmp(a, "--prepare") == 0) prepare = true;
        else if (SDL_strcmp(a, "--portable") == 0) choice = cr::UserDirChoice::Portable, ++choices;
        else if (SDL_strcmp(a, "--per-user") == 0) choice = cr::UserDirChoice::PerUser, ++choices;
        else if (SDL_strcmp(a, "--user-dir") == 0 || SDL_strncmp(a, "--user-dir=", 11) == 0) {
            dir = a[10] == '=' ? a + 11 : i + 1 < argc ? argv[++i] : "";
            if (dir.empty()) bad = "--user-dir needs a folder";
            choice = cr::UserDirChoice::Given, ++choices;
        } else if ((SDL_strcmp(a, "--game") == 0 && (i + 1 >= argc || !*argv[i + 1])) || SDL_strcmp(a, "--game=") == 0)
            bad = "--game needs your copy (a file or a folder)";
        for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
            if (SDL_strcmp(a, f) == 0) developer = true;
    }
    if (bad.empty() && choices > 1) bad = "give one of --portable, --per-user and --user-dir";
    if (bad.empty()) settingOverridesFromArgs(argc, argv, bad);
    if (!bad.empty()) {
        std::fprintf(prepare ? stdout : stderr, "%s (chaosrings --help lists the flags)\n", bad.c_str());
        std::fflush(prepare ? stdout : stderr);
        return 2;
    }
    if (choice == cr::UserDirChoice::Auto && developer) choice = cr::UserDirChoice::Developer;
    cr::chooseUserDir(choice, dir);
    gPrepare = prepare;
    return -1;
}

SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
    static bool read = false; // (once: not again when the start runs again after the setup)
    if (!read) {
        read = true;
        if (const int code = readCommandLine(argc, argv); code == 0) return SDL_APP_SUCCESS;
        else if (code > 0) std::exit(code);
    }
    if (gPrepare) return runPrepare(gameArg(argc, argv)); // (RecompLauncher's setup step: nothing else of a start)
    if (const char* copy = gameArg(argc, argv)) { // (a copy given: in place before it is looked for)
        static bool done = false; // (once: not again when the start runs again after the setup)
        if (!done) {
            done = true;
            std::string why;
            bool notACopy = false;
            auto bar = cr::progressWindow(crSetupGame(), "CR1:U -"); // (opened when there is something to do)
            if (setUpCopy(copy, true, why, notACopy, [&](const std::string& what, double f) { bar(what, f); }) < 0) {
                bar = nullptr;
                SDL_Log("--game %s: %s", copy, why.c_str());
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Chaos Rings", why.c_str(), nullptr);
            }
        }
    }
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetAppMetadata("Chaos Rings HD (reimplementation)", "0.1", "local.preservation.chaosrings");
    startLogFile(argc, argv);
    SDL_Log("user folder: %s (%s)", cr::saveDir().c_str(), cr::saveDirKind());
    for (size_t at = 0, e; (e = cr::saveDirNote().find('\n', at)) != std::string::npos; at = e + 1)
        SDL_Log("user folder: %s", cr::saveDirNote().substr(at, e - at).c_str());
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    auto* app = new App;
    *state = app;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    { // the game folder's places made on every start - to be seen and filled over USB, an iPhone's in the Files app
      // (Info.plist's UIFileSharingEnabled / LSSupportsOpeningDocumentsInPlace share its Documents; Files shows an
      // app's folder only once there is something in it)
        const std::vector<std::string> g = cr::gameFolders();
        if (!g.empty())
            for (const char* f : {"ios", "android", "vita", "font", "translation"}) SDL_CreateDirectory((g.front() + f).c_str());
    }
#endif

    // Your copy, found by itself (platform/paths.hpp): ios/, android/ and vita/ in the game folder
    // (beside the program, the .app or the AppImage; on Android its folder on the shared storage) -
    // the iOS data the game, the others its add-ons (each switched off in Options), else the Vita
    // copy alone, else the Android release alone
    // A release copied in by hand as it comes - an .ipa into ios/, an .xapk / .apks into android/ -:
    // unpacked there first, with a progress window, so this start finds it as it would the files
    // themselves (platform/setup.hpp) - no first-start setup, no other start (the Vita's encrypted dump
    // below, the same way). Not for a copy given (--data / CR_DATA; --android / CR_ANDROID); a capture's,
    // a test's: logged, no messages. Before them a setup cut short is put right - a copy it set aside put back -, or
    // the copy there before would not be found. All of it - and the Vita dump's, the fan translation's, the first
    // start's setup below - under the start's lock (startLock): another run's setup under way, none of it
    const bool setupLocked = startLock() != nullptr;
    if (setupLocked) putRightCutShort();
    if (setupLocked) {
        bool quiet = false, dataGiven = SDL_getenv("CR_DATA") != nullptr, androidGiven = SDL_getenv("CR_ANDROID") != nullptr;
        for (int i = 1; i < argc; ++i) {
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                if (SDL_strcmp(argv[i], f) == 0) quiet = true;
            if (SDL_strcmp(argv[i], "--data") == 0) dataGiven = true;
            if (SDL_strcmp(argv[i], "--android") == 0) androidGiven = true;
        }
        if (!dataGiven) // (an iPhone's too: the .ipa copied into the Files app's ios/)
            for (const std::string& place : cr::gameFolders())
                if (rootLocked(place, "ios/") && cr::installDroppedIpa(crSetupGame(), place, quiet)) break;
        if (!androidGiven)
            for (const std::string& place : cr::gameFolders())
                if (rootLocked(place, "android/") && cr::installDroppedAndroid(crSetupGame(), place, quiet)) break;
    }
    app->dataDir = cr::findDataDir(argc, argv);
    const std::string beside = [] {
        const char* b = SDL_GetBasePath();
        std::string s = b ? b : "";
        if (!s.empty() && s.back() != '/') s += '/';
        return s;
    }();
    auto isDir = [](const std::string& p) {
        SDL_PathInfo info;
        return SDL_GetPathInfo(p.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
    };
    // a release folder that opens: vita/ (or the folders below it), android/ ...
    auto found = [](const char* kind, const std::function<bool(const std::string&)>& opens) {
        for (const std::string& r : cr::releaseFolders(kind))
            if (opens(r)) return r;
        return std::string();
    };
    auto vitaThere = [](const std::string& p) {
        for (const char* rel : {"CR1/resources/cr1.psarc", "resources/cr1.psarc", "cr1.psarc"})
            if (SDL_GetPathInfo((p + rel).c_str(), nullptr)) return true;
        return false;
    };
    auto androidThere = [](const std::string& p) {
        cr::ObbArchive probe;
        return findAndroid(p, probe, nullptr);
    };
    app->phoneData = SDL_GetPathInfo((app->dataDir + "voiceevnt.bin").c_str(), nullptr); // 2.2.0's data
    // --vita <PCSG00497 folder | cr1.psarc> (or CR_VITA, else settings.ini's vita=; --vita none:
    // without): the Vita release's assets. With no iOS data, the Vita copy alone - also given as
    // --data - is the game (vitaOnly)
    std::string vitaArg;
    bool vitaGiven = false;
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--vita") == 0) vitaArg = argv[i + 1], vitaGiven = true;
    if (!vitaGiven)
        if (const char* env = SDL_getenv("CR_VITA")) vitaArg = env, vitaGiven = true;
    if (!vitaGiven) vitaArg = storedVitaPath();
    app->vitaPath = vitaArg == "none" ? std::string() : vitaArg; // (kept for settings.ini even if it fails to open)
    app->vitaNone = vitaArg == "none"; // (off as an add-on: the copy in vita/ is still the game when there's no other)
    std::string vitaBeside; // (found in vita/: used, not written to settings.ini)
    if (!vitaGiven && app->vitaPath.empty()) { // (a Vita dump copied into vita/ - a phone's way -, its files encrypted: decrypted into place first)
        bool quiet = false; // (a capture's, a test's: logged, no messages)
        for (int i = 1; i < argc; ++i)
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                if (SDL_strcmp(argv[i], f) == 0) quiet = true;
        for (const std::string& place : cr::gameFolders()) {
            cr::SetupResult got;
            if (rootLocked(place, "vita/") && cr::installDroppedVita(crSetupGame(), place, got, quiet)) break; // (under the start's lock, and the folder's)
        }
    }
    if (!vitaGiven && app->vitaPath.empty()) vitaBeside = found("vita", vitaThere);
    app->vitaFound = vitaBeside;
    if (app->dataDir.empty()) {
        std::string dataArg;
        for (int i = 1; i + 1 < argc; ++i)
            if (SDL_strcmp(argv[i], "--data") == 0) dataArg = argv[i + 1];
        for (const std::string& p : {dataArg, app->vitaPath, vitaBeside}) {
            if (p.empty()) continue;
            app->vitaOnly = true;
            if (openVita(*app, p)) break;
            app->vitaOnly = false;
        }
        if (app->vitaOnly) SDL_Log("data: the Vita copy alone (%s)", app->vitaRoot.c_str());
        // else the Android release alone (--data / --android / CR_ANDROID / settings.ini's android=
        // / android/ beside the build: a folder with its main.*.obb and its APK, or the OBB)
        if (!app->vitaOnly) {
            std::vector<std::string> tries = {dataArg};
            std::string androidArg; // (the last --android given, as the reader below takes it: the two agree on one)
            bool androidArgGiven = false;
            for (int i = 1; i + 1 < argc; ++i)
                if (SDL_strcmp(argv[i], "--android") == 0) androidArg = argv[i + 1], androidArgGiven = true;
            if (androidArgGiven) tries.push_back(androidArg);
            if (const char* env = SDL_getenv("CR_ANDROID")) tries.push_back(env);
            // (settings.ini's none turns Options' Android Assets off - the add-on -, not a copy that's the whole game:
            // skipped here, where --android none / CR_ANDROID's still end the tries)
            if (std::string s = storedSetting("android="); s != "none") tries.push_back(s);
            tries.push_back(found("android", androidThere));
            for (size_t k = 0; k < tries.size(); ++k) {
                const std::string& p = tries[k];
                if (k > 0 && p == "none") break; // (--android none - or CR_ANDROID's, settings.ini's -: no place after it either)
                if (p.empty() || p == "none") continue;
                app->androidOnly = true;
                if (openAndroid(*app, p)) break;
                app->androidOnly = false;
            }
            if (app->androidOnly) {
                app->phoneData = true; // (2.2.0's data: voiceevnt.bin and the iPhone layout's art)
                SDL_Log("data: the Android release alone (%s)", app->android.path().c_str());
            }
        }
    } else if (!app->vitaPath.empty())
        openVita(*app, app->vitaPath);
    else if (!vitaBeside.empty() && !app->vitaNone) {
        openVita(*app, vitaBeside);
        app->vitaPath.clear(); // (openVita takes it as the setting)
    }
    if (app->vitaOnly && app->vitaPath == app->vitaLoaded && app->vitaLoaded == vitaBeside) app->vitaPath.clear();
    // --android <folder | main.*.obb> (or CR_ANDROID, else settings.ini's android=; none: without):
    // the Android release's expansion file, its table from the APK beside it
    {
        std::string a;
        bool given = false;
        for (int i = 1; i + 1 < argc; ++i)
            if (SDL_strcmp(argv[i], "--android") == 0) a = argv[i + 1], given = true;
        if (!given)
            if (const char* env = SDL_getenv("CR_ANDROID")) a = env, given = true;
        if (!given) a = storedSetting("android=");
        if (!app->androidOnly) app->androidPath = a == "none" ? std::string() : a;
        app->androidNone = a == "none"; // (written back as none - so too while an Android copy is the whole game)
        if (!app->androidPath.empty() && !app->vitaOnly && !app->androidOnly) openAndroid(*app, app->androidPath);
        else if (!given && (a.empty() || a == "none") && !app->vitaOnly && !app->androidOnly) { // (found in android/: not written to settings.ini)
            app->androidFound = found("android", androidThere); // (turned off: still named, for Options to turn it on)
            if (!app->androidFound.empty() && !app->androidNone) {
                if (openAndroid(*app, app->androidFound)) app->androidPath.clear();
                else app->androidFound.clear(); // (it can't be opened: None, as before)
            }
        }
    }
    if (const char* sd = SDL_getenv("CR_SAVE_DIR")) { // save.dat / resume.dat elsewhere (tests)
        app->saveDirOverride = sd;
        if (!app->saveDirOverride.empty() && app->saveDirOverride.back() != '/') app->saveDirOverride += '/';
    }
    // the HD textures: textures/hd/ in the game folder (CR_HD_TEXTURES elsewhere); the older
    // hd-textures/ beside the program or in the profile folder while there is no textures/hd/
    bool hdBundled = false;
    if (const char* hd = SDL_getenv("CR_HD_TEXTURES")) app->hdDir = hd;
    else if (isDir(cr::texturesFolder("hd"))) app->hdDir = cr::texturesFolder("hd"), hdBundled = true;
    else if (!beside.empty() && isDir(beside + "hd-textures")) app->hdDir = beside + "hd-textures", hdBundled = true;
    else if (isDir(cr::saveDir() + "hd-textures")) app->hdDir = cr::saveDir() + "hd-textures";
    else if (isDir(cr::peekPerUserDir() + "hd-textures")) app->hdDir = cr::peekPerUserDir() + "hd-textures"; // (an earlier install's)
    else app->hdDir = cr::texturesFolder("hd");
    if (!app->hdDir.empty() && app->hdDir.back() != '/') app->hdDir += '/';
    // the replacement models: models/hd/ in the game folder (CR_HD_MODELS elsewhere)
    if (const char* hm = SDL_getenv("CR_HD_MODELS")) app->modelsDir = hm;
    else app->modelsDir = cr::modelsFolder("hd");
    if (!app->modelsDir.empty() && app->modelsDir.back() != '/') app->modelsDir += '/';
    const bool quietStart = [&] { // (a capture's, a test's, a tool's run: logged, no window)
        for (int i = 1; i < argc; ++i)
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                if (SDL_strcmp(argv[i], f) == 0) return true;
        return false;
    }();
    startUiText(*app); // (the setup's dialogs in the player's language)
    if (app->dataDir.empty()) {
        const std::vector<std::string> g = cr::gameFolders();
        // The first start without a copy: where is it? (platform/setup.hpp - what's chosen copied into
        // the game folder's ios/, android/, vita/: found as on any start - a phone's too)
        static bool setupAsked = false;
        bool plain = true; // (not a test's or a tool's run)
        for (int i = 1; i < argc; ++i)
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models", "--data", "--vita", "--android"})
                if (SDL_strcmp(argv[i], f) == 0) plain = false;
        // (another run's setup under way: none here - not two in one folder at once, nor this one's taken for one cut
        // short there -; the message below, its Look again once that one is done)
        const bool setupHeld = startLock() != nullptr, setupBusy = !setupHeld && startLockHeld()->busy;
        if (!setupAsked && setupHeld && (plain || cr::setupScripted()) && !SDL_getenv("CR_DATA")) {
            setupAsked = true;
            const cr::SetupGame setup = crSetupGame();
            cr::SetupResult got;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
            const std::string fallback; // (a phone's game folder is always its own - an iPhone's Documents: no other)
#else
            const std::string fallback = rootLocked(cr::saveDir()) ? cr::saveDir() : std::string(); // (under its own lock too)
#endif
            bool ran;
            { // (under the start's lock, held since its recovery - --prepare's, as it is: not two setups in one folder at
              // once, nor this one's undone as cut short)
                const std::string folder = g.empty() ? cr::saveDir() : g.front();
                // (no copy found: the one a --game's prepared.txt names isn't the one in place - nor would the one set
                // up here be: gone before a copy goes in, so a --game with that one sets it up again)
                putRightCutShort(), SDL_RemovePath((folder + "prepared.txt").c_str());
                ran = cr::runSetup(setup, folder, fallback, got);
            }
            if (!ran) return SDL_APP_SUCCESS; // (Quit)
            SDL_Log("setup: iOS %s, Android %s, Vita %s", got.ios.c_str(), got.android.c_str(), got.vita.c_str());
            if (cr::setupScripted()) { // (a test's: the setup alone - whether a start finds the copy now)
                const char* noArgs[] = {argv[0]};
                const std::string d = cr::findDataDir(1, const_cast<char**>(noArgs));
                const bool found = !d.empty() || !cr::releaseFolders("android").empty() || vitaInPlace();
                SDL_Log("setup: the game: %s", found ? (d.empty() ? "android/ or vita/" : d.c_str()) : "(none)");
                return found ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
            }
            delete app;
            *state = nullptr;
            return SDL_AppInit(state, argc, argv); // (found now, as on any start)
        }
        bool plainStart = true; // (a test's, a tool's: the message alone, nothing waited for)
        for (int i = 1; i < argc; ++i)
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                if (SDL_strcmp(argv[i], f) == 0) plainStart = false;
#ifdef SDL_PLATFORM_IOS
        const std::string here = "the app's folder in the Files app (On My iPhone / iPad > Chaos Rings), or in Finder with "
                                 "the device connected (Files)"; // (its Documents: UIFileSharingEnabled)
#else
        const std::string here = g.empty() ? std::string("(no folder)") : g.front();
#endif
        releaseStartLock(); // (not held while the player is asked: a launcher's setup meanwhile goes on)
        std::string msg = std::string(setupBusy    ? "Another setup of the game is running. Let it finish, then Look again.\n\n"
                                      : !setupHeld ? "Neither the game folder nor the user folder can be written: a copy can't be set up from here.\n\n"
                                                   : "") +
                          "Could not find your copy of the game.\n\nPut any one of these in the folder here, then Look again:\n" + here +
                          "\n\n  ios/      the iPad's ChaosRingsHD.app (or the iPhone's ChaosRings.app), or its .ipa (unpacked there)"
                          "\n  android/  the Android release's main.100.com.square_enix.chaosrings.googleplay.obb and its APK,"
                          "\n            or its .xapk / .apks (unpacked there)"
                          "\n  vita/     the Vita's PCSG00497 folder, or a NoNpDrm dump's folder (the Prequel Trilogy's with its"
                          "\n            addcont/ beside its app/: decrypted there)\n\nAlso looked in:";
        for (size_t k = 1; k < g.size(); ++k) msg += "\n" + g[k];
        msg += "\n\nThe README's \"What you need\" and \"Getting started\" have the details.";
        SDL_Log("data: no copy of the game found");
        static const SDL_MessageBoxButtonData kButtons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Look again"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
        };
        const SDL_MessageBoxData box{SDL_MESSAGEBOX_ERROR, nullptr, "Chaos Rings", msg.c_str(), 2, kButtons, nullptr};
        int pressed = 0;
        if (plainStart && SDL_ShowMessageBox(&box, &pressed) && pressed == 1) { // (what was put in meanwhile: found - unpacked, decrypted - as on any start)
            delete app;
            *state = nullptr;
            return SDL_AppInit(state, argc, argv);
        }
        if (!plainStart) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Chaos Rings", msg.c_str(), nullptr);
        return SDL_APP_FAILURE;
    }

    // --renderer vulkan | gl (or CR_RENDERER): Vulkan by default, OpenGL if Vulkan can't start
    cr::Backend want = cr::Backend::Vulkan;
    const char* choice = SDL_getenv("CR_RENDERER");
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--renderer") == 0) choice = argv[i + 1];
    if (choice && (SDL_strcasecmp(choice, "gl") == 0 || SDL_strcasecmp(choice, "opengl") == 0)) want = cr::Backend::OpenGL;
    cr::useBundledVulkan(); // (macOS: the .app's own loader)
    // A game run reads settings.ini's video before it shows the window, so the window opens in the saved
    // display mode and size - no 1024 x 768 window first, decorated, before fullscreen (CRO-U #13). The tools'
    // runs (captures, the self-test ...) start from the original presentation, as they always have.
    bool toolRun = false;
    for (int i = 1; i < argc; ++i)
        for (const char* t : {"--capture", "--capture-model", "--explore", "--export-models", "--export-textures", "--print-sysmsg",
                              "--print-msgs", "--print-msg-shape", "--print-manual", "--selftest"})
            if (SDL_strcmp(argv[i], t) == 0) toolRun = true;
    for (cr::Backend b : {want, cr::Backend::OpenGL}) {
        const uint64_t flags = cr::Renderer::windowFlags(b);
        if (!flags) continue; // not built in
        app->window = SDL_CreateWindow("Chaos Rings", 1024, 768,
                                       SDL_WindowFlags(flags) | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
                                           | SDL_WINDOW_FULLSCREEN // (the system's bars hidden from the start)
#else
                                           | SDL_WINDOW_HIDDEN // (shown once its display mode is set: CRO-U #13)
#endif
                                       );
        if (!app->window) {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateWindow: %s", SDL_GetError());
            continue;
        }
#ifdef CR_HAVE_VULKAN
        { // FSR 4's files (AMD's DLLs, Linux's ffx-vk-linux): fsr4/ in the game folder, beside the executable, CR_FSR4_DIR
            std::vector<std::string> dirs;
            if (const char* env = SDL_getenv("CR_FSR4_DIR"); env && *env) dirs.push_back(env);
            for (const std::string& g : cr::gameFolders()) dirs.push_back(g + (g.empty() || g.back() == '/' || g.back() == '\\' ? "" : "/") + "fsr4/");
            if (const char* base = SDL_GetBasePath()) dirs.push_back(std::string(base) + "fsr4/");
            cr::setFsr4Dirs(dirs);
        }
#endif
        { // the Vulkan pipelines compiled in earlier runs: the profile's, as settings.ini is kept - not a
          // capture's, a test's, an explore's or an export's; CR_PIPELINE_CACHE names another file, "" none
            bool kept = true;
            for (int i = 1; i < argc; ++i)
                for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                    if (SDL_strcmp(argv[i], f) == 0) kept = false;
            const std::string launcher = cr::launcherDataDir(); // (RecompLauncher's: in its cache/, which save backups leave out)
            const bool ownDir = SDL_getenv("CR_SAVE_DIR") && *SDL_getenv("CR_SAVE_DIR");
            if (const char* pc = SDL_getenv("CR_PIPELINE_CACHE")) cr::setPipelineCacheFile(pc);
            else if (kept && !launcher.empty() && !ownDir) {
                SDL_CreateDirectory((launcher + "cache").c_str());
                cr::setPipelineCacheFile(launcher + "cache/vulkan-pipelines.bin");
            } else cr::setPipelineCacheFile(kept ? userDir() + "vulkan-pipelines.bin" : std::string());
        }
        if (app->renderer.init(app->window, b)) {
            app->rendererReady = true;
            break;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "%s renderer failed to start", cr::backendName(b));
        SDL_DestroyWindow(app->window);
        app->window = nullptr;
        if (b == cr::Backend::OpenGL) break;
    }
    if (!app->rendererReady) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "no renderer could start");
        return SDL_APP_FAILURE;
    }
    if (!app->clock.start()) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "lifecycle clock: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    app->gameThread = SDL_GetCurrentThreadID();
    app->inputCancel.start(SDL_GetWindowID(app->window));
    SDL_Log("renderer: %s", app->renderer.description().c_str());
    // Captures and tests start from the original presentation; a game run from settings.ini's (loaded in full
    // with loadMix below). The command line can change either
    if (!toolRun) loadSavedVideo(*app);
    videoArgs(*app, argc, argv);
    applyVideo(*app);
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    SDL_ShowWindow(app->window);
    { // (black until the first frame - not whatever the window held - while the data loads)
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(app->window, &pw, &ph);
        app->renderer.beginFrame(pw, ph);
        app->renderer.endFrame(true);
    }
#endif
    SDL_Log("data: %s", app->dataDir.c_str());

    if (app->vitaOnly) // the archive's files, by their iOS names (.gxt as .mct)
        for (const std::string& n : app->vita.names()) {
            const std::string name = n.size() > 4 && n.compare(n.size() - 4, 4, ".gxt") == 0 ? n.substr(0, n.size() - 4) + ".mct" : n;
            collectAssets(app, nullptr, name.c_str());
        }
    else if (app->androidOnly) // its files, as they are named
        for (const std::string& n : app->android.names()) collectAssets(app, nullptr, n.c_str());
    else SDL_EnumerateDirectory(app->dataDir.c_str(), collectAssets, app);
    { // a fan translation in translation/ (one dropped there as its .7z first unpacked): a language of its own
        const char* given = nullptr;
        bool quiet = false; // (a capture's, a test's: logged, no messages)
        for (int i = 1; i < argc; ++i) {
            if (i + 1 < argc && SDL_strcmp(argv[i], "--translation") == 0) given = argv[i + 1];
            for (const char* f : {"--capture", "--selftest", "--explore", "--export-textures", "--export-models"})
                if (SDL_strcmp(argv[i], f) == 0) quiet = true;
        }
        if (!given) given = SDL_getenv("CR_TRANSLATION");
        if ((!given || !*given) && startLock()) // (under the start's lock: the last of its setup writing - let go of then)
            for (const std::string& place : cr::gameFolders())
                if (rootLocked(place, "translation/") && cr::installDroppedPatch(crSetupGame(), place, quiet)) break;
        releaseStartLock();
        openFanTranslation(*app, given ? given : "");
    }
    app->systemText.load(app->dataDir);
    // (a Vita copy with the Russian translation copied over it: its English is Russian - so named; the
    // untouched cr1.psarc and translation/ keep both)
    app->englishPatched = cr::fanLanguageName(app->systemText.bytes()) == "Russian";
    if (app->englishPatched) SDL_Log("translation: this copy's English is the Russian fan translation, patched in place - its own cr1.psarc and translation/ keep English too");
    // The game's text in every language: a system font (CR_FONT overrides), else the 8x8 font
    cr::loadSystemFonts(app->fontLatin, app->fontCjk, app->fontCjkBold);
    if (app->fontCjk.loaded()) SDL_Log("font: %s", app->fontCjk.path().c_str());
    else SDL_Log("no CJK font found (set CR_FONT): Japanese, Chinese and Korean text unavailable");
    if (app->fontLatin.loaded()) SDL_Log("latin font: %s", app->fontLatin.path().c_str());
    else SDL_Log("no Arial / Liberation Sans found (set CR_LATIN_FONT): Latin text in the CJK font, wider than the original's");
    if (app->fontCjkBold.loaded()) SDL_Log("bold font: %s", app->fontCjkBold.path().c_str());
    app->font.assign(app->fontLatin.loaded() ? app->fontLatin : app->fontCjk); // (applyLanguage picks the language's)
    // (the options menu is the engine's own, column-aligned for the 8x8 font)
    for (cr::Hud* h : {&app->dialogueHud, &app->promptHud, &app->itemHud, &app->choiceHud, &app->nameHud,
                       &app->pageHud, &app->battleHud})
        h->setFont(&app->font);
    for (cr::Hud& h : app->lineHud) h.setFont(&app->font);
    // --language n (or CR_LANGUAGE): 0 Japanese, 1 English, ... 7 Korean (cr::kLanguageName)
    int languageArg = -1;
    if (const char* env = SDL_getenv("CR_LANGUAGE")) languageArg = SDL_atoi(env);
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--language") == 0) languageArg = SDL_atoi(argv[i + 1]);
    if (languageArg >= 0) app->fanText = languageArg == cr::kLanguages, app->language = app->fanText ? 1 : languageArg; // (8: the fan translation)
    applyLanguage(*app);
    const bool hdTexturesAtFirstUpload = app->video.hdTextures; // (the UI atlas', reloaded after loadMix if it changes)
    {
        cr::Image wi;
        if (loadImage(*app, "window_hd.mct", wi, &app->androidWindow)) app->windowTex = app->renderer.upload(wi), noteWindowAtlas(*app, wi);
    }
    std::sort(app->textures.begin(), app->textures.end());
    std::sort(app->models.begin(), app->models.end());
    std::sort(app->maps.begin(), app->maps.end());
    SDL_Log("%zu textures, %zu models", app->textures.size(), app->models.size());

    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--no-player") == 0) app->showPlayer = false;
    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--no-props") == 0) app->showProps = false;
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--message") == 0) app->captureMessage = SDL_atoi(argv[i + 1]);
    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--volume-menu") == 0) app->captureOptions = true;
        else if (SDL_strcmp(argv[i], "--video-menu") == 0) app->captureOptions = true, app->optionsPage = 2;
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--options-page") == 0) app->captureOptions = true, app->optionsPage = std::clamp(SDL_atoi(argv[i + 1]), 1, kOptionPages) - 1; // (1-based; held to the pages)
    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--new-game") == 0) app->newGame = true;
        else if (SDL_strcmp(argv[i], "--camp") == 0) app->captureMenu = 1;
        else if (SDL_strcmp(argv[i], "--char-select") == 0) app->captureMenu = 4;
        else if (SDL_strcmp(argv[i], "--world-select") == 0) app->captureMenu = 8;
        else if (SDL_strcmp(argv[i], "--last-battle") == 0) app->captureMenu = 9;
        else if (SDL_strcmp(argv[i], "--scenarios") == 0) app->captureMenu = 5;
        else if (SDL_strcmp(argv[i], "--manual") == 0) app->captureMenu = 6;
        else if (SDL_strcmp(argv[i], "--title") == 0) app->captureTitle = true;
    for (int i = 1; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--no-encounters") == 0) app->noEncounters = true;
        if (i + 1 < argc && SDL_strcmp(argv[i], "--field-speed") == 0) app->fieldSpeed = std::clamp(SDL_atoi(argv[i + 1]), 1, 5);
        if (i + 1 < argc && SDL_strcmp(argv[i], "--battle-speed") == 0) app->battleSpeed = std::clamp(SDL_atoi(argv[i + 1]), 1, 5);
        if (SDL_strcmp(argv[i], "--no-environment-effects") == 0) app->environmentEffects = false;
    }
    if (!app->battleData.load(app->dataDir)) SDL_Log("no battle data in sys.evt: battles unavailable");
    if (!app->battleActions.load(app->dataDir)) SDL_Log("no battle actions in sys.evt");
    { // the voiced releases' battle-voice table (sys.evt section +0x40, 13 speakers x 1000 s16)
        std::vector<uint8_t> f;
        if (cr::readFile(app->dataDir + "sys.evt", f) && f.size() >= 0x80) {
            auto u32 = [&](size_t p) { return uint32_t(f[p]) | uint32_t(f[p + 1]) << 8 | uint32_t(f[p + 2]) << 16 | uint32_t(f[p + 3]) << 24; };
            const uint32_t at = u32(0x40);
            if (at && at < f.size()) {
                uint32_t end = uint32_t(f.size());
                for (size_t h = 0; h < 0x80; h += 4)
                    if (const uint32_t o = u32(h); o > at && o < end) end = o;
                for (uint32_t q = at; q + 2 <= end; q += 2) app->battleVoiceTable.push_back(int16_t(f[q] | f[q + 1] << 8));
                SDL_Log("battle voices: %zu situations", app->battleVoiceTable.size());
            }
        }
    }
    if (!app->itemTable.load(app->dataDir)) SDL_Log("no item table in sys.evt: shops unavailable");
    // an import of Vita saves the app was stopped in (Options' Import): finished from its stage before any save is read,
    // data.dat made from it (commitVitaImport: the item table read for that) under its lock, its marker kept until that's
    // done - or, if it can't be finished, left as it is (its backup holds the previous saves). One left half done - some of
    // its saves in place, the others the previous ones -, one taken back, and the converter's cut short are told the player
    const vitaimport::Resumed resumed = vitaimport::resume(
        app->saveDirOverride.empty() ? cr::saveDir() : app->saveDirOverride,
        [&](const std::vector<std::string>& files, bool savedSince) { return commitVitaImport(*app, files, savedSince); });
    std::string told;
    switch (resumed.outcome) {
    case vitaimport::Resumed::Finished: SDL_Log("vita import: an interrupted import finished: %s", resumed.detail.c_str()); break;
    case vitaimport::Resumed::Partial:
        SDL_Log("vita import: an interrupted import can't be finished now, %zu of its files in place; its marker, stage and backup "
                "kept: %s", resumed.placed, resumed.detail.c_str());
        told = tr("An import of Vita/iOS saves was cut short and could only be partly finished: some saves are the imported "
                  "ones, the others are still the ones from before. The game tries to finish it at the next start.");
        break;
    case vitaimport::Resumed::Failed:
        SDL_Log("vita import: an interrupted import can't be finished now, none of its files in place; its marker, stage and "
                "backup kept: %s", resumed.detail.c_str());
        break;
    case vitaimport::Resumed::MarkerLeft: SDL_Log("vita import: an interrupted import finished, but %s", resumed.detail.c_str()); break;
    case vitaimport::Resumed::Unknown: // (never replayed: how many of its files are in place isn't known - the player's to put right,
        // or a new import from Options sets its marker aside - .vita-import-pending-<unique>.json, never looked at here again)
        SDL_Log("vita import: an import this game doesn't finish (the converter's) was cut short; how many of its files are in "
                "place isn't known; left as it is: %s", resumed.detail.c_str());
        told = tr("An import of Vita/iOS saves by the converter (tools/import_vita_save.py) was cut short: some saves may be the "
                  "imported ones, others the ones from before. Put back the saves from its backup folder if it made one, then "
                  "delete .vita-import-pending.json from the save folder - or import the Vita/iOS saves again from Options.");
        break;
    case vitaimport::Resumed::Undone:
        SDL_Log("vita import: an interrupted import was taken back (%s): %s", resumed.restored ? "every file" : "NOT every file",
                resumed.detail.c_str());
        told = resumed.restored ? resumed.detail
                                : std::string(tr("The game's save couldn't be made from the Vita/iOS saves, and the files they replaced "
                                                 "couldn't all be put back: copies of them are in a vita-backup folder in the save folder."));
        break;
    case vitaimport::Resumed::None: break;
    }
    if (!told.empty() && !resumed.backup.empty() && resumed.outcome != vitaimport::Resumed::Undone)
        told += "\n\n" + trf("The saves from before the import are in\n{0}", {resumed.backup});
    if (!told.empty() && !quietStart) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Chaos Rings", told.c_str(), nullptr);
    for (int i = 1; i + 1 < argc; ++i)
        if (SDL_strcmp(argv[i], "--frames") == 0) app->captureFrames = SDL_atoi(argv[i + 1]);
        else if (SDL_strcmp(argv[i], "--settle-fps") == 0) app->captureSettleFps = std::clamp(SDL_atoi(argv[i + 1]), 0, 1000);
        else if (SDL_strcmp(argv[i], "--settle") == 0) app->captureSettle = std::clamp(SDL_atoi(argv[i + 1]), 0, 1000);
        else if (SDL_strcmp(argv[i], "--event") == 0) app->captureEvent = SDL_atoi(argv[i + 1]);
        else if (SDL_strcmp(argv[i], "--area") == 0) app->captureArea = SDL_atoi(argv[i + 1]);
        else if (SDL_strcmp(argv[i], "--set-flags") == 0)
            for (const char* p = argv[i + 1]; *p;) {
                app->captureFlags.push_back(SDL_atoi(p));
                while (*p && *p != ',') ++p;
                if (*p == ',') ++p;
            }
        else if (SDL_strcmp(argv[i], "--title-new") == 0) app->captureTitlePair = std::clamp(SDL_atoi(argv[i + 1]), 1, 2);
        else if (SDL_strcmp(argv[i], "--talk-portrait") == 0) app->captureTalk = SDL_atoi(argv[i + 1]);
        else if (SDL_strcmp(argv[i], "--save-screen") == 0)
            app->captureMenu = SDL_strcmp(argv[i + 1], "load") == 0 ? 3 : SDL_strcmp(argv[i + 1], "clear") == 0 ? 7 : 2;
        else if (SDL_strcmp(argv[i], "--shop") == 0) app->captureShop = argv[i + 1];
        else if (SDL_strcmp(argv[i], "--battle-view") == 0) app->captureBattleView = argv[i + 1];
        else if (SDL_strcmp(argv[i], "--camp-view") == 0) app->captureCampView = argv[i + 1];
        else if (SDL_strcmp(argv[i], "--field-menu") == 0) app->captureFieldMenu = argv[i + 1];
        else if (SDL_strcmp(argv[i], "--touch-pad") == 0) app->captureTouchPad = argv[i + 1];
        else if (SDL_strcmp(argv[i], "--scene-fx") == 0 && i + 2 < argc) {
            app->captureSceneFx[0] = SDL_atoi(argv[i + 1]);
            app->captureSceneFx[1] = SDL_atoi(argv[i + 2]);
            if (i + 3 < argc && argv[i + 3][0] >= '0' && argv[i + 3][0] <= '9') app->captureSceneFx[2] = SDL_atoi(argv[i + 3]);
        }
        else if (SDL_strcmp(argv[i], "--settle-moving") == 0) {
            app->captureSettle = std::clamp(SDL_atoi(argv[i + 1]), 0, 1000);
            app->captureSettleMoving = true;
        }
    for (int i = 1; i + 2 < argc; ++i)
        if (SDL_strcmp(argv[i], "--battle") == 0) {
            app->captureBattle[0] = SDL_atoi(argv[i + 1]);
            app->captureBattle[1] = SDL_atoi(argv[i + 2]);
        }
    for (int i = 1; i + 2 < argc; ++i)
        if (SDL_strcmp(argv[i], "--at") == 0) {
            app->captureAt[0] = float(SDL_atof(argv[i + 1]));
            app->captureAt[1] = float(SDL_atof(argv[i + 2]));
        }
    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--win-battles") == 0) app->captureWinBattles = true;
    for (int i = 1; i < argc; ++i)
        if (SDL_strcmp(argv[i], "--models") == 0) app->mode = Mode::Models;
        else if (SDL_strcmp(argv[i], "--maps") == 0) app->mode = Mode::Maps;
    if (SDL_getenv("CR_OP_TRACE")) { // (debugging: every script instruction and native call)
        cr::setEventTrace([](size_t pc, int op) { std::printf("  op %#zx: %d\n", pc, op); });
        cr::setNativeTrace([](int id, const int32_t* a) {
            std::printf("  call %d (%d %d %d %d %d %d %d %d %d %d %d)\n", id, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10]);
        });
    }
    for (int i = 1; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--capture") == 0 && i + 2 < argc) {
            SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN);
            return runCapture(*app, argv[i + 1], argv[i + 2]) ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--explore") == 0) {
            SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN);
            return runExplore(*app, i + 1 < argc ? SDL_atoi(argv[i + 1]) : 200) ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--export-models") == 0) { // [dir]: models/export/ in the game folder without one
            SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN);
            const char* dir = i + 1 < argc && argv[i + 1][0] != '-' ? argv[i + 1] : "";
            return runExportModels(*app, dir) ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--export-textures") == 0) { // [dir]: textures/export/ in the game folder without one
            SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN);
            const char* dir = i + 1 < argc && argv[i + 1][0] != '-' ? argv[i + 1] : "";
            return runExportTextures(*app, dir) ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--print-msgs") == 0 && i + 2 < argc) { // --print-msgs area language: every event message (tools)
            // decoded - its pages (" | " between lines, " || " between pages) and what MessageInfo says
            cr::EventFile ef;
            if (!ef.load(app->dataDir, SDL_atoi(argv[i + 1]))) return SDL_APP_FAILURE;
            const int language = SDL_atoi(argv[i + 2]);
            for (int id = 1000; id < 51000; ++id) {
                std::vector<std::vector<std::string>> pages;
                cr::MessageInfo mi;
                if (!ef.message(id, language, nullptr, pages, &mi)) continue;
                std::string all;
                for (size_t p = 0; p < pages.size(); ++p)
                    for (size_t l = 0; l < pages[p].size(); ++l) all += (p && !l ? " || " : l ? " | " : "") + pages[p][l];
                std::printf("%d\t%s\tname=%d\tvoices=", id, all.c_str(), mi.nameId);
                for (const auto& v : mi.voices) std::printf("%d@%d,", v.clip, v.page);
                std::printf("\tkept=");
                for (const auto& k : mi.kept) std::printf("%d:%d:%d,", k.page, k.chars, k.instant ? 1 : 0);
                std::printf("\tpauses=");
                for (const auto& pz : mi.pauses) std::printf("%d@%d:%d,", pz.frames, pz.page, pz.at);
                std::printf("\n");
            }
            return SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--print-sysmsg") == 0) { // --print-sysmsg id...: system messages' text (tools)
            for (int k = i + 1; k < argc; ++k) std::printf("%s: %s\n", argv[k], sysText(*app, SDL_atoi(argv[k])).c_str());
            return SDL_APP_SUCCESS;
        }
        if (SDL_strcmp(argv[i], "--selftest") == 0) {
            SDL_SetLogPriorities(SDL_LOG_PRIORITY_WARN); // keep per-title logging quiet
            const int rc = runSelfTest(*app);
            return rc ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
        }
    }
    for (int i = 1; i + 1 < argc; ++i) { // --map <name>: start on that field (e.g. d0108)
        if (SDL_strcmp(argv[i], "--map") != 0) continue;
        for (size_t m = 0; m < app->maps.size(); ++m)
            if (app->maps[m].rfind(argv[i + 1], 0) == 0) {
                app->mapIndex = int(m);
                app->mode = Mode::Maps;
                break;
            }
    }
    for (int i = 1; i + 1 < argc; ++i) {
        if (SDL_strcmp(argv[i], "--model") != 0) continue;
        const std::string want = argv[i + 1];
        for (size_t m = 0; m < app->models.size(); ++m) {
            if (app->models[m].rfind(want, 0) == 0) {
                app->modelIndex = int(m);
                app->mode = Mode::Models;
                break;
            }
        }
    }
    if (hdBundled) app->video.hdTextures = true; // (the build's own: on, unless settings.ini turns it off)
    if (!startSound(*app)) SDL_Log("sound effects unavailable");
    else SDL_Log("%d sound effects", app->sound.entries());
    if (!app->music.init(app->dataDir)) SDL_Log("music unavailable");
    vitaAudio(*app);
    loadMix(*app);
    for (int i = 1; i < argc; ++i) // (over the stored setting; captures read it earlier)
        if (SDL_strcmp(argv[i], "--no-environment-effects") == 0) app->environmentEffects = false;
    videoArgs(*app, argc, argv); // the command line wins over settings.ini
    for (int i = 1; i + 1 < argc; ++i) { // (--field-speed / --battle-speed n: over the stored setting, not saved)
        if (SDL_strcmp(argv[i], "--field-speed") == 0) app->fieldSpeed = std::clamp(SDL_atoi(argv[i + 1]), 1, 5);
        if (SDL_strcmp(argv[i], "--battle-speed") == 0) app->battleSpeed = std::clamp(SDL_atoi(argv[i + 1]), 1, 5);
    }
    applyVideo(*app);
    // The UI atlas was uploaded before settings.ini restored hd_textures (hdBundled, loadMix): when
    // that changed it, again, else the HD replacement stayed out until HD Textures was toggled
    if (app->video.hdTextures != hdTexturesAtFirstUpload) {
        cr::Image wi;
        if (loadImage(*app, "window_hd.mct", wi, &app->androidWindow)) {
            app->renderer.destroy(app->windowTex);
            app->windowTex = app->renderer.upload(wi);
            noteWindowAtlas(*app, wi);
        }
    }
    if (languageArg >= 0) { // the command line wins over settings.ini (8: the fan translation's)
        app->fanText = languageArg == cr::kLanguages;
        app->language = app->fanText ? 1 : languageArg;
        applyLanguage(*app);
    }
    showTexture(*app, 0);
    setMode(*app, app->newGame ? Mode::Maps : app->mode);
    if (app->newGame) {
        startNewGame(*app);
    } else { // the game boots to its title unless a viewer mode was asked for
        bool viewer = false;
        for (int i = 1; i < argc; ++i)
            for (const char* f : {"--viewer", "--map", "--model", "--models", "--maps"})
                viewer = viewer || SDL_strcmp(argv[i], f) == 0;
        app->viewer = viewer;
        if (!viewer) bootTitle(*app);
        else updateTitle(*app); // the status the startup's map / model / texture set before this was known
    }

    return SDL_APP_CONTINUE;
}

static bool padAllowed(const App& app, SDL_JoystickID id) {
    return app.padAllow.empty() || std::find(app.padAllow.begin(), app.padAllow.end(), id) != app.padAllow.end();
}

// A pad among morePads pressed or moved: it becomes the one in use, the one before kept open with the others
static void takePad(App& app, SDL_JoystickID which) {
    if (app.pad && SDL_GetGamepadID(app.pad) == which) return;
    if (!padAllowed(app, which)) return;
    for (size_t k = 0; k < app.morePads.size(); ++k)
        if (SDL_GetGamepadID(app.morePads[k]) == which) {
            SDL_Gamepad* now = app.morePads[k];
            app.morePads.erase(app.morePads.begin() + std::ptrdiff_t(k));
            if (app.pad) holdSkip(app, kSkipPad, false), stickPointerButton(app, false), app.morePads.push_back(app.pad);
            app.pad = now;
            SDL_Log("controller: %s in use", SDL_GetGamepadName(app.pad));
            return;
        }
}

SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) {
    auto& app = *static_cast<App*>(state);
    if (event->type == SDL_EVENT_RENDER_DEVICE_RESET) {
        if (event->render.windowID == SDL_GetWindowID(app.window)) app.graphicsReset.store(true);
        return SDL_APP_CONTINUE;
    }
    if (!consumeGraphicsReset(app)) return SDL_APP_FAILURE;
    app.inputTime = double(event->common.timestamp) * 1e-9; // (the lists' flicks: the finger's speed)
    if (app.inputCancel.note(*event)) return SDL_APP_CONTINUE;
    consumeInputCancel(app);
    switch (event->type) {
    case SDL_EVENT_WINDOW_RESIZED: // (a foldable folded or opened: Auto's layout for the screen now in use)
        if (app.video.layout == 0 && autoPhoneLayout(app) != app.renderer.phoneLayout()) applyVideo(app);
        break;
    case SDL_EVENT_QUIT:
        return SDL_APP_SUCCESS;
    case SDL_EVENT_JOYSTICK_ADDED: { // (logged: what SDL found and whether it maps it as a gamepad - a pad that never
        // takes shows in chaosrings.log)
        const SDL_JoystickID id = event->jdevice.which;
        const char* name = SDL_GetJoystickNameForID(id);
        SDL_Log("joystick: %s (%04x:%04x, type %d)%s", name ? name : "(unnamed)", unsigned(SDL_GetJoystickVendorForID(id)),
                unsigned(SDL_GetJoystickProductForID(id)), int(SDL_GetJoystickTypeForID(id)), SDL_IsGamepad(id) ? "" : " - not a gamepad to SDL");
        break;
    }
    case SDL_EVENT_GAMEPAD_ADDED: // (taken while none is in use - or the one held went quiet: a wireless pad's receiver keeps a dead
        // handle); any other opened as well, for its input to come (morePads)
        if (!padAllowed(app, event->gdevice.which)) break;
        if (!app.pad || !SDL_GamepadConnected(app.pad)) {
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event->gdevice.which)) {
                if (app.pad) holdSkip(app, kSkipPad, false), stickPointerButton(app, false), SDL_CloseGamepad(app.pad);
                app.pad = pad;
                SDL_Log("controller: %s", SDL_GetGamepadName(app.pad));
            }
        } else if (SDL_GetGamepadID(app.pad) != event->gdevice.which &&
                   std::none_of(app.morePads.begin(), app.morePads.end(), [&](SDL_Gamepad* g) { return SDL_GetGamepadID(g) == event->gdevice.which; }))
            if (SDL_Gamepad* pad = SDL_OpenGamepad(event->gdevice.which)) {
                app.morePads.push_back(pad);
                SDL_Log("controller: %s (also open: it takes over once it's pressed)", SDL_GetGamepadName(pad));
            }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        for (size_t k = 0; k < app.morePads.size(); ++k)
            if (SDL_GetGamepadID(app.morePads[k]) == event->gdevice.which) {
                SDL_CloseGamepad(app.morePads[k]);
                app.morePads.erase(app.morePads.begin() + std::ptrdiff_t(k));
                break;
            }
        if (app.pad && SDL_GetGamepadID(app.pad) == event->gdevice.which) {
            holdSkip(app, kSkipPad, false);
            stickPointerButton(app, false); // (R3 held as it went: a puzzle room's finger lifted, not left pressed)
            SDL_CloseGamepad(app.pad), app.pad = nullptr;
            if (!app.morePads.empty()) app.pad = app.morePads.front(), app.morePads.erase(app.morePads.begin());
            int count = 0; // (another still connected: that one, not none until a new one comes)
            if (!app.pad)
                if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
                    for (int k = 0; k < count && !app.pad; ++k)
                        if (ids[k] != event->gdevice.which && padAllowed(app, ids[k])) app.pad = SDL_OpenGamepad(ids[k]);
                    SDL_free(ids);
                }
            if (app.pad) SDL_Log("controller: %s", SDL_GetGamepadName(app.pad));
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: // (a stick or trigger well off its rest on another pad: that one in use now)
        if (std::abs(int(event->gaxis.value)) > 16000) takePad(app, event->gaxis.which);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        app.pointerLast = false;
        takePad(app, event->gbutton.which); // (a button on another pad: that one in use now)
        if (app.pad && SDL_GetGamepadID(app.pad) == event->gbutton.which) {
            if (event->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) stickPointerButton(app, true); // R3: a puzzle room's finger
            else padButton(app, event->gbutton.button);
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_UP: // the square let go: the skip stops
        if (app.pad && SDL_GetGamepadID(app.pad) == event->gbutton.which && event->gbutton.button == SDL_GAMEPAD_BUTTON_WEST)
            holdSkip(app, kSkipPad, false);
        if (app.pad && SDL_GetGamepadID(app.pad) == event->gbutton.which && event->gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)
            stickPointerButton(app, false);
        break;
    case SDL_EVENT_KEY_UP:
        if (event->key.key == SDLK_X) holdSkip(app, kSkipKey, false);
        break;
    case SDL_EVENT_KEY_DOWN:
        app.pointerLast = false;
        // X holds the skip corner wherever a scene runs - a battle's talk too, whose key handler
        // takes every key before the switch below (seen in metastigma's fork, 8a3aa5d)
        // (not under Quit's question: the scene behind it doesn't race on - CodeRabbit, PR #20)
        if (event->key.key == SDLK_X && app.mode == Mode::Maps && app.runner.running() && !app.quitAsk) holdSkip(app, kSkipKey, true);
        if (event->key.key == SDLK_F11 || ((event->key.key == SDLK_RETURN || event->key.key == SDLK_KP_ENTER) && (event->key.mod & SDL_KMOD_ALT))) {
            if (!event->key.repeat) toggleFullscreen(app); // (windowed <-> fullscreen for the session; Options' Display is the saved one)
            break; // (anywhere: the logos too)
        }
        if (app.vitaLogo.phase) { // the Vita's logos: confirm cuts the hold short
            const SDL_Keycode k = event->key.key;
            if (app.vitaLogo.phase == 2 && (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE || k == SDLK_E || k == SDLK_ESCAPE))
                app.vitaLogo.skip = true;
            break;
        }
        if (event->key.key == SDLK_F3) { app.showHud = !app.showHud; saveMix(app); break; } // the saved Control Hints setting
        if (event->key.key == SDLK_V && !app.manualOpen && !app.scenariosOpen && !app.quitAsk) { // the Options screen
            // (a touch held as it opens or shuts goes with it: a gauge held, not set - its next click Back's again -, a
            // Yes / No plate under the Options not answered as it lifts, a puzzle block's tap not taken behind them)
            dropHeldInput(app);
            if (app.optionsOpen) app.optionsOpen = false;
            else openOptions(app, 0);
            break;
        }
        if (quitAskOver(app)) { // Quit's question over the field: its keys alone
            quitAskKey(app, event->key.key);
            break;
        }
        if (app.manualOpen) {
            manualKey(app, event->key.key);
            break;
        }
        if (app.optionsOpen) {
            optionsKey(app, event->key.key);
            break;
        }
        if (app.scenariosOpen) {
            scenariosKey(app, event->key.key);
            break;
        }
        if (app.saveScreen.open) {
            saveScreenKey(app, event->key.key);
            break;
        }
        if (app.charSelectOpen) {
            charSelectKey(app, event->key.key);
            break;
        }
        if (app.campOpen) {
            campKey(app, event->key.key);
            break;
        }
        if (app.lastBattle.open) {
            lastBattleKey(app, event->key.key);
            break;
        }
        if (app.shop.open && app.shop.phase != App::Shop::Talk) {
            shopKey(app, event->key.key);
            break;
        }
        if (app.resumePrompt == 1) {
            switch (event->key.key) {
            case SDLK_UP: case SDLK_DOWN: case SDLK_W: case SDLK_S: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_A: case SDLK_D:
                app.resumeCursor ^= 1; menuSound(app, se::kCursor); break;
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_E: answerResume(app, app.resumeCursor == 0); break;
            case SDLK_ESCAPE: case SDLK_BACKSPACE: answerResume(app, false, true); break;
            default: break;
            }
            break;
        }
        if (app.staffRoll.open) { // the end card waits for a tap - or ○ (the Vita's __menuu_StaffRollPrc: 0x2000 alone)
            switch (event->key.key) {
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_E:
                staffRollTap(app);
                break;
            default: break;
            }
            break;
        }
        if (app.mapScreen.open) { // any of these closes it (the original: a tap anywhere; the Vita's MapPrc 50155-50162:
            // x alone of the buttons - the pad's confirm does nothing)
            switch (event->key.key) {
            case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_E:
                if (app.padKeyNow) break;
                [[fallthrough]];
            case SDLK_ESCAPE: case SDLK_BACKSPACE:
                closeMapScreen(app);
                break;
            default: break;
            }
            break;
        }
        if (app.puzzle.stage >= 0 && fieldMenuWanted(app) && !fieldSceneRunning(app) &&
            (event->key.key == SDLK_T || event->key.key == SDLK_F5 || event->key.key == SDLK_F6)) {
            if (event->key.key == SDLK_T) puzzle::abilityKey(app); // the ability, straight ahead
            else puzzle::ask(app, event->key.key == SDLK_F5 ? 0 : 1);                  // the pad's two buttons
            break;
        }
        if (app.puzzle.pkState == 1) { // a block held: the cross key sends it (up = row - 1, as a swipe up)
            int dir = 0;
            switch (event->key.key) {
            case SDLK_UP: case SDLK_W: dir = 1; break;
            case SDLK_DOWN: case SDLK_S: dir = 2; break;
            case SDLK_LEFT: case SDLK_A: dir = 3; break;
            case SDLK_RIGHT: case SDLK_D: dir = 4; break;
            default: break;
            }
            if (dir) { puzzle::pkSend(app, dir); break; }
        }
        if ((event->key.key == SDLK_R || event->key.key == SDLK_J) && fieldMenuWanted(app) && !fieldSceneRunning(app)) {
            if (event->key.key == SDLK_R) toggleFieldMenu(app); // the corner button
            else if (fieldButtonShown(app, 3)) { // the encounter switch (skill 170 known), bar open or not
                const bool was = app.fieldMenu.open;
                app.fieldMenu.open = true;
                pressFieldButton(app, 3);
                app.fieldMenu.open = was;
            }
            break;
        }
        if (event->key.key == SDLK_K && app.mode == Mode::Maps && app.havePlayer && !app.titleOpen && !app.booting &&
            !app.runner.running() && app.dialogue.empty() && !app.battle.active && !app.itemWindowOpen) {
            dropHeldInput(app); // (a touch held as it opens: nothing behind the Camp as it lifts)
            openCamp(app); // the Camp menu
            menuSound(app, se::kCampOpen);
            break;
        }
        if (app.mode == Mode::Maps && app.titleOpen) {
            titleKey(app, event->key.key); // (Esc / Back ask first - the keyboard's and Android's, not the pad's ×)
            break;
        }
        if (app.mode == Mode::Maps && app.battle.active) {
            battleKey(app, event->key.key);
            return SDL_APP_CONTINUE;
        }
        if (app.mode == Mode::Maps && app.worldChoiceOpen) { // the World Select
            worldSelectKey(app, event->key.key);
            return SDL_APP_CONTINUE;
        }
        if (app.mode == Mode::Maps && app.choiceFlag >= 0) { // yes / no
            switch (event->key.key) {
            case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_W: case SDLK_S:
                app.choiceCursor ^= 1;
                menuSound(app, se::kCursor);
                return SDL_APP_CONTINUE;
            case SDLK_ESCAPE: case SDLK_BACKSPACE: answerChoice(app, false, true); return SDL_APP_CONTINUE;
            default: break;
            }
        }
        switch (event->key.key) {
        case SDLK_ESCAPE: case SDLK_AC_BACK: // Quit's question (#17: Esc / Android's Back quit at once); the viewer's quits
            if (app.padKeyNow) break;           // (the pad's × never quits)
            if (app.viewer || !app.windowTex.id) return SDL_APP_SUCCESS;
            openQuitAsk(app);
            break;
        // (the viewer's stepping: a game's field leaves them alone - the pad's L / R send PgUp / PgDn,
        // and the arrow keys or L / R on the field changed the map, ten at a time)
        case SDLK_RIGHT: if (app.viewer) step(app, 1); break;
        case SDLK_LEFT: if (app.viewer) step(app, -1); break;
        case SDLK_PAGEDOWN: if (app.viewer) step(app, 10); break;
        case SDLK_PAGEUP: if (app.viewer) step(app, -10); break;
        case SDLK_TAB:
            if (!app.viewer) break;
            setMode(app, app.mode == Mode::Textures ? Mode::Models
                         : app.mode == Mode::Models ? Mode::Maps : Mode::Textures);
            break;
        // (C / M / P / O / N / B / U / - / =: the viewer's own - a game's field leaves them alone: O changed the leader and
        // with it the route a save is made on, M reloaded the room as another map, P took the leader away)
        case SDLK_C: if (app.viewer && app.mode == Mode::Maps) { app.showCollision = !app.showCollision; updateTitle(app); } break;
        case SDLK_M:
            if (app.viewer && app.mode == Mode::Maps && !app.stageCams.empty()) {
                app.stageCamIndex = (app.stageCamIndex + 1) % int(app.stageCams.size());
                app.stageCam = app.stageCams[app.stageCamIndex];
                app.mapNumber = app.stageCam.mapNumber;
                app.area = app.stageCam.area;
                enterMap(app);
                updateTitle(app);
            }
            break;
        case SDLK_P: if (app.viewer && app.mode == Mode::Maps) { app.showPlayer = !app.showPlayer; placePlayer(app); } break;
        case SDLK_E: case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
            if (app.mode != Mode::Maps) {
                if (event->key.key == SDLK_SPACE && app.mode == Mode::Models) {
                    app.playing = !app.playing;
                    updateTitle(app);
                }
                break;
            }
            if (app.choiceFlag >= 0) {
                answerChoice(app, app.choiceCursor == 0);
            } else if (!app.dialogue.empty()) { // next page (or the rest of this one)
                tapDialogue(app);
            } else if (app.runner.running()) {
                app.tapPending = true; // touch_up_chk: e.g. closing the item window
            } else {
                interact(app);
            }
            break;
        case SDLK_O:
            if (app.viewer && app.mode == Mode::Maps) {
                app.playerChar = (app.playerChar + 1) % int(SDL_arraysize(kPartyModels));
                const cr::FieldWalker keep = app.walker;
                const bool had = app.havePlayer;
                placePlayer(app);
                if (had && app.havePlayer) app.walker.pos = keep.pos, app.walker.heading = keep.heading;
                updateTitle(app);
            }
            break;
        case SDLK_U: if (app.viewer) { app.zUp = !app.zUp; updateTitle(app); } break;
        case SDLK_F: app.smoothFilter = !app.smoothFilter; updateTitle(app); break;
        case SDLK_X: break; // (held at the top of SDL_EVENT_KEY_DOWN; up: SDL_EVENT_KEY_UP)
        case SDLK_N:
            if (app.mode == Mode::Models) selectAction(app, 1);
            else if (app.viewer && app.mode == Mode::Maps) { app.showNpcs = !app.showNpcs; buildNpcDraws(app); updateTitle(app); }
            break;
        case SDLK_B: // previous animation in model mode, background view in map mode
            if (app.mode == Mode::Models) selectAction(app, -1);
            else if (app.viewer && app.mode == Mode::Maps) { app.showBackground = !app.showBackground; updateTitle(app); }
            break;
        case SDLK_MINUS: if (app.viewer) { app.speed = std::max(0.125f, app.speed * 0.5f); updateTitle(app); } break;
        case SDLK_EQUALS: if (app.viewer) { app.speed = std::min(8.0f, app.speed * 2.0f); updateTitle(app); } break;
        default: break;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        app.pointerLast = true;
        app.pointerCancelled = false;
        app.fingerMoved = false; // (a new touch: the last one's way is gone with it)
        { // (where it went down: its slop - App::kTouchSlop)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            app.touchSlid = false;
            app.touchDownPx = event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f);
            app.touchDownPy = event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f);
        }
        if (event->button.button == SDL_BUTTON_LEFT) { // (ScrollCamera: touchesBegan's tapCount 2 - the double tap, a touch's or a click's)
            if (event->button.which != SDL_TOUCH_MOUSEID && !app.fingers.mouseHeld) app.fingers.mouseHeld = true, ++app.fingers.held;
            if (event->button.clicks >= 2) {
                int ww = 0, wh = 0;
                SDL_GetWindowSize(app.window, &ww, &wh);
                app.fingers.doubleTap = true;
                app.fingers.x = event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1);
                app.fingers.y = event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1);
            }
        }
        if (quitAskOver(app)) { // Quit's question over the field: its plates held, answered as the touch lifts (pressRelease)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            app.press = App::Press{true, kPressQuit, event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                                   event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f)};
            break;
        }
        if (app.puzzle.pkPointerCancelled && app.puzzle.pkState == 1) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            float lx, ly;
            app.renderer.toLogical(event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1),
                                   event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1), lx, ly);
            logicalToTex2d(app, lx, ly, app.puzzle.pkFromX, app.puzzle.pkFromY); // (the detector's new start)
            app.puzzle.pkAtX = app.puzzle.pkFromX, app.puzzle.pkAtY = app.puzzle.pkFromY, app.puzzle.pkHeld = true;
            app.puzzle.pkPointerCancelled = false;
            break; // re-grab the held block without spending ESP or sending it anywhere
        }
        if (app.vitaLogo.phase) { // (a tap: the same)
            if (app.vitaLogo.phase == 2) app.vitaLogo.skip = true;
            break;
        }
        if (app.manualOpen || app.scenariosOpen) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            if (app.manualOpen) manualPointerDown(app, event->button.x * kx, event->button.y * ky); // (MuScrList_Proc: on the lift)
            else {
                // its Back: held, closing as the touch lifts there (pressRelease); elsewhere a drag to scroll
                if (app.scenariosOut) break; // (going)
                if (historyBackAt(app, event->button.x * kx, event->button.y * ky))
                    app.press = App::Press{true, kPressHistory, event->button.x * kx, event->button.y * ky};
                else if (historyDragAt(app, event->button.x * kx, event->button.y * ky)) app.dragging = true;
            }
            break;
        }
        if (app.optionsOpen) { // window points -> the frame's pixels
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            // (2.2.0's buttons act as the touch lifts on them, lit while held - _pad_chk_updw_box; page 2's On / Off and a
            // gauge take the press: optionsPointerDown)
            const float px = event->button.x * kx, py = event->button.y * ky;
            if (optionsPointerDown(app, px, py)) app.press = App::Press{true, kPressOptions, px, py};
            break;
        }
        if (app.saveScreen.open || app.campOpen || app.resumePrompt || app.charSelectOpen || app.worldChoiceOpen || app.lastBattle.open ||
            (app.shop.open && app.shop.phase != App::Shop::Talk) || (app.mode == Mode::Maps && app.titleOpen) ||
            (app.mode == Mode::Maps && app.battle.active)) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            const float px = event->button.x * kx, py = event->button.y * ky;
            // (2.2.0's menus act on the touch lifting inside a control - _pad_chk_updw_box's trg,
            // _pad_chk_trg_up_box0 - and light it while held: the press is kept, the click runs on the
            // release. The battle's one-tap phases too: the victory's hold (_btl_main 6094), the defeat
            // (6036), Analyze's lines (_btlact_gene 38512..38784) and the results (MbResultPrc 58633 / 58815 /
            // 58852) test _pad_chk_trg_up(_box0) - the lift. A message page - a battle's talk, the Camp's
            // notices, the title's Progress Tracker notice - turns on the press: _PrcMsg's _pad_chk_trg_down
            // (25157 / 25238 / 25303). The Camp's pointer is its own)
            const int screen = pressScreen(app);
            if (app.campOpen && app.camp.notice) tapDialogue(app);
            else if (screen == kPressTitle && app.resumeNotice) tapDialogue(app);
            else if (app.campOpen) campPointerDown(app, px, py);
            else if (screen == kPressBattle && battletalk::on(app)) battleClick(app, px, py);
            else if (screen) {
                app.press = App::Press{true, screen, px, py};
                if (screen == kPressBattle && battleMenuPress(app)) battlePressDown(app, px, py); // (where it went down: drags, swipes)
            }
            break;
        }
        if (app.staffRoll.open) { // _pad_chk_updw_box(-16, -32, 512, 384): the end card's tap
            staffRollTap(app);
            break;
        }
        if (app.mapScreen.open) { // _pad_chk_updw_box(0, 0, 480, 320) trg: a touch lifting anywhere closes it (pressRelease)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            app.press = App::Press{true, kPressMap, event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                                   event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f)};
            break;
        }
        if (app.mode == Mode::Maps) { // the field menu's corner button and bar
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            if (fieldMenuClick(app, event->button.x * kx, event->button.y * ky)) break;
            if (puzzle::click(app, event->button.x * kx, event->button.y * ky)) break; // a tap on a block
            if (touchPadDown(app, event->button.x * kx, event->button.y * ky)) break; // the pad, the "!" button
        }
        if (app.mode == Mode::Maps && app.runner.running() && app.windowTex.id) {
            // A scene: the skip button (top right) fast-forwards it; a tap elsewhere turns the page
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            float lx, ly;
            app.renderer.toLogical(event->button.x * kx, event->button.y * ky, lx, ly);
            if (skipCorner(app, lx, ly)) {
                holdSkip(app, kSkipPointer, true);
                break;
            }
            if (app.choiceFlag >= 0) { // the Yes / No plates: held, answered as the touch lifts (pressRelease)
                app.press = App::Press{true, kPressChoice, event->button.x * kx, event->button.y * ky};
                break;
            }
            if (app.choiceFlag < 0 && !app.dialogue.empty()) {
                tapDialogue(app);
                break;
            }
            // (the script's tap, Call 2001: FUN_000250fc's SetVar(0, _pad_chk_trg_up()) - the lift; armed here,
            // set as the touch lifts)
            if (app.choiceFlag < 0) app.tapArmed = true;
        }
        if (app.mode == Mode::Textures) {
            // Touch also arrives as mouse events by default, so this covers Android
            int w = 0;
            SDL_GetWindowSize(app.window, &w, nullptr);
            step(app, event->button.x < w / 2 ? -1 : 1);
        } else {
            app.dragging = true;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button == SDL_BUTTON_LEFT && app.fingers.mouseHeld)
            app.fingers.mouseHeld = false, app.fingers.held = std::max(0, app.fingers.held - 1);
        holdSkip(app, kSkipPointer, false); // the finger off the skip corner
        if (app.pointerCancelled) { // cancellation is not a click or a puzzle release
            app.press = App::Press(), app.manualPointer = App::ManualPointer(), app.optionsGauge = App::OptGauge();
            app.tapArmed = false;
            break;
        }
        if (app.tapArmed) { // the script's tap (Call 2001: _pad_chk_trg_up) as the touch lifts - read in this frame alone
            app.tapArmed = false;
            if (app.choiceFlag < 0 && app.dialogue.empty()) app.tapPending = true;
        }
        if (app.manualPointer.down) { // the manual's list: a tap as it lifts, else the drag's end
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            manualPointerUp(app, event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                            event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f));
            break;
        }
        if (app.press.down) { // a menu's touch lifting: the control it lifts on (if the screen is still the one)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float px = event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f);
            const float py = event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f);
            const App::Press pr = app.press;
            app.press = App::Press();
            const bool same = pr.screen == kPressChoice ? app.mode == Mode::Maps && app.choiceFlag >= 0 && !app.optionsOpen
                              : pr.screen == kPressHistory ? app.scenariosOpen
                              : pr.screen == kPressOptions ? app.optionsOpen && !app.manualOpen
                              : pr.screen == kPressMap ? app.mapScreen.open : pressScreen(app) == pr.screen;
            // (_pad_chk_updw_box finds no lift in a frame the finger moved in: the screens of plates alone drop it; the
            // shop, the World Select, the last battle, the title and Options test it past their lists' / gauges' lifts;
            // the battle's _pad_chk_trg_up_box0 has no such test)
            const bool gated = pr.screen == kPressSave || pr.screen == kPressCharSelect || pr.screen == kPressResume ||
                               pr.screen == kPressChoice || pr.screen == kPressHistory || pr.screen == kPressMap || pr.screen == kPressQuit;
            if (same && !(gated && app.fingerMoved)) pressRelease(app, pr.screen, px, py);
            break;
        }
        if (app.campPointer.down) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            campPointerUp(app, event->button.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                          event->button.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f));
            break;
        }
        app.dragging = false;
        app.optionsBarDrag = false;
        touchPadUp(app);
        if (app.mode == Mode::Maps && app.puzzle.stage >= 0) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            puzzle::release(app, event->button.x * kx, event->button.y * ky);
        }
        break;
    case SDL_EVENT_FINGER_DOWN: // (the touches as such: ScrollCamera counts them; their mouse events do the rest)
        ++app.fingers.held, ++app.fingers.fresh;
        app.fingers.x = event->tfinger.x * float(app.renderer.frameWidth());
        app.fingers.y = event->tfinger.y * float(app.renderer.frameHeight());
        break;
    case SDL_EVENT_FINGER_UP:
        app.fingers.held = std::max(0, app.fingers.held - 1);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        // touchesMoved: a held touch's way (App::fingerMoved) - a touch's only (SDL's touch-made mouse events): a real
        // mouse's jitter during a click mustn't drop it
        if ((app.press.down || app.campPointer.down) && event->motion.which == SDL_TOUCH_MOUSEID) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float fx = event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f);
            const float fy = event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f);
            if (!app.touchSlid) { // (a finger's tremble within the slop isn't a move: #18)
                float dx0, dy0, dx1, dy1;
                app.renderer.toLogical(app.touchDownPx, app.touchDownPy, dx0, dy0);
                app.renderer.toLogical(fx, fy, dx1, dy1);
                app.touchSlid = std::hypot(dx1 - dx0, dy1 - dy0) > App::kTouchSlop;
            }
            if (app.touchSlid &&
                (app.press.down ? fx != app.press.px || fy != app.press.py : fx != app.campPointer.curPx || fy != app.campPointer.curPy))
                app.fingerMoved = true;
        }
        if (app.press.down) { // (the held control follows the finger)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            app.press.px = event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f);
            app.press.py = event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f);
            if (app.press.screen == kPressOptions && app.optionsOpen) optionsPointerMove(app, app.press.px, app.press.py); // (a gauge held)
        }
        if (app.mode == Mode::Maps && app.puzzle.pkHeld && (event->motion.state & SDL_BUTTON_LMASK)) {
            int ww = 0, wh = 0; // the held block's touch: the detector follows it
            SDL_GetWindowSize(app.window, &ww, &wh);
            puzzle::drag(app, event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f),
                         event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f));
        }
        if (app.mode == Mode::Maps && app.runner.running() && !app.quitAsk && (event->motion.state & SDL_BUTTON_LMASK)) {
            // (pad_chk_circle tests where the held touch is now: one slid off the corner stops the
            // skip, one slid onto it starts it - not under Quit's question)
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            float lx, ly;
            app.renderer.toLogical(event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f),
                                   event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f), lx, ly);
            holdSkip(app, kSkipPointer, skipCorner(app, lx, ly));
        }
        if (app.manualPointer.down) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            manualPointerMove(app, event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                              event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f));
            break;
        }
        if (app.campPointer.down) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            campPointerMove(app, event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / ww : 1.0f),
                            event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / wh : 1.0f));
            break;
        }
        if (app.optionsOpen && app.optionsBarDrag) { // the scroll bar's thumb follows
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            float lx, ly, mx, my;
            app.renderer.toLogical(event->motion.x * (ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f),
                                   event->motion.y * (wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f), lx, ly);
            menuPointFit(app, lx, ly, mx, my);
            optionsBarTo(app, my);
            break;
        }
        if (app.touchPad.down) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            const float kx = ww > 0 ? float(app.renderer.frameWidth()) / float(ww) : 1.0f;
            const float ky = wh > 0 ? float(app.renderer.frameHeight()) / float(wh) : 1.0f;
            touchPadMove(app, event->motion.x * kx, event->motion.y * ky);
        } else if (app.dragging && app.scenariosOpen) { // the chart follows the finger
            int wh = 0;
            SDL_GetWindowSize(app.window, nullptr, &wh);
            scenariosScrollBy(app, event->motion.yrel * (wh > 0 ? 768.0f / float(wh) : 1.0f));
            scenariosScrollSideways(app, event->motion.xrel * (wh > 0 ? 384.0f / float(wh) : 0.5f)); // (tex2d)
        } else if (app.dragging && app.mode != Mode::Textures) {
            app.yaw -= event->motion.xrel * 0.01f;
            app.pitch = std::clamp(app.pitch + event->motion.yrel * 0.01f, -1.5f, 1.5f);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (app.optionsOpen && !app.resetAsk) { optionsScrollBy(app, event->wheel.y > 0 ? -1 : event->wheel.y < 0 ? 1 : 0); break; }
        if (app.campOpen) { campScrollBy(app, event->wheel.y > 0 ? -1 : event->wheel.y < 0 ? 1 : 0); break; }
        if (app.scenariosOpen) { scenariosScrollBy(app, event->wheel.y * 96); break; }
        if (app.manualOpen) { // (the port's wheel: a row, stopping at the ends - as the Camp's)
            if (app.manualMsg.state == 0 && !app.manualOut) manualScrollBy(app, event->wheel.y > 0 ? -1 : event->wheel.y < 0 ? 1 : 0);
            break;
        }
        app.zoom = std::clamp(app.zoom * (event->wheel.y > 0 ? 0.9f : 1.1f), 0.1f, 10.0f);
        break;
    default:
        break;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* state) {
    if (!consumeGraphicsReset(*static_cast<App*>(state))) return SDL_APP_FAILURE;
    { // In the background (a phone's): nothing drawn - iOS refuses a background app's GPU work, and the device it
      // leaves draws nothing again (the user's iPhone: the picture frozen on return, the game running on beneath it).
      // The game's clock is stopped meanwhile (LifecycleClock). Back in front: the window's surface made anew
        App& a = *static_cast<App*>(state);
        if (a.clock.backgrounded()) {
            SDL_Delay(20);
            return SDL_APP_CONTINUE;
        }
        static Uint64 resumes = 0;
        if (const Uint64 n = a.clock.resumes(); n != resumes) {
            resumes = n;
            a.renderer.surfaceChanged();
            SDL_Log("lifecycle: back from the background (%llu), the drawing surface made anew", (unsigned long long)n);
        }
    }
    consumeInputCancel(*static_cast<App*>(state));
    static_cast<App*>(state)->sound.update();
    App& app = *static_cast<App*>(state);
    const float activeDt = app.clock.step();
    padStep(app, activeDt);
    // (FUN_0001d044 at _gameapp_prc's end: the finger's way since the last frame cleared - App::fingerMoved)
    for (app.fingerClock += activeDt; app.fingerClock >= 1.0f / kFramesPerSecond; app.fingerClock -= 1.0f / kFramesPerSecond)
        app.fingerMoved = false;
    pressCountStep(app, activeDt);
    { // Options' Cheats outside the battles' own rules: the Oz held at the most, the pair's HP / MP full (-1)
        if (app.cheats.oz) app.game.oz = cr::kMaxOz;
        if (app.cheats.hp || app.cheats.mp)
            for (cr::PartyMember& m : app.game.party) {
                if (app.cheats.hp) m.hp = -1;
                if (app.cheats.mp) m.mp = -1;
            }
    }
    stickPointerStep(app, activeDt);
    app.music.update(activeDt);
    // the frame rate's limit: each frame no sooner than its slot (vsync may hold it longer)
    if (app.video.frameLimit > 0) {
        static Uint64 next = 0;
        const Uint64 period = SDL_NS_PER_SECOND / Uint64(app.video.frameLimit), t = SDL_GetTicksNS();
        if (next > t && next - t <= period) SDL_DelayPrecise(next - t);
        next = std::max(next, t) + period; // (after a stall: from now, no catching up)
    }
    drawFrame(app);
    if (SDL_getenv("CR_FPS_LOG")) { // (debugging) the frames drawn a second, every two seconds
        static Uint64 since = SDL_GetTicksNS();
        static int frames = 0;
        ++frames;
        if (const Uint64 now = SDL_GetTicksNS(); now - since >= 2 * SDL_NS_PER_SECOND) {
            std::printf("fps: %.1f (limit %d)\n", double(frames) * 1e9 / double(now - since), app.video.frameLimit);
            std::fflush(stdout);
            frames = 0, since = now;
        }
    }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* state, SDL_AppResult) {
    auto* app = static_cast<App*>(state);
    if (!app) return;
    app->clock.stop();
    app->inputCancel.stop();
    // (the Progress Tracker: nothing new is written here - the original's ContData_Save, on
    // leaving, writes only the snapshot a scene's end or an encounter took (_ContData_Save_set's
    // pending mark 0x3f6), never the live state, so a game left mid-cutscene resumes at the last
    // scene's end; ours writes those snapshots as they are taken, the Vita's way)
    if (app->rendererReady) {
        app->renderer.destroy(app->currentTex);
        unloadModel(*app);
        app->sound.shutdown();
        unloadLoaded(*app, app->player);
        for (auto& [name, lm] : app->npcModels) unloadLoaded(*app, lm);
        for (auto& [id, lm] : app->effectModels) unloadLoaded(*app, lm);
        app->hud.destroy(app->renderer);
        app->dialogueHud.destroy(app->renderer);
        app->optionsHud.destroy(app->renderer);
        app->renderer.destroy(app->windowTex);
        app->promptHud.destroy(app->renderer);
        app->itemHud.destroy(app->renderer);
        app->renderer.shutdown();
    }
    if (app->window) SDL_DestroyWindow(app->window);
    delete app;
}
