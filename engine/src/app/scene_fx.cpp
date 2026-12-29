#include "app/app.hpp"

namespace crapp {

// ---- Scene effects (ScnEffectRead / ScnEffectStart / ScnEffectProc) ----
// A dungeon's weather: call 2020 loads its set's textures into Tex2d slots 49..72 (the "(128)"
// copies are the battles'), call 2009 turns effect n on or off. Every frame each effect on draws
// its layers: 512 x 384 windows of a wrapping texture over the whole screen (tex2d_add at
// (-16, -32) in the iPhone's 480 x 320 space, which the iPad centres in its 512 x 384), one texel
// to a menu unit, moving by fixed steps each frame and by half the field's scroll the other way;
// some layers' alpha breathes (UpdateRandom: fade in to 255, hold a random while, fade out,
// hold). In battles (G+0x2c0 bit 5 instead of the field's bit 6) the weather uses the "(128)"
// copies, each in the slot after its own, with no field scroll. Effects 6..8 / 12..20 are the
// tower's Space backdrop (ScnEffProc_Space_Stop / Up / Down, variants 0..2): set 4's 512 x 1024
// paintings drawn screen-fixed at the back (z -1998), scrolling up or down, the later variants
// with their fog drifting both ways over the top 256 rows. Effect 1: the concentration lines
// (syuutyuusen), every other frame.
namespace scenefx {
struct SetTexture { int set; const char* file; int slot; };
constexpr SetTexture kSetTextures[] = {
    {0, "d0101_snow", 61}, {0, "d0101_fog", 64}, {0, "d0117_fog", 51},
    {0, "d0101_snow(128)", 62}, {0, "d0101_fog(128)", 65}, {0, "d0117_fog(128)", 52},
    {1, "d0201_sun", 69}, {1, "d0209_fog", 53}, {1, "d0209_fog(128)", 54},
    {2, "d0307_fog", 49}, {2, "d0307_fog(128)", 50},
    {3, "d0401_rain01", 55}, {3, "d0401_rain02", 57}, {3, "d0401_fog", 59},
    {3, "d0401_rain01(128)", 56}, {3, "d0401_rain02(128)", 58}, {3, "d0401_fog(128)", 60},
    {4, "d0501-b00a00", 66}, {4, "d0507-b00a00", 67}, {4, "d0511-b00a00", 68}, {4, "d0507_fog", 71}, {4, "d0511_fog", 72},
    {5, "p0001_fog", 70},
};
// UpdateRandom's channels as each effect sets them up (marker = the effect that did)
struct ChannelInit { int inc, fadeIn, fadeOut, hold2, alpha; };
} // namespace scenefx

void loadSceneEffectSet(App& app, int set) {
    App::SceneFx& fx = app.fx;
    set = std::clamp(set, 0, 5);
    if (fx.set == set) return;
    for (cr::Texture& t : fx.tex) app.renderer.destroy(t);
    fx.set = set;
    for (const auto& st : scenefx::kSetTextures) {
        if (st.set != set) continue;
        cr::Image img;
        if (loadImage(app, std::string(st.file) + ".mct", img)) fx.tex[size_t(st.slot - 49)] = app.renderer.upload(img);
    }
}

void endSceneEffects(App& app) { // ScnEffectEnd (and the textures with it)
    for (cr::Texture& t : app.fx.tex) app.renderer.destroy(t);
    const uint32_t rng = app.fx.rng;
    app.fx = App::SceneFx();
    app.fx.rng = rng;
}

void setSceneEffect(App& app, bool on, int id) { // ScnEffectStart / ScnEffectStop
    if (id < 0 || id >= 21) return;
    App::SceneFx& fx = app.fx;
    if (on && !fx.on[size_t(id)]) { fx.timerA[size_t(id)] = fx.timerB[size_t(id)] = 0; }
    fx.on[size_t(id)] = on;
}

// The effect's channels, set up the first time it runs (its marker)
void initSceneChannels(App& app, int id) {
    using scenefx::ChannelInit;
    App::SceneFx& fx = app.fx;
    const int marker = id == 9 ? 2 : id; // effect 9 shares effect 2's setup
    std::vector<ChannelInit> init;
    int holdMin = 60, holdMax = 120;
    if (marker == 2) init = {{3, 40, 40, 60, 135}, {3, 40, 40, 60, 135}};
    else if (marker == 4) init = {{5, 40, 40, 30, 55}, {3, 40, 40, 30, 135}};
    else if (marker == 5) { init = {{5, 40, 40, 30, 55}, {1, 120, 120, 60, 135}, {1, 120, 120, 60, 135}}; holdMin = 120; holdMax = 240; }
    else return;
    bool any = false;
    for (size_t c = 0; c < init.size(); ++c) {
        App::SceneFx::Channel& ch = fx.ch[c];
        if (ch.marker == marker) continue;
        any = true;
        ch = App::SceneFx::Channel();
        ch.marker = marker;
        ch.inc = init[c].inc;
        ch.fadeIn = init[c].fadeIn;
        ch.fadeOut = init[c].fadeOut;
        ch.hold2 = init[c].hold2;
        ch.alpha = init[c].alpha;
    }
    if (any) { fx.holdMin = holdMin; fx.holdMax = holdMax; }
}

// UpdateRandom: channels 0 and 1 (2 keeps its starting alpha)
void updateSceneChannels(App& app) {
    App::SceneFx& fx = app.fx;
    for (int c = 0; c < 2; ++c) {
        App::SceneFx::Channel& ch = fx.ch[c];
        switch (ch.state) {
        case 0:
            ch.alpha = (ch.alpha + ch.inc) & 255;
            if (++ch.count == ch.fadeIn) {
                ch.count = 0;
                ch.state = 1;
                fx.rng = fx.rng * 1103515245u + 12345u;
                const int span = std::max(1, fx.holdMax - fx.holdMin);
                ch.holdLen = int((fx.rng >> 16) % uint32_t(span)) + fx.holdMin;
            }
            break;
        case 1: if (++ch.count == ch.holdLen) { ch.count = 0; ch.state = 2; } break;
        case 2:
            ch.alpha = (ch.alpha - ch.inc) & 255;
            if (++ch.count == ch.fadeOut) { ch.count = 0; ch.state = 3; }
            break;
        default: if (++ch.count == ch.hold2) { ch.count = 0; ch.state = 0; } break;
        }
    }
}

// One 20 Hz frame of every effect on: the channels, then the counters (as ScnEffectProc: drawn first)
// Effects 2..5, 9 and 11 run (and draw) only with the Options' Environment Effects on
// (__GetScreenEffectState, G+0x31dd4 - the option's +0x37); so do the tower's fogs
bool weatherEffect(int id) { return (id >= 2 && id <= 5) || id == 9 || id == 11; }

void stepSceneEffects(App& app) {
    App::SceneFx& fx = app.fx;
    for (int id = 0; id < 21; ++id) {
        if (!fx.on[size_t(id)]) continue;
        if (!app.environmentEffects && weatherEffect(id)) continue;
        int& a = fx.timerA[size_t(id)];
        int& b = fx.timerB[size_t(id)];
        switch (id) {
        case 1: a ^= 1; break; // the concentration lines: every other frame (G + 0x184)
        case 2: initSceneChannels(app, 2); updateSceneChannels(app); if (++a > 512) a = 0; break;
        case 3: if (++a > 400) a = 0; if (++b > 440) b = 0; break;
        case 4: initSceneChannels(app, 4); updateSceneChannels(app); if (++a > 200) a = 0; break;
        case 5: initSceneChannels(app, 5); updateSceneChannels(app); if (++a > 79) a = 0; if (++b >= 80) b = 0; break;
        case 9: initSceneChannels(app, 9); updateSceneChannels(app); if (++a > 120) a = 0; if (++b >= 181) b = 0; break;
        case 11: if (++a >= 241) a = 0; break;
        case 6: case 12: case 15: case 18: // Space_Stop
        case 7: case 13: case 16: case 19: // Space_Up
        case 8: case 14: case 17: case 20: { // Space_Down
            const int kind = id <= 8 ? id - 6 : (id - 12) % 3;
            if (kind == 1 && ++fx.spaceRise > 2000) fx.spaceRise = 0;
            if (kind == 2 && --fx.spaceRise > 2000) fx.spaceRise = 0;
            if (++fx.spaceDrift > 480) fx.spaceDrift = 0;
            break;
        }
        default: break;
        }
    }
}

// The Space backdrop's variant for effect id (0: d0501, 1: d0507, 2: d0511), -1 not a Space one
int spaceVariant(int id) {
    if (id >= 6 && id <= 8) return 0;
    if (id >= 12 && id <= 14) return 1;
    if (id >= 15 && id <= 20) return 2;
    return -1;
}


void drawSpaceBackdrop(App& app, bool battle) {
    const App::SceneFx& fx = app.fx;
    if (fx.set != 4) return;
    const float sx = battle ? 0.0f : app.scroll.offX * 0.5f;
    cr::Renderer& r = app.renderer;
    r.setOrigin(r.uiX());
    for (int id = 0; id < 21; ++id) {
        const int k = spaceVariant(id);
        if (k < 0 || !fx.on[size_t(id)]) continue;
        const float drift = float(fx.spaceDrift) * 1.066f;
        drawSceneLayer(app, 66 + k, -16, -32, 512, 384, 0, float(fx.spaceRise) * 1.024f, 255);
        if (k > 0 && app.environmentEffects) { // its fog, both ways
            drawSceneLayer(app, 70 + k, -16, -32, 512, 256, drift - sx, 0, 255);
            drawSceneLayer(app, 70 + k, -16, -32, 512, 256, -drift - sx, 0, 255);
        }
    }
}

// A layer: the texture's (u, v) window, wrapping, over menu rectangle (x, y, w, h) (tex2d units:
// 480 x 320 space, so +16 / +32 to the 512 x 384 menu units, doubled on screen); the screen's
// extra width (widescreen) gets more of the texture
void drawSceneLayer(App& app, int slot, float x, float y, float w, float h, float u, float v, int alpha) {
    const cr::Texture& t = app.fx.tex[size_t(std::clamp(slot - 49, 0, 23))];
    if (!t.id || alpha <= 0) return;
    cr::Renderer& r = app.renderer;
    const float extra = r.uiX() / 2; // menu units beyond the 512 at each side
    float mx = x + 16, my = y + 32;
    if (w >= 512) { mx -= extra; u -= extra; w += 2 * extra; }
    const float tw = float(t.width), th = float(t.height);
    const float a = float(alpha) / 255.0f;
    // Tiles of the texture's period: up to a 3 x 3 grid for a screen-sized window
    const float u0 = u - std::floor(u / tw) * tw, v0 = v - std::floor(v / th) * th;
    for (float dy = 0; dy < h;) {
        const float vv = std::fmod(v0 + dy, th), sh = std::min(th - vv, h - dy);
        for (float dx = 0; dx < w;) {
            const float uu = std::fmod(u0 + dx, tw), sw = std::min(tw - uu, w - dx);
            r.drawQuadUV(t, (mx + dx) * 2, (my + dy) * 2, sw * 2, sh * 2, uu, vv, sw, sh, 1, 1, 1, a);
            dx += sw;
        }
        dy += sh;
    }
}

// ScnEffectProc's draws, by effect number; sx, sy = half the field's scroll. In a battle the
// weather (effects 2..5, 9) draws the "(128)" copy in the next slot, and nothing scrolls
void drawSceneEffects(App& app, bool battle) {
    const App::SceneFx& fx = app.fx; // (effect 1 needs no set read)
    const float sx = battle ? 0.0f : app.scroll.offX * 0.5f, sy = battle ? 0.0f : app.scroll.offY * 0.5f;
    const int bo = battle ? 1 : 0; // the "(128)" copies' slot
    cr::Renderer& r = app.renderer;
    r.setOrigin(r.uiX());
    for (int id = 0; id < 21; ++id) {
        if (!fx.on[size_t(id)]) continue;
        if (!app.environmentEffects && weatherEffect(id)) continue;
        const float a = float(fx.timerA[size_t(id)]), b = float(fx.timerB[size_t(id)]);
        const int ch0 = fx.ch[0].alpha, ch1 = fx.ch[1].alpha, ch2 = fx.ch[2].alpha;
        switch (id) {
        case 1: { // syuutyuusen's concentration lines on alternate frames: four mirrored quarters
            // (_bkanTexUv: each tex2d (x - 16, y - 32) its own (u, v) and size, z -50)
            if (!(fx.timerA[1] & 1)) break;
            static bool hd = true;
            if (!app.speedLinesTex.id) {
                cr::Image img;
                hd = loadImage(app, "syuutyuusen_hd.mct", img); // (1.0.1's; 2.2.0's data has syuutyuusen.mct alone)
                if (hd || loadImage(app, "syuutyuusen.mct", img)) app.speedLinesTex = app.renderer.upload(img);
            }
            if (!app.speedLinesTex.id) break;
            // (1.0.1's quarters of the 512-wide _hd sheet; 2.2.0's 0xbcf40 (ScnEffectProc 62268-62278) of its 256 x 256
            // sheet's 240 x 160 corner - the iPhone's screen quarter)
            static const int kUvHd[4][4] = {{0, 0, 256, 192}, {256, 0, -256, 192}, {256, 192, -256, -192}, {0, 192, 256, -192}};
            static const int kUv220[4][4] = {{0, 0, 240, 160}, {240, 0, -240, 160}, {240, 160, -240, -160}, {0, 160, 240, -160}};
            const float k = float(app.speedLinesTex.width) / 256.0f, extra = r.uiX(); // (widescreen: the outer halves stretched over the sides)
            for (const auto& q : hd ? kUvHd : kUv220) // (a negative size flips the uv only)
                r.drawQuadUV(app.speedLinesTex, q[0] ? 512.0f : -extra, q[1] ? 384.0f : 0.0f, 512 + extra, 384, q[0] * k, q[1] * k, q[2] * k,
                             q[3] * k);
            break;
        }
        case 2: // d0307_fog: two layers, breathing
            drawSceneLayer(app, 49 + bo, -16, -32, 512, 384, a - sx, 0.5f * a - sy, ch0);
            drawSceneLayer(app, 49 + bo, -16, -32, 512, 384, a + 128 - sx, 384 - 0.5f * a - sy, ch1);
            break;
        case 3: // d0117_fog: two layers drifting apart
            drawSceneLayer(app, 51 + bo, -16, -32, 512, 384, -0.64f * a - sx, 0.64f * a - sy, 255);
            drawSceneLayer(app, 51 + bo, -16, -32, 512, 384, 0.5818182f * b - sx, 0.5818182f * b - sy, 255);
            break;
        case 4: // rain: two sheets of streaks, then fog
            drawSceneLayer(app, 55 + bo, -16, -32, 512, 384, 0, -51.2f * a - sy, ch0);
            drawSceneLayer(app, 57 + bo, -16, -32, 512, 384, -13.251f * a - sx, -49.455f * a - sy, ch1);
            drawSceneLayer(app, 59 + bo, -16, -32, 512, 384, -1.28f * a - sx, 1.28f * a - sy, 255);
            break;
        case 5: // snow: d0101_fog, then two sheets of flakes
            drawSceneLayer(app, 64 + bo, -16, -32, 512, 384, -6.4f * a - sx, 3.2f * a - sy, ch0);
            drawSceneLayer(app, 61 + bo, -16, -32, 512, 384, -12.8f * b - sx, -12.8f * b - sy, ch1);
            drawSceneLayer(app, 61 + bo, -16, -32, 512, 384, 128 - 6.4f * b - sx, -6.4f * b - sy, ch2);
            break;
        case 9: // d0209_fog: two layers, breathing
            drawSceneLayer(app, 53 + bo, -16, -32, 512, 384, -2.1333333f * a - sx, -2.1333333f * a - sy, ch0);
            drawSceneLayer(app, 53 + bo, -16, -32, 512, 384, 128 - 1.4222222f * b - sx, -1.4222222f * b - sy, ch1);
            break;
        case 10: drawSceneLayer(app, 69, -16, -32, 512, 320, 0, 0, 255); break; // the sun's glare
        case 11: // p0001_fog, the puzzle rooms' clouds: (-16, 128) 512 x 256 on the iPad (1.0.1 HD); off the
            // iPad the band's top at tex2d y 64 - 2.2.0's _ScnEffectProc 0x63424, Android 1.1.1's 64 - c9a3a
            // (FUN_0003dd98; c9a3a = -oy / scale): the texture's dense bottom on the screen's
            drawSceneLayer(app, 70, -16, r.phoneLayout() ? 64 + androidEdgeY(app) : 128.0f, 512, 256, 2.1333333f * a - sx, 0, 255);
            break;
        default: break;
        }
    }
}

// ---- The field camera's scroll (FieldCamera::setScrollPlayer / setScroll2D / setScroll3D, ScrollAutoCtl) ----
// fldread_prc doubles each field's view on the iPad (the stage record's viewW / viewH and the
// painting's rect), so a 1024 x 1024 painting covers 2048 x 2048 screen pixels, two to a texel.
// FieldCamera::setCamera3D puts the 3D viewport (the view) at the screen's centre plus the
// offset. With the camera on the player (CameraPlayer, FieldScene::updateCamera) the offset
// centres the player's head (position + 7 + record +70) every frame, within the painting's rect;
// with it free (CameraFree) the scripts move it: FrmAdjCam slides to a shot's (x, y), FrmPanCam
// slides by twice its (dx, dy), FrmSetCam centres the view (SetScroll 0, 0: on the field it is a 3D
// camera op), Mapscroll centres an NPC or a view pixel.
bool paintedField(const App& app) {
    return app.mode == Mode::Maps && app.showBackground && app.background.id && app.haveStageCam;
}
bool scrollingField(const App& app) { return paintedField(app); }
// The stage view on the screen (FieldCamera::setCameraBack / setCamera3D's viewport): the record's
// view doubled (fldread_prc - the iPad, the Vita always, the iPhone on Retina), that many of the
// device's pixels - so on the 768-tall logical screen, x 768 / the device's height: the iPad's 768
// (x 1), the iPhone's Retina 640 (x 1.2), the Android release's 720 (x 16/15), the Vita's 544
// (the Vita copy as the game, its own layout: x 768 / 544)
bool vitaLayout(const App& app) { return app.vitaOnly && app.video.layout == 0; } // (the Vita copy as the game)
float fieldViewScale(const App& app) {
    if (vitaLayout(app)) return 768.0f / 544.0f;
    if (app.renderer.androidScreen()) return cr::Renderer::kAndroidScale;
    if (app.renderer.phoneLayout()) return cr::Renderer::kPhoneScale;
    return 1.0f;
}
float fieldViewW(const App& app) { return 2.0f * fieldViewScale(app) * float(app.stageCam.viewWidth > 0 ? app.stageCam.viewWidth : 1024); }
float fieldViewH(const App& app) { return 2.0f * fieldViewScale(app) * float(app.stageCam.viewHeight > 0 ? app.stageCam.viewHeight : 1024); }
// Painted Rooms: Fill (the port's): the view zoomed until the painting's rect covers the screen - 1
// in the original presentation, or where the rect already covers it
float fieldFillZoom(const App& app) {
    if (app.video.paintings != 1 || !app.haveStageCam) return 1;
    const float SW = app.renderer.screenW(), H = cr::Renderer::kLogicalH;
    const int* rc = app.stageCam.rect;
    const bool haveRect = rc[2] > 0 && rc[3] > 0;
    const float d = 2.0f * fieldViewScale(app); // (the rect in the record's view pixels: doubled, on this screen)
    const float rw = haveRect ? d * float(rc[2]) : fieldViewW(app), rh = haveRect ? d * float(rc[3]) : fieldViewH(app);
    return std::max(1.0f, std::max(SW / std::max(rw, 1.0f), H / std::max(rh, 1.0f)));
}

cr::Mat4 stageViewProjection(const App& app) {
    const cr::StageCamera& sc = app.stageCam;
    const float aspect = sc.viewHeight > 0 ? float(sc.viewWidth) / float(sc.viewHeight) : 1.0f;
    return cr::Mat4::perspective(sc.fovDegrees * 3.14159265f / 180.0f, aspect, 10.0f, 4000.0f) *
           cr::Mat4::lookAt({sc.eye[0], sc.eye[1], sc.eye[2]}, {sc.target[0], sc.target[1], sc.target[2]}, {0, 1, 0});
}

// Where world point p falls in the (doubled) view, in pixels from its top-left
bool fieldViewPoint(const App& app, const cr::Vec3& p, float& vx, float& vy) {
    const cr::Mat4 vp = stageViewProjection(app);
    const float* m = vp.m;
    const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
    if (w <= 1e-4f) return false;
    vx = ((m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12]) / w * 0.5f + 0.5f) * fieldViewW(app);
    vy = (0.5f - (m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13]) / w * 0.5f) * fieldViewH(app);
    return true;
}

// FieldCamera::setScroll2D: centre view pixel (vx, vy), kept inside the painting's rect (a
// screen's half from its edges; a rect narrower than the screen stays centred); the offset
// moves `rate` of the way there
void scrollFieldTo(App& app, float vx, float vy, float rate) {
    const float V = fieldViewW(app), Vh = fieldViewH(app);
    const float fz = fieldFillZoom(app); // (Fill: less of the view on the screen)
    const float SW = app.renderer.screenW() / fz, H = cr::Renderer::kLogicalH / fz;
    const int* rc = app.stageCam.rect;
    const bool haveRect = rc[2] > 0 && rc[3] > 0;
    const float d = 2.0f * fieldViewScale(app); // (the rect in the record's view pixels: doubled, on this screen)
    const float rx = haveRect ? d * float(rc[0]) : 0, ry = haveRect ? d * float(rc[1]) : 0;
    const float rw = haveRect ? d * float(rc[2]) : V, rh = haveRect ? d * float(rc[3]) : Vh;
    auto axis = [](float v, float lo, float len, float screen) {
        return len <= screen ? lo + len / 2 : std::clamp(v, lo + screen / 2, lo + len - screen / 2);
    };
    // (FieldCamera::calcScroll 39301-39338 takes the lower limit, then the upper: a rect shorter than the
    // screen - t0107 / t0137's 640 on a 768 screen, as on the iPad - has the screen's top on its top. Across,
    // the same rule would put a narrow rect's right edge on the screen's: only screens wider than 4:3
    // meet that, and there the port keeps its painting centred)
    const float cy = rh <= H ? ry + H / 2 : axis(vy, ry, rh, H);
    const float tx = V / 2 - axis(vx, rx, rw, SW), ty = cy - Vh / 2;
    if (SDL_getenv("CR_SCROLL_DEBUG")) std::printf("scroll clamp: screen %.0f x %.0f, view %.0f x %.0f, rect %.0f %.0f %.0f %.0f\n", SW, H, V, Vh, rx, ry, rw, rh);
    app.scroll.offX += (tx - app.scroll.offX) * rate;
    app.scroll.offY += (ty - app.scroll.offY) * rate;
}

// FieldCamera::setScrollPlayer, every frame while the camera follows the player: 0.3 of the way a
// 20 Hz frame (FUN_0001d244 14783-14789: rate 0x3e99999a), all the way on the scene's entry (state 3,
// 14980: 1.0) - here as the same ease over `dt` seconds of shown frames
void followPlayerScroll(App& app, float dt) {
    if (!scrollingField(app) || app.cam.free || !app.havePlayer) return;
    if (app.puzzle.stage >= 0 && app.puzzle.scroll.state == 1) return; // (ScrollCamera's: FieldCamera + 0 cleared, the view held where it was taken)
    app.scroll.scripted = false;
    const cr::Vec3 head = shownWalker(app).pos + cr::Vec3{0, 7.0f + float(app.stageCam.lookHeight), 0};
    float vx = 0, vy = 0;
    const float rate = dt <= 0 || !app.scroll.followed ? 1.0f : 1.0f - std::pow(0.7f, dt * float(kFramesPerSecond));
    const bool seen = fieldViewPoint(app, head, vx, vy); // (false: the head on or behind the camera - vx / vy unset)
    if (seen) scrollFieldTo(app, vx, vy, rate), app.scroll.followed = true;
    if (SDL_getenv("CR_SCROLL_DEBUG")) {
        if (!seen) std::printf("scroll: head not projected (on or behind the camera), offset kept (%.0f, %.0f)\n", app.scroll.offX, app.scroll.offY);
        else
            std::printf("scroll: head view (%.0f, %.0f) of %.0f x %.0f, rect %d %d %d %d -> offset (%.0f, %.0f)\n", vx, vy,
                        fieldViewW(app), fieldViewH(app), app.stageCam.rect[0], app.stageCam.rect[1], app.stageCam.rect[2],
                        app.stageCam.rect[3], app.scroll.offX, app.scroll.offY);
    }
}

// ScrollAutoCtl, once a 20 Hz step with the camera free: the slide
void stepFieldScroll(App& app) {
    App::FieldScroll& fs = app.scroll;
    if (!fs.sliding) return;
    if (!scrollingField(app) || !app.cam.free) { fs.sliding = false; return; }
    ++fs.t;
    const float k = fs.frames > 0 ? std::min(1.0f, float(fs.t) / float(fs.frames)) : 1.0f;
    const float x = fs.fromX + (fs.toX - fs.fromX) * k, y = fs.fromY + (fs.toY - fs.fromY) * k;
    fs.curX = x, fs.curY = y;
    fs.offX = fs.offY = 0;
    scrollFieldTo(app, fieldViewW(app) / 2 - x, fieldViewH(app) / 2 + y, 1.0f);
    if (fs.t >= fs.frames) fs.sliding = false;
}

// The scripts' shots on a painted field: jump (frames 0) or slide to offset (x, y)
// A script's move (npc_autoctl_prc), a frame: true once it has arrived
bool stepMove(App& app, App::Move& m) {
    ++m.t;
    const float t = float(m.t) / float(m.frames);
    const cr::Vec3 p{m.from.x + (m.to.x - m.from.x) * t, m.from.y + (m.to.y - m.from.y) * t, m.from.z + (m.to.z - m.from.z) * t};
    const float yaw = m.yawFrom + (m.yawTo - m.yawFrom) * t;
    if (m.tilt)
        if (cr::FieldNpc* n = findNpc(app, m.npc))
            for (int k = 0; k < 2; ++k) n->tilt[k] = m.tiltFrom[k] + (m.tiltTo[k] - m.tiltFrom[k]) * t;
    if (m.npc == 0) setActor(app, m.npc, p, m.turn ? &yaw : nullptr, m.mode == 2);
    else { // (_npc_autoctl_prc 35193-35196, every frame of a move, every mode: _get_floor(.., 10) - the y the floor's only
        // within 20 of it (scriptFloor), else the move's own)
        cr::Vec3 at = p;
        float fy;
        if (scriptFloor(app, at, 10.0f, fy)) at.y = fy;
        setActor(app, m.npc, at, m.turn ? &yaw : nullptr, true);
    }
    return m.t >= m.frames;
}
bool stepRescale(App& app, App::Rescale& r) { // (npc_autoctl_prc mode 3: the scale in a straight line)
    ++r.t;
    const float t = float(r.t) / float(r.frames);
    if (cr::FieldNpc* n = findNpc(app, r.npc)) {
        for (int k = 0; k < 3; ++k) n->axes[k] = r.from[k] + (r.to[k] - r.from[k]) * t;
        for (auto& d : app.npcDraws)
            if (d.id == r.npc) d.world = npcWorld(*n);
    }
    return r.t >= r.frames;
}
void stepScriptCam(App& app) { // (EvAutoCtl / CvAutoCtl: camera moves are straight lines)
    if (app.cam.t >= app.cam.frames) return;
    App::ScriptCam& c = app.cam;
    ++c.t;
    const float t = float(c.t) / float(c.frames);
    c.eye = c.eyeFrom + (c.eyeTo - c.eyeFrom) * t;
    c.target = c.tgtFrom + (c.tgtTo - c.tgtFrom) * t;
}

void scriptFieldScroll(App& app, float x, float y, int frames) {
    App::FieldScroll& fs = app.scroll;
    x *= fieldViewScale(app), y *= fieldViewScale(app); // (the device's pixels of the doubled view)
    if (frames <= 0) {
        fs.sliding = false;
        fs.curX = x, fs.curY = y, fs.scripted = true;
        fs.offX = fs.offY = 0;
        scrollFieldTo(app, fieldViewW(app) / 2 - x, fieldViewH(app) / 2 + y, 1.0f);
        return;
    }
    fs.fromX = fs.scripted ? fs.curX : fs.offX;
    fs.fromY = fs.scripted ? fs.curY : fs.offY;
    fs.scripted = true;
    fs.toX = x;
    fs.toY = y;
    fs.t = 0;
    fs.frames = frames;
    fs.sliding = true;
    stepFieldScroll(app); // (ScrollAutoCtl's first step: this frame's, after the script - see stepEvents)
}

// ---- Video settings ----

// Resolutions offered (up to 3840x2160); the window list leaves out what doesn't fit the display
constexpr int kResolutions[][2] = {{1024, 768}, {1152, 768}, {1280, 720}, {1280, 960}, {1366, 768}, {1440, 960}, {1600, 900}, {1600, 1200},
                                   {1920, 1080}, {1920, 1440}, {2560, 1440}, {2880, 2160}, {3200, 1800}, {3840, 2160}};
constexpr int kRenderScales[] = {50, 67, 75, 100, 125, 150, 200};

// `key` ("\nname="): where its value starts, on the first line too (a file the launcher started) - none: null
const char* keyAt(const char* text, const char* key) {
    if (const char* at = SDL_strstr(text, key)) return at + SDL_strlen(key);
    return key[0] == '\n' && SDL_strncmp(text, key + 1, SDL_strlen(key + 1)) == 0 ? text + SDL_strlen(key + 1) : nullptr;
}
int keyValue(const char* text, const char* key, int fallback) {
    const char* at = keyAt(text, key);
    return at ? SDL_atoi(at) : fallback;
}

void loadVideo(App& app, const char* text) {
    App::Video& v = app.video;
    v.width = std::clamp(keyValue(text, "\nwidth=", v.width), 320, 3840);
    v.height = std::clamp(keyValue(text, "\nheight=", v.height), 240, 2160);
    v.display = v.savedDisplay = std::clamp(keyValue(text, "\ndisplay=", v.display), 0, 2);
    v.fullscreenKind = std::clamp(keyValue(text, "\nfullscreen_kind=", v.display ? v.display : v.fullscreenKind), 1, 2);
    v.widescreen = keyValue(text, "\nwidescreen=", v.widescreen) != 0;
    // painted_fill= 0 / 1 (Original / Fill); the old painted_rooms= (0 Original, 1 Whole, 2 Fill Width) and
    // zoom_paintings=: their Fill Width becomes Fill, Whole the original
    const int legacy = keyValue(text, "\npainted_rooms=", keyValue(text, "\nzoom_paintings=", 0) ? 2 : 0);
    v.paintings = std::clamp(keyValue(text, "\npainted_fill=", legacy == 2 ? 1 : 0), 0, 1);
    v.renderScale = std::clamp(keyValue(text, "\nrender_scale=", v.renderScale), 25, 400);
    v.msaa = std::clamp(keyValue(text, "\nmsaa=", v.msaa), 1, 8);
    v.vsync = keyValue(text, "\nvsync=", v.vsync) != 0;
    v.frameLimit = std::clamp(keyValue(text, "\nframe_limit=", v.frameLimit), 0, 1000);
    v.upscaler = std::clamp(keyValue(text, "\nupscaler=", v.upscaler), 0, kUpscalers - 1);
    v.upscaleMode = std::clamp(keyValue(text, "\nupscale_mode=", v.upscaleMode), 0, 4);
    v.sharpness = std::clamp(keyValue(text, "\nsharpness=", v.sharpness), 0, 100);
    v.hdTextures = keyValue(text, "\nhd_textures=", v.hdTextures) != 0;
    v.avoidCutout = keyValue(text, "\navoid_cutout=", v.avoidCutout) != 0;
    v.cutoutBars = keyValue(text, "\ncutout_bars=", v.cutoutBars) != 0;
    v.smoothModels = keyValue(text, "\nsmooth_models=", v.smoothModels);
    v.hdModels = keyValue(text, "\nhd_models=", v.hdModels) != 0;
    if (v.smoothModels != 2 && v.smoothModels != 3) v.smoothModels = 0;
    {
        const int a = keyValue(text, "\nanisotropy=", v.anisotropy);
        v.anisotropy = a >= 16 ? 16 : a >= 8 ? 8 : a >= 4 ? 4 : a >= 2 ? 2 : 1;
    }
    v.sharpTextures = keyValue(text, "\nsharp_textures=", v.sharpTextures) != 0;
    v.layout = std::clamp(keyValue(text, "\nlayout=", v.layout), 0, 3);
    app.showHud = keyValue(text, "\ncontrol_hints=", app.showHud) != 0;
    app.environmentEffects = keyValue(text, "\nenvironment_effects=", app.environmentEffects) != 0;
    app.lockOrientation = keyValue(text, "\nlock_orientation=", app.lockOrientation) != 0;
    app.lockLandscapeFlipped = keyValue(text, "\nlock_landscape_flipped=", app.lockLandscapeFlipped) != 0;
    if (const char* at = keyAt(text, "\npad_confirm=")) app.padConfirmEast = SDL_strncmp(at, "south", 5) != 0;
    app.fieldSpeed = std::clamp(keyValue(text, "\nfield_speed=", app.fieldSpeed), 1, 5);
    app.battleSpeed = std::clamp(keyValue(text, "\nbattle_speed=", app.battleSpeed), 1, 5);
}

// Keep the preferred landscape direction in the same settings file as the lock.
// SDL's hint constrains subsequent Android window updates; the Activity call
// applies the change immediately, without recreating the window or GL context.
void applyOrientation(App& app, bool captureDirection) {
    if (captureDirection && app.window) {
        const auto orientation = SDL_GetCurrentDisplayOrientation(SDL_GetDisplayForWindow(app.window));
        if (orientation == SDL_ORIENTATION_LANDSCAPE || orientation == SDL_ORIENTATION_LANDSCAPE_FLIPPED)
            app.lockLandscapeFlipped = orientation == SDL_ORIENTATION_LANDSCAPE_FLIPPED;
    }
    const char* hint = !app.lockOrientation ? "LandscapeLeft LandscapeRight" :
        app.lockLandscapeFlipped ? "LandscapeRight" : "LandscapeLeft";
    SDL_SetHint(SDL_HINT_ORIENTATIONS, hint);
#ifdef SDL_PLATFORM_ANDROID
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID method = cls ? env->GetMethodID(cls, "setOrientationLock", "(ZZ)V") : nullptr;
    if (method) env->CallVoidMethod(activity, method, jboolean(app.lockOrientation), jboolean(app.lockLandscapeFlipped));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "Could not apply the screen orientation lock");
    }
    if (cls) env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
#endif
}

#ifdef SDL_PLATFORM_ANDROID
// The camera cutout's safe insets from Android's DisplayCutout (GameActivity.cutoutInsets), the window's pixels;
// asked twice a second, kept between (false: not known)
static bool androidCutout(App&, float out[4]) {
    static float last[4] = {0, 0, 0, 0};
    static bool known = false;
    static Uint64 asked = 0;
    const Uint64 now = SDL_GetTicks();
    if (asked == 0 || now - asked >= 500) {
        asked = now;
        auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (env && activity) {
            jclass cls = env->GetObjectClass(activity);
            jmethodID method = cls ? env->GetMethodID(cls, "cutoutInsets", "()[I") : nullptr;
            auto arr = method ? static_cast<jintArray>(env->CallObjectMethod(activity, method)) : nullptr;
            if (env->ExceptionCheck()) env->ExceptionClear(), arr = nullptr;
            const bool wasKnown = known;
            known = false;
            if (arr && env->GetArrayLength(arr) == 4) {
                jint v[4];
                env->GetIntArrayRegion(arr, 0, 4, v);
                if (!wasKnown || v[0] != jint(last[0]) || v[1] != jint(last[1]) || v[2] != jint(last[2]) || v[3] != jint(last[3]))
                    SDL_Log("screen: Android's camera cutout %d,%d,%d,%d px (left, top, right, bottom)", int(v[0]), int(v[1]), int(v[2]), int(v[3]));
                for (int k = 0; k < 4; ++k) last[k] = float(v[k]);
                known = true;
            }
            if (arr) env->DeleteLocalRef(arr);
            if (cls) env->DeleteLocalRef(cls);
            env->DeleteLocalRef(activity);
        }
    }
    for (int k = 0; k < 4; ++k) out[k] = last[k];
    return known;
}
#endif

// Auto's layout on an iPhone or iPad: the screen in use - its short side under 540 points (an iPhone's
// 375..440, the iPhone Duo's cover screen 466) the iPhone layout, else (an iPad's 744 on, the Duo
// unfolded 626) the iPad's - the original's two releases' screens; a foldable changes it as it folds
// (SDL_AppEvent: the window resized)
bool smallScreen(const App& app) {
    if (const char* e = SDL_getenv("CR_SMALL_SCREEN"); e && *e) return SDL_atoi(e) != 0; // (tests: a phone's small screen on a desktop)
#ifdef SDL_PLATFORM_IOS
    int w = 0, h = 0;
    return app.window && SDL_GetWindowSize(app.window, &w, &h) && w > 0 && h > 0 && std::min(w, h) < 540;
#else
    (void)app;
    return false;
#endif
}
// (the Vita copy alone has its own layout - vitaLayout -, made for the Vita's small screen: never both - the
// iPhone layout's scaling over the Vita layout's placements put the iPhone Duo's script pictures off the painting)
bool autoPhoneLayout(const App& app) { return app.phoneData || (smallScreen(app) && !app.vitaOnly); }

// Window size / fullscreen mode and the renderer's options from app.video
void applyVideo(App& app) {
    App::Video& v = app.video;
    cr::Renderer& r = app.renderer;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    // (a phone's or tablet's: no resolution, window or aspect choice - the whole screen at its own pixels,
    // the picture widening to its shape; a settings file's other values, an older version's, set aside)
    v.display = 0, v.widescreen = true;
    r.setFillScreen(true);
#else
    r.setFillScreen(SDL_getenv("CR_PHONE_FILL") != nullptr); // (tests: a phone's fill on a desktop)
#endif
    r.setWidescreen(v.widescreen);
    r.setPhoneLayout(v.layout >= 2 || (v.layout == 0 && autoPhoneLayout(app))); // 2.2.0's screens (3:2)
    r.setAndroidScreen(v.layout == 3); // (the Android release's: docs/ANDROID.md)
    r.setRenderScale(v.renderScale / 100.0f);
    r.setSamples(v.msaa);
    r.setVSync(v.vsync);
    cr::UpscaleSettings up;
    up.mode = kUpscaler[std::clamp(v.upscaler, 0, kUpscalers - 1)];
    up.ratio = kUpscaleModes[std::clamp(v.upscaleMode, 0, 4)].ratio;
    up.sharpness = v.sharpness / 100.0f;
    r.setUpscaler(up);
    cr::TextureFiltering tf;
    tf.anisotropy = v.anisotropy;
    tf.sharp = v.sharpTextures;
    // (an upscaler's scene is smaller: the mips its output would take - DLSS's and FSR's advice)
    tf.lodBias = up.mode != cr::Upscaler::Off ? -std::log2(up.ratio) : 0.0f;
    r.setFiltering(tf);
    if (!app.window) return;
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    constexpr bool kPhone = true; // (a phone's or tablet's: the whole screen, the system's bars hidden - SDL's immersive mode)
#else
    constexpr bool kPhone = false;
#endif
    bool sized = false; // (a window's size asked for: a phone's, and a failed ask, have none to wait for)
    if (v.display == 0 && !kPhone) {
        SDL_SetWindowFullscreen(app.window, false);
        // The size in pixels: the window's in points, so divide by the display's density
        const float density = std::max(SDL_GetWindowPixelDensity(app.window), 0.25f);
        sized = SDL_SetWindowSize(app.window, int(v.width / density + 0.5f), int(v.height / density + 0.5f));
        if (!sized) SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "window size %dx%d: %s", v.width, v.height, SDL_GetError());
    } else {
        SDL_DisplayMode mode{};
        const bool exact = v.display == 1 &&
                           SDL_GetClosestFullscreenDisplayMode(SDL_GetDisplayForWindow(app.window), v.width, v.height, 0.0f,
                                                               true, &mode);
        SDL_SetWindowFullscreenMode(app.window, exact ? &mode : nullptr); // nullptr: borderless at the desktop's size
        SDL_SetWindowFullscreen(app.window, true);
    }
    SDL_SyncWindow(app.window);
    applyOrientation(app);
    // The window manager applies the size when it gets to it: wait for it (up to a second) so the
    // next frame, and captures, have it
    for (int i = 0; i < 50 && sized; ++i) {
        SDL_PumpEvents();
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(app.window, &pw, &ph);
        if (std::abs(pw - v.width) <= 2 && std::abs(ph - v.height) <= 2) break;
        SDL_Delay(20);
    }
    SDL_PumpEvents();
    if (SDL_getenv("CR_VIDEO_DEBUG")) {
        int w = 0, h = 0, pw = 0, ph = 0;
        SDL_GetWindowSize(app.window, &w, &h);
        SDL_GetWindowSizeInPixels(app.window, &pw, &ph);
        std::fprintf(stderr, "video: asked %dx%d, window %dx%d points, %dx%d pixels, density %g, driver %s\n", v.width,
                     v.height, w, h, pw, ph, SDL_GetWindowPixelDensity(app.window), SDL_GetCurrentVideoDriver());
    }
}

void stepChoice(int& value, const int* choices, int count, int dir) {
    int i = 0;
    while (i < count - 1 && choices[i] < value) ++i;
    if (choices[i] != value && dir < 0) ++i; // between two: step from the next one down
    value = choices[std::clamp(i + dir, 0, count - 1)];
}

// adjustVideo's settings: 0 resolution, 1 display, 2 aspect, 3 painted rooms, 4 render scale,
// 5 MSAA, 6 vsync, 7 the original presentation, 8 anti-aliasing (MSAA / FSR Native AA / DLAA),
// 9 upscaler, 10 upscale mode, 11 sharpness, 12 HD textures, 13 smoothed models, 14 layout,
// 15 the frame rate, 16 anisotropic filtering, 17 texture filtering

// Anti-aliasing choices: Off, MSAA 2 / 4 / 8, FSR (Native AA), DLSS (DLAA)
int aaChoice(const App::Video& v) {
    if (v.upscaler) return 3 + v.upscaler;
    return v.msaa >= 8 ? 3 : v.msaa >= 4 ? 2 : v.msaa >= 2 ? 1 : 0;
}

std::string aaName(const App::Video& v) {
    if (v.upscaler == 1) return v.upscaleMode == 0 ? "FSR Native AA" : "FSR 3.1";
    if (v.upscaler == 2) return v.upscaleMode == 0 ? "DLAA" : "DLSS";
    if (v.upscaler == 3) return v.upscaleMode == 0 ? "MetalFX AA" : "MetalFX";
    return v.msaa <= 1 ? std::string(tr("Off")) : std::to_string(v.msaa) + "x MSAA";
}

// F11 / Alt+Enter (a desktop's): windowed <-> fullscreen - the kind last chosen, borderless at first -,
// the Options' Display setting itself (shown there, saved)
void toggleFullscreen(App& app) {
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    App::Video& v = app.video;
    // (for this session only: settings.ini keeps Options' Display - savedDisplay - and fullscreen_kind, CRO-U #15)
    if (v.display) v.toggleKind = v.display;
    v.display = v.display ? 0 : std::clamp(v.toggleKind ? v.toggleKind : v.fullscreenKind, 1, 2);
    SDL_Log("display: %s (F11 / Alt+Enter, this session)", v.display == 0 ? "windowed" : v.display == 1 ? "fullscreen" : "borderless");
    applyVideo(app);
#else
    (void)app;
#endif
}

void adjustVideo(App& app, int row, int dir) {
    App::Video& v = app.video;
    switch (row) {
    case 0: { // resolution
        int i = 0;
        const int n = int(sizeof kResolutions / sizeof kResolutions[0]);
        for (int k = 0; k < n; ++k)
            if (kResolutions[k][0] == v.width && kResolutions[k][1] == v.height) i = k;
        SDL_Rect usable{0, 0, 3840, 2160};
        if (app.window) SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(app.window), &usable);
        const float density = app.window ? std::max(SDL_GetWindowPixelDensity(app.window), 0.25f) : 1.0f;
        for (int step = 0; step < n; ++step) {
            i = (i + dir + n) % n;
            const bool fits = v.display != 0 || (kResolutions[i][0] / density <= usable.w && kResolutions[i][1] / density <= usable.h);
            if (fits) break;
        }
        v.width = kResolutions[i][0];
        v.height = kResolutions[i][1];
        break;
    }
    case 1:
        v.display = v.savedDisplay = (v.display + dir + 3) % 3; // (Options': saved - F11's aren't)
        if (v.display) v.fullscreenKind = v.display, v.toggleKind = 0; // (F11's from now on)
        break;
    case 2: v.widescreen = !v.widescreen; break;
    case 3: v.paintings = (v.paintings + dir + 2) % 2; break;
    case 4: stepChoice(v.renderScale, kRenderScales, int(sizeof kRenderScales / sizeof kRenderScales[0]), dir); break;
    case 5: {
        static const int kMsaa[] = {1, 2, 4, 8};
        stepChoice(v.msaa, kMsaa, 4, dir);
        v.msaa = std::min(v.msaa, app.renderer.maxSamples());
        break;
    }
    case 6: v.vsync = !v.vsync; break;
    case 7: v = App::Video(); break; // the original presentation
    case 8: { // MSAA up to what the GPU has, then the temporal upscalers at native resolution
        const int maxMsaa = app.renderer.maxSamples();
        int c = aaChoice(v);
        for (int step = 0; step < 6; ++step) {
            c = (c + dir + 6) % 6;
            const int samples = c >= 1 && c <= 3 ? 1 << c : 1;
            if (samples <= maxMsaa) break;
        }
        if (c >= 4) {
            v.upscaler = c - 3;
            v.upscaleMode = 0;
        } else {
            v.upscaler = 0;
            v.msaa = c ? 1 << c : 1;
        }
        break;
    }
    case 9:
        do v.upscaler = (v.upscaler + dir + kUpscalers) % kUpscalers;
        while (!upscalerHere(v.upscaler));
        break;
    case 10: v.upscaleMode = (v.upscaleMode + dir + 5) % 5; break;
    case 11: v.sharpness = std::clamp(v.sharpness + dir * 5, 0, 100); break;
    case 14: v.layout = (v.layout + dir + 4) % 4; break;
    case 15: { // the frame rate: 30, 60, 120, 144, unlimited
        static const int kLimits[] = {30, 60, 120, 144, 0};
        int i = 0;
        while (i < 4 && kLimits[i] != v.frameLimit) ++i;
        v.frameLimit = kLimits[(i + dir + 5) % 5];
        break;
    }
    case 16: { // anisotropic filtering: off, 2x .. 16x (up to the GPU's)
        static const int kAniso[] = {1, 2, 4, 8, 16};
        int i = 0;
        while (i < 4 && kAniso[i] != v.anisotropy) ++i;
        const int most = std::max(app.renderer.maxAnisotropy(), 1);
        for (int step = 0; step < 5; ++step) {
            i = (i + dir + 5) % 5;
            if (kAniso[i] <= std::max(most, 1) || kAniso[i] == 1) break;
        }
        v.anisotropy = kAniso[i];
        break;
    }
    case 17: v.sharpTextures = !v.sharpTextures; break;
    case 18: v.hdModels = !v.hdModels; break; // (what loads from now on)
    case 13: v.smoothModels = (v.smoothModels == 0 ? (dir > 0 ? 2 : 3) : v.smoothModels == 2 ? (dir > 0 ? 3 : 0) : (dir > 0 ? 0 : 2)); break;
    case 12: { // HD textures: what loads from now on (the next room); the UI atlas at once
        v.hdTextures = !v.hdTextures;
        cr::Image wi;
        if (app.rendererReady && loadImage(app, "window_hd.mct", wi, &app.androidWindow)) {
            app.renderer.destroy(app.windowTex);
            app.windowTex = app.renderer.upload(wi);
            noteWindowAtlas(app, wi);
        }
        break;
    }
    default: break;
    }
    applyVideo(app);
    saveMix(app);
}


// ---- The Options screen ----
// Built from the original's pieces (__menuu_OptionPut: the "Options" plate, label bars, Check /
// On-Off / Japanese-English buttons, gauges, "n / m", Back), but organised by subject on three
// denser pages: rows 36 apart instead of 48, the controls at 85%, Back and the page number lower.
// The original's settings are all here (Instruction Manual, BGM, Sound Effects, Language,
// Environment Effects, Lock Screen Orientation, Return to Title / Reset Data), with their own
// labels in the game's language; ours are added beside them.

const char* const kOptionPageName[kOptionPages] = {N_("Game"), N_("Sound"), N_("Display"), N_("Detail"), N_("Graphics"), N_("Cheats")};

std::string sysLabel(const App& app, int id, const char* fallback) {
    const std::string t = sysText(app, id);
    return t.empty() ? fallback : t;
}

void saveImportAnswer(App& app, bool yes) {
    const bool finished = app.saveImport.state == vitaimport::Session::Result && app.saveImport.succeeded;
    // (the per-pair files are in place, but the save the game loads is data.dat: made anew from them inside the import -
    // under its lock, its marker still there, so a start finishes it if the game stops first -; one that can't be made
    // has the import taken back - the files it replaced put back from its backup -, so the earlier save and its resume
    // point stay in use, said so, and the title not restarted as if it were)
    app.saveImport.commit = [&app](const std::vector<std::string>& files, bool savedSince) { return commitVitaImport(app, files, savedSince); };
    app.saveImport.watch = {"data.dat"};
    app.saveImport.answer(yes, app.saveDirOverride.empty() ? cr::saveDir() : app.saveDirOverride);
    if (finished) {
        app.optionsOpen = false;
        app.trackerArmed = false;
        bootTitle(app);
    }
}


std::vector<OptRow> optionRows(App& app, int page) {
    std::vector<OptRow> rows;
    auto gauge = [&](const std::string& label, int* v, int sound) {
        OptRow r;
        r.label = label;
        r.kind = OptControl::Gauge;
        r.gauge = v;
        r.value = *v;
        r.sound = sound; // hear the new level
        r.act = [&app, v](int dir) {
            *v = std::clamp((*v + 5) / 10 * 10 + dir * 10, 0, 100); // (FUN_000493b4, the gauges: steps of 10)
            applyMix(app);
            saveMix(app);
        };
        rows.push_back(r);
    };
    auto onOff = [&](const std::string& label, bool* flag, std::function<void()> after) {
        OptRow r;
        r.label = label;
        r.kind = OptControl::Pair;
        r.words[0] = 33; // On
        r.words[1] = 34; // Off
        r.selected = *flag ? 0 : 1;
        r.act = [&app, flag, after](int i) {
            *flag = i == 0;
            if (after) after();
            saveMix(app);
        };
        rows.push_back(r);
    };
    auto value = [&](const std::string& label, const std::string& text, std::function<void(int)> act) {
        OptRow r;
        r.label = label;
        r.kind = OptControl::Value;
        r.valueText = text;
        r.act = std::move(act);
        rows.push_back(r);
    };
    auto pair = [&](const std::string& label, const char* a, const char* b, int selected, std::function<void(int)> act) {
        OptRow r;
        r.label = label;
        r.kind = OptControl::Pair;
        r.texts[0] = a;
        r.texts[1] = b;
        r.selected = selected;
        r.act = std::move(act);
        rows.push_back(r);
    };
    App::Video& v = app.video;
    switch (page) {
    case 0: { // Game
        if (languageSheet(app)) { // 2.2.0 (__menuu_OptionPrc 0x6fdbc, state 5): one Language row, its arrows
            // through the eight languages (left: 0 -> 7), the name window_char's - __menuu_OptionPut
            // (0x70f4c): tex2d slot 0x32, 88 x 24 at u = language x 88
            // (then a fan translation's: English's cell of its own window_char - the Russian one's says so)
            value(sysLabel(app, 58082, "Language"), languageChoiceName(app, languageChoice(app)), [&app](int dir) {
                const int n = cr::kLanguages + 1;
                for (int k = 1; k <= n; ++k) { // (only those the data has)
                    const int c = ((languageChoice(app) + (dir < 0 ? -1 : 1) * k) % n + n) % n;
                    if (choiceUsable(app, c)) {
                        setLanguageChoice(app, c);
                        break;
                    }
                }
            });
            rows.back().valueTex = &app.charSheet;
            const float uv[4] = {88.0f * float(app.language), 0, 88, 24};
            std::memcpy(rows.back().valueUv, uv, sizeof uv);
        } else {
        OptRow lang;
        lang.label = sysLabel(app, 58082, "Language");
        lang.kind = OptControl::Pair;
        lang.words[0] = 37; // Japanese
        lang.words[1] = 38; // English
        lang.selected = app.fanText ? -1 : app.language == 0 ? 0 : app.language == 1 ? 1 : -1;
        lang.act = [&app](int i) { setLanguageChoice(app, i); };
        rows.push_back(lang);
        value(tr("Text Language"), languageChoiceName(app, languageChoice(app)), [&app](int dir) {
            const int n = cr::kLanguages + 1;
            for (int k = 1; k <= n; ++k) {
                const int c = ((languageChoice(app) + (dir ? dir : 1) * k) % n + n) % n;
                if (choiceUsable(app, c)) {
                    setLanguageChoice(app, c);
                    break;
                }
            }
        });
        }
        { // the port's own text (platform/ui_text.hpp): Auto (the text language's), English, then each catalog's
            const std::vector<uitext::Language> langs = uitext::languages();
            const std::string shown = app.uiLang == "auto" ? trf("Auto ({0})", {uitext::languageName(uitext::language())})
                                                           : uitext::languageName(app.uiLang);
            value(tr("Menu Language"), shown.empty() ? app.uiLang : shown, [&app, langs](int dir) {
                int at = -1; // -1 Auto, else an index into langs
                for (size_t i = 0; i < langs.size(); ++i)
                    if (langs[i].code == app.uiLang) at = int(i);
                const int n = int(langs.size()) + 1;
                at = ((at + 1 + (dir ? dir : 1)) % n + n) % n - 1;
                app.uiLang = at < 0 ? "auto" : langs[size_t(at)].code;
                applyUiLanguage(app);
                saveMix(app);
            });
            rows.back().hint = tr("The language of the port's own text - these options and its messages; Auto: the text language's");
        }
        onOff(sysLabel(app, 58108, "Environment Effects"), &app.environmentEffects, nullptr);
        onOff(sysLabel(app, 58109, "Lock Screen Orientation"), &app.lockOrientation,
              [&app] { applyOrientation(app, app.lockOrientation); });
        onOff(tr("Control Hints"), &app.showHud, nullptr);
        rows.back().hint = tr("Show the control hints and status overlay. Off hides the WASD help; F3 is a shortcut.");
#ifdef SDL_PLATFORM_ANDROID // (SDL has no folder picker there: the export packed - platform/vita_import_ui.hpp)
        const char* importPick = tr("Choose Archive");
        const char* importHint = tr("Choose a .zip, .7z or .rar of your decrypted Vita/iOS save export. Existing saves will be backed up.");
#else
        const char* importPick = tr("Choose Folder");
        const char* importHint = tr("Choose your decrypted Vita/iOS save export. Existing saves will be backed up.");
#endif
        value(tr("Import Vita/iOS Saves"), importPick, [&app](int dir) {
            if (dir == 0 && app.optionsFromTitle) // (the profile's folder: an archive picked is unpacked under it)
                app.saveImport.begin("cr1", app.window, app.saveDirOverride.empty() ? cr::saveDir() : app.saveDirOverride);
        });
        rows.back().enabled = app.optionsFromTitle;
        rows.back().hint = app.optionsFromTitle ? importHint : tr("Import saves from the title screen's Options.");
#ifdef SDL_PLATFORM_ANDROID // (no folder dialog there: the copies in the game folder's vita/ and android/, on or off)
        static constexpr bool addOnPick = false;
#else
        static constexpr bool addOnPick = true;
#endif
        // the copy an add-on row will use - a folder chosen, else the one found in the game folder; "" none (off) - and
        // how it reads: its folder's name, Off, "(next start)" while this run has another, "(not found)"
        const auto addOnShown = [&](const std::string& chosen, const std::string& foundCopy, bool none, const std::string& loaded,
                                    bool open) {
            const std::string want = none ? std::string() : !chosen.empty() ? chosen : foundCopy;
            std::string shown = none ? tr("Off") : tr("None");
            if (!want.empty()) {
                std::string p = want;
                while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
                const size_t slash = p.find_last_of("/\\");
                shown = slash == std::string::npos ? p : p.substr(slash + 1);
                if (shown.size() > 18) shown = shown.substr(0, 17) + "~";
            }
            if (want != loaded) shown = trf("{0} (next start)", {shown});
            else if (!want.empty() && !open) shown = trf("{0} (not found)", {shown});
            return shown;
        };
        { // the Vita copy to take assets from (Enter: a folder dialog; Left / Right: on or off)
            const std::string shown = app.vitaOnly ? std::string(tr("The game's data"))
                                    : addOnShown(app.vitaPath, app.vitaFound, app.vitaNone, app.vitaLoaded, app.vita.isOpen());
            value(tr("Vita Assets"), shown, [&app](int dir) {
                if (app.vitaOnly) return; // (it is the whole game here)
                if (dir == 0 && addOnPick) chooseVitaFolder(app);
                else { // (turned only once settings.ini says so: one that can't be written leaves it as it was, said so)
                    app.vitaNone = !app.vitaNone, app.vitaNote.clear();
                    if (!saveMix(app)) app.vitaNone = !app.vitaNone, app.vitaNote = "settings.ini couldn't be written - try again";
                }
            });
            rows.back().enabled = !app.vitaOnly && !app.androidOnly;
            rows.back().hint = app.vitaOnly ? trf("Running from the Vita copy alone: {0}", {app.vitaRoot})
                               : !app.vitaNote.empty() ? app.vitaNote
                               : addOnPick ? tr("Enter: your Vita copy's PCSG00497 folder - its textures, voices, music and scripts; "
                                                "Left / Right: on or off")
                                           : tr("The Vita copy in the game folder's vita/ - its textures, voices, music and scripts; "
                                                "Left / Right: on or off");
        }
        { // the Android copy to take assets from (a folder holding its main.*.obb and APK)
            const std::string shown = app.androidOnly ? std::string(tr("The game's data"))
                                    : addOnShown(app.androidPath, app.androidFound, app.androidNone, app.androidLoaded,
                                                 app.android.isOpen());
            value(tr("Android Assets"), shown, [&app](int dir) {
                if (app.androidOnly) return; // (it is the whole game here)
                if (dir == 0 && addOnPick) chooseAndroidFolder(app);
                else {
                    app.androidNone = !app.androidNone, app.androidNote.clear();
                    if (!saveMix(app)) app.androidNone = !app.androidNone, app.androidNote = "settings.ini couldn't be written - try again";
                }
            });
            rows.back().enabled = !app.vitaOnly && !app.androidOnly;
            // (none over the Vita copy as the game: its art is the iPhone's layout, not the Vita's, and the Vita copy has
            // its own lossless textures, music and voices - nothing for it to add; read over iOS data alone)
            rows.back().hint = app.androidOnly ? trf("Running from the Android release alone: {0}", {app.android.path()})
                               : app.vitaOnly ? trf("Running from the Vita copy alone: {0}", {app.vitaRoot})
                               : !app.androidNote.empty() ? app.androidNote
                               : addOnPick ? tr("Enter: a folder with your Android copy's main.*.obb and its APK - its textures and "
                                                "the art only it has; Left / Right: on or off")
                                           : tr("The Android copy in the game folder's android/ - its textures and the art only it "
                                                "has; Left / Right: on or off");
        }
        const auto speed = [&](const char* label, int* x, const char* what) { // (Off, 2x .. 5x)
            value(label, *x > 1 ? std::to_string(*x) + "x" : std::string(tr("Off")), [&app, x](int dir) {
                *x = (*x - 1 + (dir ? dir : 1) + 5) % 5 + 1;
                saveMix(app);
            });
            rows.back().hint = what;
        };
        speed(tr("Field Speed"), &app.fieldSpeed, tr("Walking the field 2 .. 5 times as fast - the scenes, talk and menus as they are"));
        speed(tr("Battle Speed"), &app.battleSpeed, tr("The battles 2 .. 5 times as fast"));
        OptRow swap; // the controller's ○ (east) / × (south): Off as on the Vita, ○ confirms
        swap.label = tr("Swap \u25cb and \u00d7");
        swap.kind = OptControl::Pair;
        swap.words[0] = 33; // On
        swap.words[1] = 34; // Off
        swap.selected = app.padConfirmEast ? 1 : 0;
        swap.act = [&app](int i) {
            app.padConfirmEast = i == 1;
            saveMix(app);
        };
        swap.hint = (app.pad ? trf("Controller: {0}.", {SDL_GetGamepadName(app.pad) ? SDL_GetGamepadName(app.pad) : ""}) + " " : std::string(tr("With a controller:")) + " ") +
                    (app.padConfirmEast ? tr("\u25cb (the right button) confirms, \u00d7 (the bottom one) goes back - as on the Vita")
                                        : tr("\u00d7 (the bottom button) confirms, \u25cb (the right one) goes back"));
        rows.push_back(swap);
        OptRow manual; // the topics and their pages (MuScrList + MsgUty)
        manual.label = sysLabel(app, 58081, "Instruction Manual");
        manual.act = [&app](int) { openManual(app, 0); };
        rows.push_back(manual);
        OptRow title;
        if (app.optionsFromTitle) { // ModeOptionMenu(1): erasing the save data, asked twice
            title.label = sysLabel(app, 58122, "Reset Data");
            title.act = [&app](int) { optionsAsk(app, 1); };
        } else {
            title.label = sysLabel(app, 58123, "Return to Title");
            title.enabled = app.mode == Mode::Maps && !app.booting;
            title.act = [&app](int) { optionsAsk(app, 3); }; // OptionPrc 0xc: "return to the title?" (57060)
        }
        rows.push_back(title);
#if !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
        OptRow quit; // ours, the desktop's (CRO-U #16): asked first, as Return to Title is
        quit.label = tr("Quit Game");
        quit.checkText = tr("Quit"); // (the word sheet has no "Exit" to cut, as Omega's has)
        quit.act = [&app](int) { optionsAsk(app, 4); };
        rows.push_back(quit);
#endif
        break;
    }
    case 1: { // Sound
        gauge(tr("Master Volume"), &app.mix.master, int(se::kVolume));
        gauge(sysLabel(app, 58085, "BGM"), &app.mix.music, -1);
        gauge(sysLabel(app, 58086, "Sound Effects"), &app.mix.effects, int(se::kVolume));
        gauge(sysLabel(app, 58124, "Voice"), &app.mix.voice, -1); // (OptionPrc 4's label table bd300: 81, 85, 86, 124, 82)
        { // (OptionPrc's gauges, 71108-71113: a changed voice level speaks - __voicego(0x200075, 0))
            auto act = rows.back().act;
            rows.back().act = [&app, act](int dir) {
                const int was = app.mix.voice;
                act(dir);
                if (app.mix.voice != was && app.sound.hasVoices()) app.sound.playBattleLine(0x75, 0);
            };
        }
        char test[32];
        SDL_snprintf(test, sizeof test, "%03d", app.soundTestEntry);
        value(tr("Sound Test"), test, [&app](int dir) {
            const int n = std::max(1, app.sound.entries());
            if (dir == 0) app.sound.play(uint32_t(app.soundTestEntry));
            else app.soundTestEntry = ((app.soundTestEntry + dir) % n + n) % n;
        });
        rows.back().enterSounds = true;
        break;
    }
    case 2: { // Display
#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
        // (a phone's or tablet's: the whole screen at its own resolution and shape, always - applyVideo)
        { // Avoid (the interface clear, the picture full), Black Bars (the picture boxed clear too), Ignore
            static const char* const kCutout[] = {N_("Avoid"), N_("Black Bars"), N_("Ignore")};
            const int at = !v.avoidCutout ? 2 : v.cutoutBars ? 1 : 0;
            value(tr("Camera Cutout"), tr(kCutout[at]), [&app, at](int dir) {
                const int to = ((at + (dir ? dir : 1)) % 3 + 3) % 3;
                app.video.avoidCutout = to != 2, app.video.cutoutBars = to == 1;
                saveMix(app);
            });
        }
        rows.back().hint = tr("Avoid: the menus and buttons clear of the camera's notch or punch hole, the picture full. Black Bars: the whole "
                              "picture clear of it. Ignore: everything to the edges");
#else
        static const char* const kDisplay[] = {N_("Window"), N_("Fullscreen"), N_("Borderless")};
        value(tr("Resolution"), v.display == 2 ? tr("Desktop") : std::to_string(v.width) + " x " + std::to_string(v.height),
              [&app](int dir) { adjustVideo(app, 0, dir ? dir : 1); });
        value(tr("Display"), tr(kDisplay[v.display]), [&app](int dir) { adjustVideo(app, 1, dir ? dir : 1); });
        pair(tr("Aspect"), "4:3", tr("Wide"), v.widescreen ? 1 : 0, [&app](int i) {
            if (app.video.widescreen != (i == 1)) adjustVideo(app, 2, 1);
        });
#endif
        static const char* const kLayout[] = {N_("Auto"), "iPad", "iPhone", "Android"};
        value(tr("Layout"), tr(kLayout[std::clamp(v.layout, 0, 3)]), [&app](int dir) { adjustVideo(app, 14, dir ? dir : 1); });
        rows.back().hint = tr("The screens' layout: the iPad release's (4:3), the iPhone 2.2.0's (3:2) or the Android release's (16:9); Auto follows the data");
        static const char* const kPaintings[] = {N_("Original"), N_("Fill")};
        value(tr("Painted Rooms"), tr(kPaintings[std::clamp(v.paintings, 0, 1)]), [&app](int dir) { adjustVideo(app, 3, dir ? dir : 1); });
        onOff(tr("VSync"), &v.vsync, [&app] { applyVideo(app); });
        value(tr("Frame Rate"), v.frameLimit ? std::to_string(v.frameLimit) : std::string(tr("Unlimited")),
              [&app](int dir) { adjustVideo(app, 15, dir ? dir : 1); });
        rows.back().hint = tr("Frames drawn a second at most; the game runs at its own 20 a second, shown moving between them");
        OptRow restore;
        restore.label = tr("Original Presentation");
        restore.hint = tr("Every display and graphics option back to the original's");
        restore.act = [&app](int) { adjustVideo(app, 7, 0); };
        rows.push_back(restore);
        break;
    }
    case 3: { // Detail: the textures and the models
        onOff(tr("HD Textures"), &v.hdTextures, nullptr);
        rows.back().act = [&app](int i) {
            if (app.video.hdTextures != (i == 0)) adjustVideo(app, 12, 1);
        };
        {
            const bool have = !app.hdDir.empty() && SDL_GetPathInfo(app.hdDir.c_str(), nullptr);
            rows.back().hint = have ? tr("waifu2x / Real-ESRGAN upscales from textures/hd (tools/hd_textures.py); from the next room on")
                                    : tr("None in textures/hd yet: --export-textures, then tools/hd_textures.py");
        }
        onOff(tr("HD Models"), &v.hdModels, nullptr);
        rows.back().act = [&app](int i) {
            if (app.video.hdModels != (i == 0)) adjustVideo(app, 18, 1);
        };
        {
            const bool have = !app.modelsDir.empty() && SDL_GetPathInfo(app.modelsDir.c_str(), nullptr);
            rows.back().hint = have ? tr("Replacement models (glTF) from models/hd, in place of the game's; from the next room on")
                                    : tr("None in models/hd yet: --export-models, edit in Blender, save as models/hd/<name>.glb");
        }
        static const char* const kSmooth[] = {N_("Off"), "", N_("Smooth"), N_("Smoother")};
        value(tr("Smooth Models"), tr(kSmooth[v.smoothModels]), [&app](int dir) { adjustVideo(app, 13, dir ? dir : 1); });
        rows.back().hint = v.smoothModels ? tr("Rounder models (4x / 9x triangles), hard edges kept; from the next room on")
                                          : tr("Rounds the models' silhouettes - characters, monsters, props, stages (PN triangles)");
        {
            const int most = std::max(app.renderer.maxAnisotropy(), 1);
            value(tr("Anisotropic Filtering"), v.anisotropy > 1 && most > 1 ? std::to_string(std::min(v.anisotropy, most)) + "x" : std::string(tr("Off")),
                  [&app](int dir) { adjustVideo(app, 16, dir ? dir : 1); });
            rows.back().enabled = most > 1;
            rows.back().hint = most > 1 ? tr("Textures stay sharp on floors and walls seen at an angle") : tr("Not on this GPU");
        }
        pair(tr("Texture Filtering"), tr("Smooth"), tr("Sharp"), v.sharpTextures ? 1 : 0, [&app](int i) {
            if (app.video.sharpTextures != (i == 1)) adjustVideo(app, 17, 1);
        });
        rows.back().hint = tr("Sharp: the world's textures magnified by the nearest texel (square pixels up close)");
        break;
    }
    case 5: { // Cheats: the port's own, none of the original's (settings.ini's cheats=)
        App::Cheats& c = app.cheats;
        onOff(tr("Infinite HP"), &c.hp, nullptr);
        rows.back().hint = tr("The pair's HP never drops: the damage still shows, nobody falls");
        onOff(tr("Infinite MP"), &c.mp, nullptr);
        rows.back().hint = tr("Genes cost no MP; the pair's MP stays full");
        onOff(tr("Max Oz"), &c.oz, nullptr);
        rows.back().hint = tr("The Oz held at the most (9,999,999)");
        static const int kExp[] = {1, 2, 3, 5, 10};
        value(tr("EXP Multiplier"), std::to_string(c.exp) + "x", [&app](int dir) {
            int k = 0;
            while (k < 4 && kExp[k] != app.cheats.exp) ++k;
            app.cheats.exp = kExp[((k + (dir ? dir : 1)) % 5 + 5) % 5];
            saveMix(app);
        });
        rows.back().hint = tr("The EXP a won battle gives, multiplied");
        onOff(tr("Always First Strike"), &c.firstStrike, nullptr);
        rows.back().hint = tr("Every random encounter starts with the party's first strike - never an ambush");
        onOff(tr("No Random Battles"), &c.noEncounters, nullptr);
        rows.back().hint = tr("No random encounters on the field (the story's battles still come)");
        onOff(tr("One-Hit Kills"), &c.oneHit, nullptr);
        rows.back().hint = tr("Any blow, gene or ability of the pair's that hurts an enemy fells it");
        onOff(tr("Full Break Gauge"), &c.fullBreak, nullptr);
        rows.back().hint = tr("The Break gauge the pair's and full from the first turn - it never changes hands");
        break;
    }
    default: { // Graphics: what the Vulkan renderer adds
        const bool scalable = app.renderer.scalable();
        const std::string why = app.renderer.upscalerProblem(kUpscaler[std::clamp(v.upscaler, 0, kUpscalers - 1)]);
        auto unavailable = [&](OptRow& r) {
            if (v.upscaler && !why.empty()) r.hint = trf("{0} is off here: {1}", {tr(kUpscalerName[v.upscaler]), tr(why.c_str())});
        };
        value(tr("Render Scale"), scalable ? std::to_string(v.renderScale) + "%" : "100%", [&app](int dir) {
            if (app.renderer.scalable()) adjustVideo(app, 4, dir ? dir : 1);
        });
        rows.back().enabled = scalable;
        rows.back().hint = scalable ? tr("The frame at this size, then scaled to the window") : tr("Needs the Vulkan renderer");
        const std::string na = v.upscaler && !why.empty() ? std::string(" ") + tr("n/a") : std::string(); // chosen, but can't run here
        value(tr("Anti-aliasing"), scalable ? aaName(v) + na : std::string(tr("Off")), [&app](int dir) {
            if (app.renderer.scalable()) adjustVideo(app, 8, dir ? dir : 1);
        });
        rows.back().enabled = scalable;
        rows.back().hint = !scalable ? tr("Needs the Vulkan renderer")
                           : v.upscaler ? tr("Temporal: jittered frames accumulated (MSAA is off meanwhile)")
                                        : tr("MSAA, or FSR Native AA / DLAA at full resolution");
        unavailable(rows.back());
        value(tr("Upscaler"), scalable ? tr(kUpscalerName[v.upscaler]) + na : std::string(tr("Off")), [&app](int dir) {
            if (app.renderer.scalable()) adjustVideo(app, 9, dir ? dir : 1);
        });
        rows.back().enabled = scalable;
        rows.back().hint = tr("The scene renders smaller and is reconstructed; the menus stay sharp");
        unavailable(rows.back());
        value(tr("Upscale Mode"), v.upscaler == 2 && v.upscaleMode == 0 ? std::string("DLAA") : std::string(tr(kUpscaleModes[v.upscaleMode].name)),
              [&app](int dir) {
                  if (app.video.upscaler) adjustVideo(app, 10, dir ? dir : 1);
              });
        rows.back().enabled = scalable && v.upscaler != 0;
        {
            const float ratio = kUpscaleModes[v.upscaleMode].ratio;
            rows.back().hint = trf("The scene at {0}% of the frame per side", {std::to_string(int(100.0f / ratio + 0.5f))});
        }
        value(tr("Sharpness"), std::to_string(v.sharpness) + "%", [&app](int dir) {
            if (app.video.upscaler == 1 || app.video.upscaler == 4) adjustVideo(app, 11, dir ? dir : 1);
        });
        rows.back().enabled = scalable && (v.upscaler == 1 || v.upscaler == 4);
        rows.back().hint = tr("FSR's sharpening pass (RCAS); DLSS has none");
        pair(tr("Text Outline"), tr("Original"), tr("Fixed"), app.cleanTextOutline ? 1 : 0, [&app](int i) {
            app.cleanTextOutline = i == 1;
            app.menu.setCleanOutline(app.cleanTextOutline);
            saveMix(app);
        });
        rows.back().hint = tr("Original: eight offset draws; Fixed: one antialiased pass.");
        break;
    }
    }
    return rows;
}

// Menu units of row i: the top of its 24-tall bar; its control is centred on the bar
float optRowY(int i) { return kOptRowTop + kOptRowPitch * float(i); }
// A control's x (unscaled design units from kOptCtrlX) on screen
float optCtrlX(float x) { return kOptCtrlX + (x - kOptCtrlX) * kOptCtrlScale; }

void openOptions(App& app, int page) {
    const bool first = !app.optionsOpen;
    if (first) app.optionsFromTitle = app.titleOpen, app.resetAsk = 0;
    app.optionsOpen = true;
    app.optionsPage = (page + kOptionPages) % kOptionPages;
    app.optionsRow = 0;
    app.optionsScroll = 0;
    app.optionsAnim = 0;
    app.optionsSlide = App::OptSlide();
    // __menuu_OptionSet (0x6fafc, 2.2.0 as 1.0.1): the first time - in any mode, the title's too - flag
    // 0x43 set and OptionPrc 0..2: SetFlag(3), MsgUty_WinOpen / SetMsg(0x23) - block 5's 35, 56035
    // "Option" in the manual's message window (no picture: _mwin[5]) - alone: no menu mask, the page
    // held back until the window has shut (then MuCom_MenuSetMask(1) and OptionPrc 3's slide-in).
    // (The title's ChkFlag reads Uty_LoadData's working block, as the Progress Tracker's 0x44: titleFlags)
    // (and settings.ini's seen_flags: seen once, it stays seen across launches without a save - the
    // owner's choice, as Omega's port)
    if (first && !app.game.flag(0x43) && !seenFlag(app, 0x43) && !(app.titleOpen && titleFlags(app).flag(0x43))) {
        app.game.setFlag(0x43, true);
        markSeen(app, 0x43);
        openManual(app, kOptionIntroPage);
    }
}

// OptionPrc 0..2: "Option" up (openOptions), the page and its mask not yet
bool optionsAbout(const App& app) { return app.optionsOpen && app.manualOpen && app.manualIntro; }

// The page's scroll kept in range - and, `follow`, moved to show the cursor's row
void optionsScrollFix(App& app, int n, bool follow) {
    const int most = std::max(0, n - kOptVisible);
    if (follow && app.optionsRow >= 0 && app.optionsRow < n) {
        if (app.optionsRow < app.optionsScroll) app.optionsScroll = app.optionsRow;
        if (app.optionsRow >= app.optionsScroll + kOptVisible) app.optionsScroll = app.optionsRow - kOptVisible + 1;
    }
    app.optionsScroll = std::clamp(app.optionsScroll, 0, most);
}
// The scroll bar's track (menu units) and the thumb on it
void optionsBar(int n, int scroll, float& top, float& height, float& thumbY, float& thumbH) {
    top = kOptRowTop - 2, height = kOptRowPitch * float(kOptVisible - 1) + 28;
    thumbH = std::max(height * float(kOptVisible) / float(std::max(n, 1)), 24.0f);
    const int most = std::max(1, n - kOptVisible);
    thumbY = top + (height - thumbH) * float(scroll) / float(most);
}
// A point on the bar (menu y): the scroll that puts the thumb's middle there; the cursor kept on screen
void optionsBarTo(App& app, float my) {
    const int n = int(optionRows(app, app.optionsPage).size());
    float top, height, ty, th;
    optionsBar(n, app.optionsScroll, top, height, ty, th);
    const float f = std::clamp((my - top - th / 2) / std::max(height - th, 1.0f), 0.0f, 1.0f);
    app.optionsScroll = int(std::lround(f * float(std::max(0, n - kOptVisible))));
    if (app.optionsRow != kOptionsBackRow)
        app.optionsRow = std::clamp(app.optionsRow, app.optionsScroll, std::min(n, app.optionsScroll + kOptVisible) - 1);
}
// The mouse wheel / a drag over the rows: `rows` rows on; the cursor kept on screen
void optionsScrollBy(App& app, int rows) {
    const int n = int(optionRows(app, app.optionsPage).size());
    app.optionsScroll += rows;
    optionsScrollFix(app, n, false);
    if (app.optionsRow != kOptionsBackRow && n > 0)
        app.optionsRow = std::clamp(app.optionsRow, app.optionsScroll, std::min(n, app.optionsScroll + kOptVisible) - 1);
}
// Text in lines no wider than `width` (at most `most`), by words. A word in Chinese, Japanese or Korean script that
// doesn't fit - Chinese and Japanese are written without spaces: a sentence is one - goes by its characters (none
// that closes a phrase, 、。」 and the like, starting a line: kept at the end of the one before)
std::vector<std::string> wrapText(cr::MenuPainter& m, const std::string& s, float width, float size, int most) {
    std::vector<std::string> lines(1);
    auto newLine = [&](const std::string& first) {
        if (int(lines.size()) == most) {
            lines.back() += "...";
            return false;
        }
        lines.push_back(first);
        return true;
    };
    auto charAt = [](const std::string& w, size_t i, uint32_t& cp) { // (UTF-8: its length; cp its code point)
        const unsigned char b = static_cast<unsigned char>(w[i]);
        const size_t n = b >= 0xf0 ? 4 : b >= 0xe0 ? 3 : b >= 0xc0 ? 2 : 1;
        if (i + n > w.size()) return cp = b, size_t(1);
        cp = n == 1 ? b : b & (0x7f >> n);
        for (size_t k = 1; k < n; ++k) cp = cp << 6 | (static_cast<unsigned char>(w[i + k]) & 0x3f);
        return n;
    };
    auto wide = [&](const std::string& w) { // (any CJK, kana, Hangul or full-width character: U+2E80 on)
        uint32_t cp = 0;
        for (size_t i = 0; i < w.size();)
            if (i += charAt(w, i, cp), cp >= 0x2e80) return true;
        return false;
    };
    size_t at = 0;
    while (at < s.size()) {
        size_t end = s.find(' ', at);
        if (end == std::string::npos) end = s.size();
        const std::string word = s.substr(at, end - at);
        at = end + 1;
        const std::string tried = lines.back().empty() ? word : lines.back() + " " + word;
        if (m.textWidth(tried, size) <= width || (lines.back().empty() && !wide(word))) {
            lines.back() = tried;
        } else if (!wide(word)) {
            if (!newLine(word)) return lines;
        } else {
            std::string gap = lines.back().empty() ? "" : " ";
            uint32_t cp = 0;
            for (size_t i = 0, n; i < word.size(); i += n) {
                n = charAt(word, i, cp);
                const std::string c = word.substr(i, n);
                static const std::string kCloses = "、。，．！？：；・ー…）」』】〕〉》";
                const bool closes = c.size() > 1 && kCloses.find(c) != std::string::npos;
                if (lines.back().empty() || closes || m.textWidth(lines.back() + gap + c, size) <= width) lines.back() += gap + c;
                else if (!newLine(c)) return lines;
                gap.clear();
            }
        }
    }
    return lines;
}

// A tap's menu units under the same offset
void phoneMenuPoint(const App& app, float& mx, float& my) {
    if (app.renderer.phoneLayout()) mx -= 16, my -= 32;
}
// Widescreen (the iPad layout): the origins of a screen's left- and right-hand groups - kept to
// the screen's edges, as the later widescreen release does (and the shop and the battle here),
// the rest centred (uiX). The iPhone layout's one 480-wide screen doesn't spread
// (inside the display's safe area: off a camera hole)
// (inside the display's safe area: the groups at the screen's edges no further out than the cutout's inset;
// where it reaches into the interface itself, the renderer draws it smaller - Renderer::interfaceRect)
// (with the interface shrunk for a cutout - Renderer::interfaceShrink < 1 - the layout's own edges: the shrink
// maps them onto the cutout's edge; the safe edge besides would push the groups in twice, over the middle ones)
float wideLeft(const App& app) {
    const cr::Renderer& r = app.renderer;
    return r.phoneLayout() || r.interfaceShrink() < 1 ? r.uiX() : r.safeLeft();
}
float wideRight(const App& app) {
    const cr::Renderer& r = app.renderer;
    return r.phoneLayout() || r.interfaceShrink() < 1 ? r.uiX() : 2 * r.uiX() - r.safeRight();
}
// The Android layout: how far the phone's own edges lie outside the centred 480 x 320 screen, in
// tex2d units - Android 1.1.1's gac +0x3d14c / +0x3d150 (the centring offset in pixels) over +0x3d154
// (the 2D scale). The pieces 1.1.1 puts on the phone's edges add or subtract it (_menub_mainPut: the
// battle's badge, rows and banner); 0 in the iPhone, iPad and Vita layouts
float androidEdgeX(const App& app) {
    const cr::Renderer& r = app.renderer;
    if (!r.androidScreen()) return 0;
    // tex2d x 0 is layout x uiX + 32; the screen's left edge is layout x w/2 - w/2 / scale
    return (r.uiX() + 32 - r.screenW() * 0.5f * (1 - 1 / r.layoutScale())) / 2;
}
float androidEdgeY(const App& app) {
    const cr::Renderer& r = app.renderer;
    return r.androidScreen() ? (64 - r.layoutTop()) / 2 : 0.0f; // (tex2d y 0 is layout y 64)
}
// A logical point in menu units of the group drawn from `origin`
void menuPointAt(const App& app, float lx, float ly, float origin, float& mx, float& my) {
    mx = (lx - origin) / 2, my = ly / 2;
    phoneMenuPoint(app, mx, my);
}
void menuPointFit(const App& app, float lx, float ly, float& mx, float& my) {
    mx = (lx - app.renderer.uiX()) / 2, my = ly / 2;
    if (app.renderer.phoneLayout()) mx = (mx - kPhoneFitX) / kPhoneFitK, my = (my - kPhoneFitY) / kPhoneFitK;
}
// A logical point (toLogical's) in a MuCom menu's units
void menuPoint(const App& app, float lx, float ly, float& mx, float& my) {
    mx = (lx - app.renderer.uiX()) / 2, my = ly / 2;
    phoneMenuPoint(app, mx, my);
}
bool pressIn(const App& app, int screen, float origin, float x, float y, float w, float h) {
    if (!app.press.down || app.press.screen != screen || app.fingerMoved) return false; // (_pad_chk_updw_box's held: not while moving)
    float lx, ly, mx, my;
    app.renderer.toLogical(app.press.px, app.press.py, lx, ly);
    menuPointAt(app, lx, ly, origin, mx, my);
    return mx >= x && mx < x + w && my >= y && my < y + h;
}
bool menuCursorLit(const App& app) { return !app.pointerLast || vitaLayout(app); }

// Options' windows (__menuu_OptionPut's: 0 "Options" with the page's name and number, 1 the rows' labels, 2 their
// controls, 5 Back, 9 Yes / No, 10 the question's board) - ComUty_WinDispOn / Off's moves (campWinOn / Off):
// - opened (OptionPrc 3, then 4 a frame on): 0 and 5 on; 1 from -240 and 2 from +240 a frame later
// - a page turned (5 -> 6, 70560-70575): 1 and 2 off that frame; 6's count of 4 down past 0, the new page's on - 5 on
// - a question (7 -> 8 -> 9 / 0xc, 70646-70683): the page's halves off; 9 from +140 and 10 up from 160 below, 5 off, 6
//   frames on; answered No (0xb / 0xe, a frame on): 9 and 10 off, 5 on, the page's halves 6 frames on (6's count); Yes
//   to Return to Title (0xd: FUN_00071610 at once) the same but the page stays off
// - Back (5 -> 0x17 -> 0x19, 70598): every window off a frame on (FUN_00071444), Options gone 8 frames on (0x1a)
// - the Manual chosen (5: FUN_00071444 that frame), off until its Back (0x11 -> 3)
void optionsWindows(const App& app, OptionsWins& w) {
    const int A = app.optionsAnim;
    w.head = w.back = campWinOn(A, 0, 0);
    w.rows = campWinOn(A, 1, -240), w.ctrl = campWinOn(A, 1, 240);
    w.yesNo = w.board = CampWin{app.resetAsk ? 1.0f : 0.0f, 0};
    w.page = app.optionsPage;
    const App::OptSlide& sl = app.optionsSlide;
    const int t = sl.t;
    auto halves = [&](bool on, int at) {
        w.rows = on ? campWinOn(t, at, -240) : campWinOff(t, at, -240);
        w.ctrl = on ? campWinOn(t, at, 240) : campWinOff(t, at, 240);
    };
    switch (sl.kind) {
    case 1:
        if (t < 5) halves(false, 0), w.page = sl.page;
        else halves(true, 5);
        break;
    case 2: halves(false, 0), w.back = campWinOff(t, 6, 0), w.yesNo = campWinOn(t, 6, 140), w.board = campWinOn(t, 6, 160); break;
    case 3: halves(true, 6), w.back = campWinOn(t, 1, 0), w.yesNo = campWinOff(t, 1, 140), w.board = campWinOff(t, 1, 160); break;
    case 4: w.rows.a = w.ctrl.a = 0, w.back = campWinOn(t, 0, 0), w.yesNo = campWinOff(t, 0, 140), w.board = campWinOff(t, 0, 160); break;
    case 5: w.head = w.back = campWinOff(t, 1, 0), halves(false, 1), w.yesNo.a = w.board.a = 0; break;
    default: break;
    }
    if (app.manualOpen && !app.manualIntro && !app.manualOut) {
        const int f = app.manualFrames;
        w.head = w.back = campWinOff(f, 0, 0);
        w.rows = campWinOff(f, 0, -240), w.ctrl = campWinOff(f, 0, 240);
    }
}
// Input waits while the windows move as OptionPrc's counting states do (6, 8, 0xb / 0xe, 0x17 on)
bool optionsBusy(const App& app) {
    const App::OptSlide& sl = app.optionsSlide;
    return app.titleReturnIn > 0 || (sl.kind == 1 && sl.t < 6) || ((sl.kind == 2 || sl.kind == 3) && sl.t < 7) || sl.kind >= 4;
}
// A page turned (Back's arrows, L / R, the keys): __effgo(3), the page's halves out, 5 frames, the other's in
void optionsTurn(App& app, int dir) {
    const int from = app.optionsPage;
    app.optionsPage = (app.optionsPage + dir + kOptionPages) % kOptionPages;
    app.optionsRow = 0, app.optionsScroll = 0;
    app.optionsSlide = App::OptSlide{1, 0, from, 0};
    menuSound(app, se::kBack);
}
// Back (OptionPrc 5's -1: __effgo(3), 0x17)
void optionsClose(App& app) {
    menuSound(app, se::kBack);
    app.optionsSlide = App::OptSlide{5, 0, app.optionsPage, 0};
}
// Reset Data / Return to Title (OptionPrc 7: __effgo(2), 3 and 4 off; 8 counts; 9 / 0xc asks)
void optionsAsk(App& app, int ask) {
    app.resetAsk = ask, app.resetConfirm = 1;
    app.optionsSlide = App::OptSlide{2, 0, app.optionsPage, ask};
}

// A touch held on Options (App::press, kPressOptions), in its menu units (menuPointFit), now inside the box: the control
// lights (OptionPrc 5 / 7's _pad_chk_updw_box held - d3228, d322b, d322a; __ComUty_BackButtonProc's d31fc; Yes / No's d3204)
bool optionsHeld(const App& app, float x0, float y0, float x1, float y1) {
    if (!app.press.down || app.press.screen != kPressOptions || app.fingerMoved) return false;
    float lx, ly, mx, my;
    app.renderer.toLogical(app.press.px, app.press.py, lx, ly);
    menuPointFit(app, lx, ly, mx, my);
    return mx >= x0 && mx < x1 && my >= y0 && my < y1;
}
// The Back bar's part held: 1 Back, 2 the right arrow, 3 the left (ComUty_CmdBack mode 2's pressed), 0 none
int optionsBackHeld(const App& app) {
    if (!app.press.down || app.press.screen != kPressOptions || app.fingerMoved) return 0;
    float lx, ly, mx, my;
    app.renderer.toLogical(app.press.px, app.press.py, lx, ly);
    menuPointFit(app, lx, ly, mx, my);
    const int part = optionsBackPart(mx, my);
    return part == 0 ? 1 : part == 1 ? 2 : part == -1 ? 3 : 0;
}

void drawOptions(App& app, float, float) {
    cr::Renderer& r = app.renderer;
    cr::MenuPainter& m = app.menu;
    if (optionsAbout(app)) return; // (OptionPrc 0..2: the message window alone - drawManual)
    m.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
    // (a translation the font can't draw - a menu language other than the text's - shown in English)
    uitext::setCoverage([&app](const std::string& s) { return app.font.covers(s); }, app.font.generation());
    const PhoneFit phoneFit(app, m); // the iPhone layout: its screen's menu coordinates
    // Behind the menu: the scene under the menu mask (drawFrame's drawMenuMask)
    r.setOrigin(r.uiX());
    OptionsWins w;
    optionsWindows(app, w);
    if (w.head.a <= 0 && w.rows.a <= 0 && w.ctrl.a <= 0 && w.back.a <= 0 && !app.resetAsk && !app.saveImport.active()) return;
    const float rowsX = w.rows.dx, ctrlX = w.ctrl.dx, a = w.rows.a, ah = w.head.a, ac = w.ctrl.a, ab = w.back.a;
    m.picture(102, 8, 4, ah); // "Options"
    const bool other = w.page != app.optionsPage; // (the page left, going: as it was)
    const int page = w.page, scroll = other ? 0 : app.optionsScroll, cursorRow = other ? -1 : app.optionsRow;
    const std::vector<OptRow> rows = optionRows(app, page);
    const int n = int(rows.size()), shown = std::min(n, kOptVisible);
    if (!other) optionsScrollFix(app, n, false);
    { // (the port's: a darker panel under the page's name, the rows and the help line - readable
      // over any scene - and the help's lines)
        const float shadeH[4] = {0, 0, 0, 0.5f * ah}, shade[4] = {0, 0, 0, 0.5f * a};
        const float shadeC[4] = {0, 0, 0, 0.5f * ac}, fade[4] = {0, 0, 0, 0.2f * ac};
        const float nameW = m.textWidth(tr(kOptionPageName[page]), 16);
        m.quad(228, 10, nameW + 16, 24, shadeH, shadeH);
        m.quad(12 + rowsX, kOptRowTop - 8, 250, optRowY(shown) + 42 - kOptRowTop, shade, shade);
        m.quad(262 + ctrlX, kOptRowTop - 8, 238, optRowY(shown) + 42 - kOptRowTop, shadeC, fade);
    }
    m.text(tr(kOptionPageName[page]), 236, 14, false, ah, 16);
    for (int i = scroll; i < n && i < scroll + kOptVisible; ++i) {
        const OptRow& row = rows[size_t(i)];
        const float y = optRowY(i - scroll), mid = y + 12;
        const bool cursor = cursorRow == i;
        const float dim = row.enabled ? ac : ac * 0.85f; // (greyed, still readable)
        // (the cursor row as the Vita shows it - white, the others 0xc8 grey, at most 0xd2 - and its gauge light cyan, while
        // the keys or a pad lead; under a finger or the mouse every row alike, 2.2.0's white at 0xb3: CRO-U #17)
        const bool focus = !app.pointerLast;
        m.rowBar(20 + rowsX, y, row.label, row.enabled ? a : a * 0.85f, false, focus && !cursor ? 0xc8 / 255.0f : 1,
                 (vitaLayout(app) ? 0xd2 : 0xb3) / 255.0f, 0.4f);
        // The control in the original's design units (buttons 8 above the bar, gauges 4 below),
        // scaled about (kOptCtrlX, the bar's middle)
        m.setScale(kOptCtrlX + ctrlX, mid, kOptCtrlScale);
        const float cx = kOptCtrlX + ctrlX;
        // (held: the finger on the control now - its box as optionsClick's, in menu units)
        auto held = [&](float x0, float x1) { return row.enabled && optionsHeld(app, optCtrlX(x0), y - 4, optCtrlX(x1), y + 28); };
        switch (row.kind) {
        case OptControl::Check:
            m.button(cx + 120, y - 8, row.checkText.empty() ? 23 : -1, row.checkText, false, dim, (cursor && row.enabled) || held(344, 456));
            break;
        case OptControl::Gauge: { // (held: the knob where the finger is; the fill sliding to it)
            const int v = app.optionsGauge.gauge && app.optionsGauge.gauge == row.gauge ? app.optionsGauge.shown : row.value;
            m.gauge(cx, y + 4, v, ac, cursor && focus, optionsFillAt(app, row.gauge, v));
            break;
        }
        case OptControl::Pair:
            for (int k = 0; k < 2; ++k)
                m.button(cx + 120 * k, y - 8, row.words[k], row.texts[k], row.selected == k, ac, false);
            break;
        case OptControl::Value: // our picker: the value on a button with the Back arrows either side
            m.button(cx + 60, y - 8, -1, row.valueTex ? std::string() : row.valueText, false, dim, (cursor && row.enabled) || held(284, 396));
            if (row.valueTex) // (where the button's word goes)
                m.imagePiece(*row.valueTex, cx + 70, y, row.valueUv[0], row.valueUv[1], row.valueUv[2], row.valueUv[3], dim);
            { // (OptionPut: an arrow's box tints 0xEBFF4B while held - d322b)
                const bool hl = held(260, 276), hr = held(404, 420);
                m.piece(cx + 36, y + 4, 336, 880, 16, 16, dim, hl ? 0x4B / 255.0f : 1, 1, hl ? 0xEB / 255.0f : 1);
                m.piece(cx + 180, y + 4, 352, 880, 16, 16, dim, hr ? 0x4B / 255.0f : 1, 1, hr ? 0xEB / 255.0f : 1);
            }
            break;
        }
        m.setScale(0, 0, 1);
        if (cursor && row.kind == OptControl::Pair) m.text(">", kOptCtrlX + ctrlX - 12, y + 4, false, ac);
    }
    if (n > kOptVisible) { // the scroll bar: a dark track, the thumb in the buttons' teal
        float top, height, ty, th;
        optionsBar(n, scroll, top, height, ty, th);
        const float track[4] = {0.05f, 0.07f, 0.09f, 0.75f * ac}, trackEdge[4] = {0.22f, 0.25f, 0.28f, 0.75f * ac};
        const float lit[4] = {0.55f, 0.92f, 0.92f, ac}, deep[4] = {0.16f, 0.5f, 0.55f, ac};
        m.quad(kOptBarX - 1 + ctrlX, top - 1, kOptBarW + 2, height + 2, trackEdge, trackEdge);
        m.quad(kOptBarX + ctrlX, top, kOptBarW, height, track, track);
        m.quad(kOptBarX + 1 + ctrlX, ty + 1, kOptBarW - 2, th - 2, lit, deep);
    }
    // "n / total" from the game's 14 x 14 digits (OptionPut: with "Options", window 0), and Back (window 5)
    m.digit(page + 1, 20, kOptPageY, ah);
    m.digit(-1, 34, kOptPageY, ah);
    m.digit(kOptionPages, 48, kOptPageY, ah);
    { // (lit: the part a finger holds - __ComUty_BackButtonProc type 2's d31fc -, else the keys' cursor on Back)
        const int part = optionsBackHeld(app);
        m.backButton(192, kOptBackY, part ? part : cursorRow == kOptionsBackRow ? 1 : 0, app.optionsBob, ab);
    }
    if (cursorRow >= 0 && cursorRow < n && !rows[size_t(cursorRow)].hint.empty()) { // (under the rows shown, clear of Back)
        const std::vector<std::string> lines = wrapText(m, rows[size_t(cursorRow)].hint, 470, 11, 2);
        for (size_t l = 0; l < lines.size(); ++l) m.text(lines[l], 20, optRowY(shown) + 2 + 13 * float(l), false, a, 11);
    }
    if (app.showHud) // (our key hints: off in a Release build, F3)
        m.text("Up/Down  Left/Right  Enter  Q/E or PgUp/PgDn: page  Esc: back", 20, 372, false, ab * 0.8f, 9);
    if (app.saveImport.active()) {
        float L = 0, T = 0, R = 0, B = 0; // (the whole frame darkened, as Quit's question: drawQuitBoard)
        r.toLogical(0, 0, L, T), r.toLogical(float(r.frameWidth()), float(r.frameHeight()), R, B);
        r.setOrigin(0);
        r.fillRect(L, T, R - L, B - T, 0, 0, 0, 0.75f);
        r.setOrigin(r.uiX());
        m.picture(12, 0, 220, 1);
#ifdef SDL_PLATFORM_ANDROID
        const char* picking = "Choose a .zip, .7z or .rar of the folder containing your decrypted Vita/iOS saves.";
#else
        const char* picking = "Choose the folder containing your decrypted Vita/iOS saves.";
#endif
        std::string message = app.saveImport.state == vitaimport::Session::Picking ? picking : app.saveImport.message;
        std::replace(message.begin(), message.end(), '\n', ' ');
        const auto lines = wrapText(m, message, 455, 13, 8);
        for (size_t l = 0; l < lines.size(); ++l) m.text(lines[l], 24, 235 + 16 * float(l), false, 1, 13);
        if (app.saveImport.state == vitaimport::Session::Confirm) {
            m.plate(336, 104, 0, 0, app.saveImport.focus == 0, 1, false);
            m.plate(336, 160, 1, 1, app.saveImport.focus == 1, 1, false);
        } else if (app.saveImport.state == vitaimport::Session::Result) {
            m.plate(336, 160, 0, -1, true, 1, false, "OK"); // (Yes' tick, in No's place by the board)
        }
    }
    const int ask = app.resetAsk ? app.resetAsk : app.optionsSlide.ask;
    if (ask && (w.yesNo.a > 0 || w.board.a > 0)) {
        // OptionPrc 9 / 0xc: the message board (window 10 - ComUty_MsgBoardDraw at y 220: 57078, then 57079; 57060) up
        // from 160 below, Yes / No (9) at (336, 104 / 160) in from 140 to the right, over the menu mask
        std::vector<std::vector<std::string>> pages;
        if (ask == 4) pages = {{std::string(tr("Quit the game?"))}}; // (ours: Quit Game)
        else app.systemText.message(ask == 1 ? 57078 : ask == 2 ? 57079 : 57060, textLanguage(app), nullptr, pages, nullptr);
        const float by = 220 + w.board.dx;
        m.picture(12, 0, by, w.board.a);
        if (!pages.empty())
            for (size_t l = 0; l < pages[0].size(); ++l) m.text(pages[0][l], 24, by + 15 + 16.0f * float(l), false, w.board.a, 14);
        // (a held plate takes the cursor: __ComUty_YesNoChoiceProc's held, d3204)
        const bool live = app.resetAsk != 0;
        const bool hy = live && optionsHeld(app, 336, 104, 472, 144), hn = live && optionsHeld(app, 336, 160, 472, 200);
        m.plate(336 + w.yesNo.dx, 104, 0, 0, hy || (!hn && live && app.resetConfirm == 0), w.yesNo.a, false);
        m.plate(336 + w.yesNo.dx, 160, 1, 1, hn || (!hy && live && app.resetConfirm == 1), w.yesNo.a, false);
    }
    r.setOrigin(r.uiX());
}

// One 20 Hz step: the slide-in and the Back arrows' bob (0..5 and back)
void stepOptions(App& app) {
    app.saveImport.poll();
    takeVitaFolder(app);
    takeAndroidFolder(app);
    if (!app.optionsOpen) return;
    if (optionsAbout(app)) { app.optionsAnim = 0; return; } // (the page slides in once "Option" has shut)
    ++app.optionsAnim;
    App::OptSlide& sl = app.optionsSlide;
    if (sl.kind) {
        ++sl.t;
        if (sl.kind == 5 && sl.t >= 8) { // (0x19's count of 4 past 0, then 0x1a: OptionClr)
            app.optionsOpen = false, sl = App::OptSlide();
            return;
        }
        if ((sl.kind == 1 || sl.kind == 3) && sl.t >= 12) sl = App::OptSlide(); // (settled)
    }
    // ComUty_SideGuageDraw (45583-45592): a gauge's value changed - the knob there at once, the fill from the old knob
    // over 10 frames (FUN_000493b4 sets +0x1c to 10 and +0x20 to the old knob; the draw counts it down)
    for (App::GaugeFill& f : app.optionsFills)
        if (f.count > 0) --f.count;
    for (const OptRow& row : optionRows(app, app.optionsPage)) {
        if (row.kind != OptControl::Gauge || !row.gauge) continue;
        const int v = app.optionsGauge.gauge == row.gauge ? app.optionsGauge.shown : *row.gauge;
        auto it = std::find_if(app.optionsFills.begin(), app.optionsFills.end(), [&](const App::GaugeFill& f) { return f.gauge == row.gauge; });
        if (it == app.optionsFills.end()) app.optionsFills.push_back({row.gauge, v, v, 0});
        else if (it->to != v) it->from = it->to, it->to = v, it->count = 10;
    }
    app.optionsBob += app.optionsBobDir;
    if (app.optionsBob >= 5 || app.optionsBob <= 0) app.optionsBobDir = -app.optionsBobDir;
}

// OptionPrc 10, Yes to both questions: prty_init_all, removeSaveData, removeContData - every pair's
// save and the resume point go; Yes to the first asks the second (sound 2), No leaves it (2)
void resetAnswer(App& app, bool yes, bool cancelled) {
    if (app.resetAsk == 3) { // Return to Title (OptionPrc 0xd / 0x18 / 0x19): Yes - FUN_00071610 (Yes / No and the board
        // off, Back on), then a frame on (0x18) SetFade black over 500 ms and MuCom_PreReturnTitle (the music off), 0x19's
        // count 12 past 0 and 0x1a - MuCom_ReturnTitle 16 frames after the tap (stepEvents); No (0xe) - the page again
        app.resetAsk = 0;
        menuSound(app, cancelled ? se::kBack : se::kChoose); // (the Vita's OptionPrc 0x11: ComUty_YesNoChoiceProc(.., 1), × 3)
        app.optionsSlide = App::OptSlide{yes ? 4 : 3, 0, app.optionsPage, 3};
        if (yes) app.titleReturnIn = 16;
        return;
    }
    if (app.resetAsk == 4) { // Quit Game (ours): Yes - the app closes, as its window's close button does; No - the page again
        app.optionsSlide = App::OptSlide{3, 0, app.optionsPage, 4};
        app.resetAsk = 0;
        menuSound(app, cancelled ? se::kBack : se::kChoose);
        if (yes) {
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
        }
        return;
    }
    if (yes && app.resetAsk == 1) {
        app.resetAsk = 2, app.resetConfirm = 1;
        app.optionsSlide.ask = 2;
        menuSound(app, se::kChoose);
        return;
    }
    if (app.resetAsk) app.optionsSlide = App::OptSlide{3, 0, app.optionsPage, app.resetAsk}; // (0xb: the page again)
    app.resetAsk = 0;
    // (No: 2.2.0's 2; the Vita's OptionPrc 10 plays 3 for its No - the × is the pad's way there)
    if (!yes) { menuSound(app, cancelled ? se::kBack : se::kChoose); return; }
    // (a save that won't go - read-only, locked -: said, the progress in play kept and Reset Data there to try again; the
    // original took no notice, and the next start read the one left - resume.dat's bonus flags. One already gone counts as gone)
    std::string left;
    std::vector<std::string> saves;
    // (first the copy of an earlier per-user install's saves - platform/paths.cpp copyEarlierSaves - ended for good:
    // settings.ini written there if it isn't - a folder with it is past its first start -, then .copying-earlier, the
    // copy still under way, gone. Else the next start takes the folder the saves are removed from here for a first
    // start's, or those saves for ones not copied yet, and copies them back. Not ended, none removed)
    const std::string settings = savePath(app, "settings.ini");
    if (app.persist && !SDL_GetPathInfo(settings.c_str(), nullptr) && !crstorage::replaceFile(settings, settingsText(app))) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Reset Data: %s can't be written", settings.c_str());
        left += "\n" + settings;
    } else {
        saves.push_back(savePath(app, ".copying-earlier"));
        for (int pair = 1; pair <= 4; ++pair) saves.push_back(slotPath(app, pair));
        saves.push_back(dataPath(app));
        saves.push_back(savePath(app, "resume.dat"));
    }
    for (const std::string& f : saves) {
        std::error_code why; // (gone: removed, or none there - not one that can't even be looked at)
        if (SDL_RemovePath(f.c_str()) || (!std::filesystem::exists(std::filesystem::u8path(f), why) && !why)) continue;
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Reset Data: %s: %s", f.c_str(), why ? why.message().c_str() : SDL_GetError());
        left += "\n" + f;
        if (f == saves.front()) break;
    }
    if (!left.empty()) {
        menuSound(app, se::kBuzzer);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Chaos Rings",
                                 ("Reset Data couldn't delete or write these files:" + left +
                                  "\n\nThe game in play was kept. Check they can be written, then choose Reset Data again.").c_str(),
                                 app.window);
        return;
    }
    menuSound(app, 13); // (0x9e on Omega's numbering)
    app.game = cr::GameState();
    cr::giveDataItems(app.game); // (prty_init_all: 0xc4fd0's items)
    app.playSeconds = 0; // (prty_init_all: the play time is in the block it clears)
}

// Keys: Up/Down rows (then Back), Left/Right change, Enter activates, Q/E PgUp/PgDn pages
void optionsKey(App& app, SDL_Keycode key) {
    if (app.saveImport.active()) {
        if (app.saveImport.state == vitaimport::Session::Picking) {
            if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) app.saveImport.cancel();
        } else if (key == SDLK_LEFT || key == SDLK_RIGHT || key == SDLK_UP || key == SDLK_DOWN) {
            app.saveImport.focus ^= 1;
        } else if (key == SDLK_ESCAPE || key == SDLK_BACKSPACE) saveImportAnswer(app, false);
        else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE)
            saveImportAnswer(app, app.saveImport.focus == 0);
        return;
    }

    if (optionsBusy(app)) return; // (OptionPrc's counting states take no input)
    if (app.resetAsk) { // Reset Data's question: Yes / No
        switch (key) {
        case SDLK_UP: case SDLK_DOWN: case SDLK_LEFT: case SDLK_RIGHT: case SDLK_W: case SDLK_S: case SDLK_A: case SDLK_D:
            app.resetConfirm ^= 1, menuSound(app, se::kCursor);
            break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: case SDLK_E: resetAnswer(app, app.resetConfirm == 0); break;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: resetAnswer(app, false, true); break;
        default: break;
        }
        return;
    }
    std::vector<OptRow> rows = optionRows(app, app.optionsPage);
    const int n = int(rows.size());
    int& row = app.optionsRow;
    auto at = [&]() -> OptRow* { return row >= 0 && row < n ? &rows[size_t(row)] : nullptr; };
    switch (key) {
    case SDLK_ESCAPE: case SDLK_BACKSPACE: optionsClose(app); return;
    case SDLK_UP: case SDLK_W: row = row == kOptionsBackRow ? n - 1 : row > 0 ? row - 1 : kOptionsBackRow; break;
    case SDLK_DOWN: case SDLK_S: row = row == kOptionsBackRow ? 0 : row + 1 < n ? row + 1 : kOptionsBackRow; break;
    case SDLK_HOME: row = 0; break;
    case SDLK_END: row = n - 1; break;
    // the original's page arrows sit on its Back bar, and OptionPrc plays the Back sound for them
    case SDLK_Q: case SDLK_PAGEUP: optionsTurn(app, -1); return;
    case SDLK_E: case SDLK_PAGEDOWN: case SDLK_TAB: optionsTurn(app, 1); return;
    case SDLK_LEFT: case SDLK_RIGHT: case SDLK_A: case SDLK_D: {
        OptRow* r = at();
        if (!r || !r->enabled || !r->act || r->kind == OptControl::Check) return;
        const int dir = (key == SDLK_RIGHT || key == SDLK_D) ? 1 : -1;
        if (r->kind == OptControl::Pair) r->act(dir > 0 ? 1 : 0);
        else r->act(dir);
        if (r->sound >= 0) menuSound(app, uint32_t(r->sound));
        return;
    }
    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: {
        if (row == kOptionsBackRow) { optionsClose(app); return; }
        OptRow* r = at();
        if (!r || !r->enabled || !r->act) return;
        if (r->kind == OptControl::Pair) r->act(r->selected == 0 ? 1 : 0);
        else r->act(0);
        if (r->sound >= 0 && !r->enterSounds) menuSound(app, uint32_t(r->sound));
        return;
    }
    default: return;
    }
    optionsScrollFix(app, n, true);
    menuSound(app, se::kCursor);
}

// Which part of Options' < Back > bar a point (menu units) is on: -1 the left arrow, 0 Back, 1 the
// right arrow, 3 the bar between them, 2 off the bar (__ComUty_BackButtonProc 0x49e64, type 2: Back
// at 0xf8 (0x78 wide), the arrows at 0xc0 and 0x175 (0x33 wide) - __menuu_OptionPrc 0x6fdbc's -1 / -3 / -2)
int optionsBackPart(float mx, float my) {
    if (my < kOptBackY - 4 || my >= kOptBackY + 30 || mx < 0xc0 || mx >= 0x175 + 0x33) return 2;
    if (mx < 0xc0 + 0x33) return -1;
    if (mx >= 0x175) return 1;
    return mx >= 0xf8 && mx < 0xf8 + 0x78 ? 0 : 3;
}

// FUN_000493b4 (45333-45360): the value under the finger - x kept to 235..438, trunc(trunc(x - 224 + 10) x 0.4951 - 10),
// in steps of 10, 0..100 (design units: the gauge at x 224, as SideGuageInit's 0xe0)
int optionsGaugeAt(float design) {
    const float x = std::clamp(design, 235.0f, 438.0f);
    const int v = int(float(int(x - 224 + 10)) * 0.4950980f - 10);
    return std::clamp(v / 10 * 10, 0, 100);
}
// The knob's offset from x + 11 the fill reaches now (SideGuageDraw: the old knob less a tenth of the way a frame -
// trunc((old - new) / 10) x (10 - count) - then the new); -1 the knob's own
int optionsFillAt(const App& app, const int* gauge, int value) {
    for (const App::GaugeFill& f : app.optionsFills)
        if (f.gauge == gauge && f.count > 0 && f.to == value) {
            const int from = int(float(f.from) * 2.03f), to = int(float(f.to) * 2.03f);
            return from - int(float(from - to) / 10.0f) * (10 - f.count);
        }
    return -1;
}
// A gauge's box (ComUty_PadChkMove(x + 10, y - 5, w + 11, h): 234..449 x the gauge's y - 5 .. + 25, SideGuageInit's
// 0xcc x 0x1e) on row `i` shown, in menu units
bool optionsGaugeBox(const App& app, int i, float mx, float my) {
    const float y = optRowY(i - app.optionsScroll), mid = y + 12, gy = y + 4; // (scaled about the bar's middle)
    const float top = mid + (gy - 5 - mid) * kOptCtrlScale, bottom = mid + (gy + 25 - mid) * kOptCtrlScale;
    return mx >= optCtrlX(234) && mx < optCtrlX(449) && my >= top && my < bottom;
}
// Let go (or slid out of its box): __MuOptionSetInfo (71079-71113) - the volume written, the Sound Effects' gauge SE
// 0x28, the Voice's voice 0x200075, every time (changed or not); the BGM's silent
void optionsGaugeLet(App& app) {
    App::OptGauge g = app.optionsGauge;
    app.optionsGauge = App::OptGauge();
    if (!g.gauge) return;
    *g.gauge = g.shown;
    applyMix(app);
    saveMix(app);
    if (g.sound >= 0) menuSound(app, uint32_t(g.sound));
    if (g.gauge == &app.mix.voice && app.sound.hasVoices()) app.sound.playBattleLine(0x75, 0);
}
// The held touch moving: a held gauge's knob follows it, in steps of 10, until it leaves the box (then let go)
void optionsPointerMove(App& app, float px, float py) {
    if (!app.optionsGauge.gauge) return;
    float lx, ly, mx, my;
    app.renderer.toLogical(px, py, lx, ly);
    menuPointFit(app, lx, ly, mx, my);
    if (!optionsGaugeBox(app, app.optionsGauge.row, mx, my)) { optionsGaugeLet(app); return; }
    app.optionsGauge.shown = optionsGaugeAt(kOptCtrlX + (mx - kOptCtrlX) / kOptCtrlScale);
}

// A touch going down at frame pixel (px, py): what 2.2.0 takes on the press - page 2's On / Off
// (pad_chk_trg_down_box, OptionPrc 7 70625) and the port's own pairs with them, a gauge (FUN_000493b4, held) and the
// port's scroll bar; anything else is held and runs as it lifts there (optionsClick). False: taken here
bool optionsPointerDown(App& app, float px, float py) {
    if (optionsBusy(app) && !app.saveImport.active()) return false;
    float lx, ly;
    app.renderer.toLogical(px, py, lx, ly);
    float mx, my;
    menuPointFit(app, lx, ly, mx, my);
    if (app.saveImport.active() || app.resetAsk) return true;
    if (optionsBackPart(mx, my) != 2) return true;
    std::vector<OptRow> rows = optionRows(app, app.optionsPage);
    if (int(rows.size()) > kOptVisible && mx >= kOptBarX - 8 && mx < kOptBarX + kOptBarW + 8) { // the scroll bar: there, and held
        float top, height, ty, th;
        optionsBar(int(rows.size()), app.optionsScroll, top, height, ty, th);
        if (my >= top - 4 && my < top + height + 4) {
            optionsBarTo(app, my);
            app.optionsBarDrag = true;
            return false;
        }
    }
    for (int i = app.optionsScroll; i < int(rows.size()) && i < app.optionsScroll + kOptVisible; ++i) {
        OptRow& r = rows[size_t(i)];
        const float y = optRowY(i - app.optionsScroll);
        if (my < y - 4 || my >= y + 28) continue;
        auto inX = [&](float x0, float x1) { return mx >= optCtrlX(x0) && mx < optCtrlX(x1); };
        if (r.kind == OptControl::Pair && (inX(224, 336) || inX(344, 456))) {
            app.optionsRow = i;
            if (!r.enabled || !r.act) return false;
            r.act(inX(224, 336) ? 0 : 1);
            if (r.sound >= 0) menuSound(app, uint32_t(r.sound));
            return false;
        }
        if (r.kind == OptControl::Gauge && optionsGaugeBox(app, i, mx, my)) { // held: set as it is let go (optionsClick)
            app.optionsRow = i;
            if (!r.enabled || !r.gauge) return false;
            app.optionsGauge = App::OptGauge{r.gauge, i, optionsGaugeAt(kOptCtrlX + (mx - kOptCtrlX) / kOptCtrlScale), r.sound};
            return true;
        }
        return true;
    }
    return true;
}

// A touch lifting at frame pixel (px, py) where it went down on Options (_pad_chk_updw_box's trg: OptionPrc 5 / 7's
// buttons, __ComUty_BackButtonProc type 2, ComUty_YesNoChoiceProc): menu units, then the control there
void optionsClick(App& app, float px, float py) {
    if (app.optionsGauge.gauge) { // (a gauge let go: where the finger left it)
        optionsPointerMove(app, px, py);
        optionsGaugeLet(app);
        return;
    }
    if (optionsBusy(app) && !app.saveImport.active()) return;
    if (app.fingerMoved) return; // (_pad_chk_updw_box: no lift in a frame the finger moved in)
    float lx, ly;
    app.renderer.toLogical(px, py, lx, ly);
    float mx, my;
    menuPointFit(app, lx, ly, mx, my);
    if (app.saveImport.active()) {
        if (app.saveImport.state == vitaimport::Session::Result) {
            if (mx >= 336 && mx < 472 && my >= 160 && my < 200) saveImportAnswer(app, false);
        } else if (app.saveImport.state == vitaimport::Session::Confirm && mx >= 336 && mx < 472) {
            if (my >= 104 && my < 144) saveImportAnswer(app, true);
            else if (my >= 160 && my < 200) saveImportAnswer(app, false);
        }
        return;
    }

    if (app.resetAsk) { // the Yes / No plates (0x88 x 0x28)
        if (mx >= 336 && mx < 472 && my >= 104 && my < 144) resetAnswer(app, true);
        else if (mx >= 336 && mx < 472 && my >= 160 && my < 200) resetAnswer(app, false);
        return;
    }
    // ComUty_CmdBack 2's three parts: the left arrow the page before, Back closes, the right arrow the
    // page after (the whole bar used to close Options)
    if (const int part = optionsBackPart(mx, my); part != 2) {
        if (part == -1 || part == 1) optionsTurn(app, part);
        else if (part == 0) optionsClose(app);
        return;
    }
    if (my >= kOptPageY - 4 && my < kOptPageY + 18 && mx >= 16 && mx < 66) { // "n / m": the next page
        optionsTurn(app, 1);
        return;
    }
    std::vector<OptRow> rows = optionRows(app, app.optionsPage);
    if (int(rows.size()) > kOptVisible && mx >= kOptBarX - 8 && mx < kOptBarX + kOptBarW + 8) return; // (the scroll bar: on the press)
    for (int i = app.optionsScroll; i < int(rows.size()) && i < app.optionsScroll + kOptVisible; ++i) {
        OptRow& r = rows[size_t(i)];
        const float y = optRowY(i - app.optionsScroll);
        if (my < y - 4 || my >= y + 28) continue;
        auto inX = [&](float x0, float x1) { return mx >= optCtrlX(x0) && mx < optCtrlX(x1); };
        // (the pairs and gauges took the press: optionsPointerDown)
        if ((r.kind == OptControl::Pair && (inX(224, 336) || inX(344, 456))) || (r.kind == OptControl::Gauge && optionsGaugeBox(app, i, mx, my)))
            return;
        app.optionsRow = i;
        if (!r.enabled || !r.act) return;
        int dir = 2; // the control hit: -1 / 0 / +1, or 2 for the row's label (just moves the cursor)
        switch (r.kind) {
        case OptControl::Check: if (inX(344, 456)) dir = 0; break;
        case OptControl::Pair: case OptControl::Gauge: break;
        case OptControl::Value:
            if (inX(260, 276)) dir = -1;
            else if (inX(404, 420)) dir = 1;
            else if (inX(284, 396)) dir = 0;
            break;
        }
        if (dir == 2) { menuSound(app, se::kCursor); return; }
        r.act(dir);
        if (r.sound >= 0 && !(dir == 0 && r.enterSounds)) menuSound(app, uint32_t(r.sound));
        return;
    }
}

// Uty_TexDisp_Proc, a frame: 0 fades in over g7 frames (255 / g7 a frame), 1 holds until the
// counter passes g8, 2 fades out (255 / g9 a frame) until it reaches g7, 3 clears flag 0 and ends
void stepTexDisp(App& app) {
    App::TexDisp& t = app.texDisp;
    if (!t.on) return;
    const int in = t.g[7], hold = t.g[8], out = t.g[9];
    switch (t.state) {
    case 0:
        t.alpha = in > 0 ? 255 / in * t.counter : 0;
        if (t.counter >= in) t.alpha = 255, t.counter = 0, t.state = 1;
        break;
    case 1:
        if (hold < t.counter) t.counter = 0, t.state = 2;
        break;
    case 2:
        t.alpha = out > 0 ? std::max(0, 255 / out * (out - t.counter)) : 0;
        if (t.counter >= in) t.alpha = 0, t.counter = 0, t.state = 3;
        break;
    case 3:
        app.game.setFlag(0, false);
        t = App::TexDisp();
        return;
    default: break;
    }
    ++t.counter;
}

// The Vita's logo opcodes (FUN_81031854 / FUN_81031bee): fade in over `in` frames, hold `hold`
// (cut short by a tap or confirm), fade out over `out`, then 10 frames of black before the script
// goes on. Its pictures are full screens at their sheets' top-left, drawn to fit: the Vita's sqex /
// mve / mclogo 960 x 640 of 1024 x 1024 (centred on (480, 320); the iPad's own copies 1024 x 768,
// centred on (512, 384)), the warning (picture 254) 960 x 544, the whole of its sheet
void stepVitaLogo(App& app) {
    App::VitaLogo& l = app.vitaLogo;
    if (!l.phase) return;
    ++l.frame;
    if (l.phase == 1 && l.frame >= std::max(1, l.in)) l.phase = 2, l.frame = 0;
    else if (l.phase == 2 && (l.frame >= l.hold || l.skip)) l.phase = 3, l.frame = 0;
    else if (l.phase == 3 && l.frame >= std::max(1, l.out)) l.phase = 4, l.frame = 0;
    else if (l.phase == 4 && l.frame >= 10) {
        l.phase = 0;
        for (cr::Texture& t : l.tex) app.renderer.destroy(t);
    }
}
void drawVitaLogo(App& app) {
    const App::VitaLogo& l = app.vitaLogo;
    cr::Renderer& r = app.renderer;
    r.setOrigin(0);
    r.fillRect(0, 0, r.screenW(), cr::Renderer::kLogicalH, 0, 0, 0, 1);
    const cr::Texture& t = l.tex[std::clamp(l.slot, 0, 1)];
    const float a = l.phase == 1 ? float(l.frame) / float(std::max(1, l.in)) : l.phase == 2 ? 1.0f
                    : l.phase == 3 ? 1.0f - float(l.frame) / float(std::max(1, l.out)) : 0.0f;
    if (t.id && a > 0) {
        // the picture in its sheet, from the top-left: the warning all of it; a logo the Vita's 15/16 x
        // 10/16 of the sheet's width (960 x 640 of 1024), the iPad's all of its width by 3/4 (1024 x 768)
        const int s = std::clamp(l.slot, 0, 1);
        const float sw = float(t.width);
        const float pw = l.warning[s] ? sw : l.fromVita[s] ? sw * 15 / 16 : sw;
        const float ph = l.warning[s] ? float(t.height) : l.fromVita[s] ? sw * 10 / 16 : sw * 3 / 4;
        const float k = std::min(r.screenW() / pw, float(cr::Renderer::kLogicalH) / ph);
        float x = (r.screenW() - pw * k) / 2, y = (cr::Renderer::kLogicalH - ph * k) / 2, w = pw * k, h = ph * k;
        // (the screen's rect: the iPhone layout's own scaling not laid over it - else the warning and the logos
        // came out 1.2 times the screen, cut at its edges, on a phone with the Vita copy alone)
        if (r.phoneLayout()) r.screenToLayout(x, y), w /= r.layoutScale(), h /= r.layoutScale();
        r.drawQuadUV(t, x, y, w, h, 0, 0, pw, ph, 1, 1, 1, a);
    }
    r.setOrigin(r.uiX());
}

// Uty_TexDisp_Put: a 480 x 96 piece (w, h) is a strip: (u, v) x2 of the slot's picture, 1024 x 192
// at tex2d (2x - 32, 320 - h) of the HD 2x frame - the screen's (2x, 288); anything else the whole
// picture over the screen (tex2d (-32, -64), 1024 x 768)
void drawTexDisp(App& app) {
    const App::TexDisp& t = app.texDisp;
    if (!t.on || t.alpha <= 0 || t.g[0] < 0 || t.g[0] >= 16) return;
    const cr::Texture& tex = app.portraits[t.g[0]].tex;
    if (!tex.id) return;
    cr::Renderer& r = app.renderer;
    const float a = float(t.alpha) / 255.0f, ox = r.uiX();
    r.setOrigin(0);
    const float k = float(tex.width) / 1024.0f; // the HD sheet's pixels (1024 wide)
    if (vitaLayout(app)) { // the Vita's: a script picture (Tex2d slot kind 3, tex2d_add at scale 1) is (2x, 2y - 60) of
        // its 960 x 544 screen, 2w x 2h of the sheet from (2u, 2v) - the screen centred on ours, its pixels 768 / 544 of it
        const float s = 768.0f / 544.0f, w = 2.0f * float(t.g[5]), h = 2.0f * float(t.g[6]);
        const float x = 2.0f * float(t.g[1]) - 480.0f, y = 2.0f * float(t.g[2]) - 60.0f - 272.0f;
        float px = r.screenW() / 2 + x * s, py = cr::Renderer::kLogicalH / 2.0f + y * s, pw = w * s, ph = h * s;
        if (r.phoneLayout()) r.screenToLayout(px, py), pw /= r.layoutScale(), ph /= r.layoutScale(); // (a screen rect: not scaled again)
        r.drawQuadUV(tex, px, py, pw, ph, 2.0f * float(t.g[3]) * k, 2.0f * float(t.g[4]) * k, w * k, h * k, 1, 1, 1, a);
    } else if (t.g[5] == 480 && t.g[6] == 96)
        r.drawQuadUV(tex, ox + 2.0f * float(t.g[1]), 288, 1024, 192, 2.0f * float(t.g[3]) * k, 2.0f * float(t.g[4]) * k, 1024 * k,
                     192 * k, 1, 1, 1, a);
    else r.drawQuadUV(tex, ox, 0, 1024, 768, 0, 0, 1024 * k, 768 * k, 1, 1, 1, a);
    r.setOrigin(ox);
}

// MsgUty_TexDispProc, a frame: 1 the picture read, 2 each page turn (flag 4075) the next page (its
// frames from the start) until the pages run out - or flag 3 clears - then 3 deletes it. The frame
// steps every 20 frames, the last one holds 40, then the page's frames run again
void stepTutoTex(App& app) {
    App::TutoTex& t = app.tutoTex;
    if (!t.on) return;
    auto finish = [&] { app.renderer.destroy(t.tex); t = App::TutoTex(); };
    if (t.state == 1) t.state = 2;
    else if (t.state == 2) {
        if (app.game.flag(4075)) {
            app.game.setFlag(4075, false);
            t.timer = 20, t.frame = 0;
            if (++t.page >= t.pages) { finish(); return; }
            app.tutoPage = std::max(app.tutoPage, t.page);
            if (const char* path = SDL_getenv("CR_TUTO_SHOT"); path && t.page == 0) { // a look (tests)
                static bool once = false;
                if (!once) { once = true; t.timer = 20; }
            }
        }
        if (!app.game.flag(3)) { app.game.setFlag(4075, false); finish(); return; }
    }
    stepTutoFrames(t);
}

void stepTutoFrames(App::TutoTex& t) { // (the frame timer alone: the manual's picture too)
    if (--t.timer < 0 && t.page >= 0 && t.page < 4) {
        const int n = t.frames[t.page];
        t.timer = ++t.frame == n - 1 ? 40 : 20;
        if (t.frame >= n) t.frame = 0;
    }
}

// MsgUty_TexDispDraw: while flag 3 is set, the page's frame (frame x 384, row x 256: 384 x 256 of
// the 2048-wide sheet) at tex2d (2x, 2y) of the HD frame - the screen's (2x + 32, 2y + 64)
void drawTutoTex(App& app) {
    if (app.game.flag(3)) drawTutoPicture(app, app.tutoTex);
}

void drawTutoPicture(App& app, const App::TutoTex& t) {
    if (!t.on || !t.tex.id || t.page < 0 || t.page >= 4 || t.frames[t.page] < 0) return;
    cr::Renderer& r = app.renderer;
    const float ox = r.uiX(), k = float(t.tex.width) / 2048.0f;
    r.setOrigin(0);
    r.drawQuadUV(t.tex, ox + 2 * t.x + 32, 2 * t.y + 64, 384, 256, 384.0f * float(t.frame) * k, 256.0f * float(t.row[t.page]) * k,
                 384 * k, 256 * k);
    r.setOrigin(ox);
}

// Uty_DrawController_Put: the cross key (1864, 1584, 144 x 144 of window_hd's pixels) at (64, 384)
// and its centre (1864, 1448, 96 x 96) at (88, 408) of the HD frame - the screen's (x + 32, y + 64)
// - until the script clears flag 0. 2.2.0's draws too (FUN_00025ab8): tex2d_add(0x30, 32, 192, (928,
// 796) 96 x 96) - the grey ring - and (48, 208, (944, 724) 64 x 64) - the black button - of its
// sheet, window_hd's at twice that: the screen's (96, 448) and (128, 480)
void drawPadArt(App& app) {
    if (!app.padArt) return;
    if (!app.game.flag(0)) { app.padArt = false; return; }
    if (!app.windowTex.id) return;
    cr::Renderer& r = app.renderer;
    cr::MenuPainter& m = app.menu;
    m.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
    r.setOrigin(r.uiX());
    if (r.phoneLayout()) {
        m.pieceTo(48, 224, 96, 96, 928, 796, 96, 96, 1); // menu units: logical / 2
        m.pieceTo(64, 240, 64, 64, 944, 724, 64, 64, 1);
        return;
    }
    m.pieceTo((64 + 32) / 2.0f, (384 + 64) / 2.0f, 72, 72, 932, 792, 72, 72, 1); // menu units: logical / 2
    m.pieceTo((88 + 32) / 2.0f, (408 + 64) / 2.0f, 48, 48, 932, 724, 48, 48, 1);
}

// Uty_DrawExclamationMark_Put: the screen dimmed (black 0xc0) and the "!" (468, 440, 44 x 48) at
// tex2d (220, 180), until the script clears flag 0
void drawExclamation(App& app) {
    if (!app.exclamation) return;
    if (!app.game.flag(0)) { app.exclamation = false; return; }
    cr::Renderer& r = app.renderer;
    float L = 0, T = 0, R = 0, B = 0; // (the whole frame, as Quit's question: drawQuitBoard)
    r.toLogical(0, 0, L, T), r.toLogical(float(r.frameWidth()), float(r.frameHeight()), R, B);
    r.setOrigin(0);
    r.fillRect(L, T, R - L, B - T, 0, 0, 0, float(0xc0) / 255.0f);
    r.setOrigin(r.uiX());
    if (!app.windowTex.id) return;
    app.menu.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
    app.menu.piece(220 + 16, 180 + 32, 468, 440, 44, 48, 1);
}

float backFadeAlpha(const App& app) { // PutMask's back quad: from + (to - from) x t / ms; gone once it ends at 0
    const App::BackFade& f = app.backFade;
    if (f.frames <= 0) return 0;
    return f.from + (f.to - f.from) * std::min(1.0f, float(f.t) / float(f.frames));
}

float screenFadeAlpha(const App& app) {
    if (app.fadeFrames <= 0) return 0;
    const float t = std::min(1.0f, float(app.fadeT) / float(app.fadeFrames));
    return app.fadeFrom + (app.fadeTo - app.fadeFrom) * t;
}

// The 2D is one queue sorted by draw order: the menu mask, Tex2d's portraits, the window texture
// (slot 0x30), the front fade (Screen, op 16: SetupMask 0x12250's appearance, 189), the message
// text, the window texture while NowLoading (NowLoadStart 0x7a93c: 500). The front fade: once a
// frame, over the portraits and the message panel, under the text (drawFrame decides where - the
// message's lines and name call it first)
void drawFrontFade(App& app) {
    if (app.mode != Mode::Maps || app.frontFadeDrawnAt == app.frameNo) return;
    app.frontFadeDrawnAt = app.frameNo;
    const float a = screenFadeAlpha(app);
    if (a <= 0.001f) return;
    cr::Renderer& r = app.renderer;
    const float keep = r.origin();
    float L = 0, T = 0, R = 0, B = 0; // (the whole frame, as Quit's question: drawQuitBoard)
    r.toLogical(0, 0, L, T), r.toLogical(float(r.frameWidth()), float(r.frameHeight()), R, B);
    r.setOrigin(0);
    r.fillRect(L, T, R - L, B - T, app.fadeGrey, app.fadeGrey, app.fadeGrey, a);
    r.setOrigin(keep);
    app.order2d.frontFade = ++app.order2d.seq;
}

// One 20 Hz frame of the running script and of the things it set going.
// Voiced builds: a page's clips start when the page is shown (PrcMsg reaching code 0x1e - in 2.2.0's text always at a
// page's start), one after another; a new page's line replaces one still playing.
// The taps that turn a page (0x12) or close the window (0; not a 0x13 / 0x14 end) cut the line (__voicego(0x20100000)) - unless
// the page said 0x1e 0xffff (G+0x337f0), which keeps it over that one tap. A page's 0x1e met while the line's slot is
// busy (_voice_evnt_is_playing: a kept line, one cut in its first 4 frames, or the two frames after one stopped)
// returns from PrcMsg (25455-25457): the page's text waits with its clip (voiceHold, stepTyping's). Run as a page
// is shown or turned, by the typing and once a frame after it; idempotent
void updateVoices(App& app) {
    if (app.dialogue.empty()) {
        app.voiceQueue.clear(); // a closed/replaced scene cannot restart its remaining clips
        app.voiceHold = false;
        if (app.voicedPage >= 0 && app.sound.hasVoices()) { // the closing tap
            if (!app.voiceKeep && !app.voiceCloseKeeps) cutVoiceLine(app);
            app.voiceKeep = false, app.voicedPage = -1;
        }
        app.voiceCloseKeeps = false;
        return;
    }
    app.voiceCloseKeeps = !app.dialogueInfo.empty() && !app.dialogueInfo.back().closeCutsVoice;
    if (!app.sound.hasVoices()) return;
    const int page = int(std::min(app.dialoguePage, app.dialogue.size() - 1));
    if (app.dialogueSerial != app.voicedSerial || page != app.voicedPage) {
        app.voicedSerial = app.dialogueSerial;
        app.voicedPage = page;
        app.voiceQueue.clear();
        app.voiceHold = false;
        const bool kept = app.voiceKeep;
        if (!kept) cutVoiceLine(app); // an unvoiced page replaces the previous page too (a kept clip goes on)
        app.voiceKeep = false;
        if (page < int(app.dialogueVoices.size()) && !app.dialogueVoices[page].empty()) {
            for (int c : app.dialogueVoices[page])
                if (c < 0) app.voiceKeep = true; // the page's 0x1e 0xffff
                else app.voiceQueue.push_back(c);
            app.voiceHold = !app.voiceQueue.empty(); // (its 0x1e first: the text after it)
        }
    }
    // (the page's first clip is stepTyping's - its 0x1e before the text -, the others follow it once the slot is free)
    if (!app.voiceHold && !app.voiceQueue.empty() && !app.voiceLine.busy) {
        startVoiceLine(app, app.voiceQueue.front());
        app.voiceQueue.erase(app.voiceQueue.begin());
    }
}

// __voicego(clip | 0x100000) -> __voiceplay (3820-3838): a slot of its own (none with the voice option at 0), busy at
// once, its first-4-frames count (+0x31) and its tail (+0x30 = 2) set
void startVoiceLine(App& app, int clip) {
    ++app.voicesPlayed;
    if (app.mix.voice <= 0) return;
    app.sound.playLine(clip);
    app.voiceLine = App::VoiceLine();
    if (!app.sound.linePlaying()) return;
    app.voiceLine.busy = true, app.voiceLine.first = 4, app.voiceLine.tail = 2;
}

// __voicego(0x20100000) -> __effstop (3662-3700): a line in its first 4 frames is marked to stop once they are over
// (+0x32), any other stops now - its slot still busy until _sound_effprc has seen it stopped (tickVoiceLine)
void cutVoiceLine(App& app) {
    App::VoiceLine& l = app.voiceLine;
    if (!l.busy) { app.sound.stopLine(); return; } // (one started by hand: the sound test, tests)
    if (l.first > 0) l.cutLater = true;
    else app.sound.stopLine();
}

// _sound_effprc (3551-3620), once a frame after the frame's prc: the first-4-frames count down; a playing line marked
// to stop stops once it is 0; a stopped one (or one at its end) counts its tail down, then the slot is free
void tickVoiceLine(App& app) {
    App::VoiceLine& l = app.voiceLine;
    if (!l.busy) return;
    if (l.first > 0) --l.first;
    if (app.sound.linePlaying()) {
        if (l.cutLater && l.first == 0) l.cutLater = false, app.sound.stopLine();
    } else if (l.tail > 0) --l.tail;
    else l.busy = false;
}

// Pieces of window_hd.mct (2048 x 2048), measured from its alpha
extern const float kWinMessagePanel[4] = {0, 1408, 960, 192}; // grey message window
extern const float kWinSmallPanel[4] = {0, 1600, 512, 96}; // dark small window
// The message windows (the reference playthrough: speech with portraits up sits on the torn
// parchment, its name on the blue streak painted into it; other speech on the grey band, the
// name on a small dark tab). The skip button and the page's "next" diamond beside them.
constexpr float kWinParchment[4] = {1024, 248, 1024, 280};
// _PutMsg's pieces (2.2.0 0x2bf84: tex2d_add u, v, w, h on the 1024 sheet, doubled on window_hd):
// the skip button (336, 848) 32 x 32; the "next" mark - a down arrow over a bar - (512, 36) 20 x 20,
// olive on the parchment (style 2), (532, 36) white on style 0x20's band
constexpr float kWinSkip[4] = {672, 1696, 64, 64};
constexpr float kWinNext[2][4] = {{1024, 72, 40, 40}, {1064, 72, 40, 40}};
constexpr float kWinBadge[4] = {936, 880, 88, 96};         // the "!" bubble over an NPC in reach (menuf_mainPut's FollowWindow type 0: tex2d (468, 440) 44 x 48)
constexpr float kWinFlag[4] = {960, 32, 64, 64};           // FlagWindow's plain "!" over a person with news (type 1: tex2d (480, 16) 32 x 32)

// The message window's text sizes in points - tex2d units, two logical ones each (2.2.0's _setfont_utf16_text
// 0x395cc makes the size a UIFont's points, doubled on Retina: 0x39624-0x3963c `size << retina`): _PutMsg's
// _CmdFont lines 0x10 (16), 0x18 (24) apart; the speaker's name (_PrcMsg's 0x15, 25334-25342) 14, on style
// 0x20's band 17 - 16 in Japanese, Chinese and Korean (FUN_000373e4)
constexpr float kMsgPoints = 16, kMsgLineStep = 24, kNamePoints = 14;
// The Hud scale for a font of `points` (the 8x8 font, without a system font: the size it always had). Latin
// text with no Arial-metric face on the system (Android) is in the CJK font, whose Latin runs about 5% wider:
// 94% of the size keeps the longest lines inside the 480 (English 469.5 tex2d at 16 points in Noto Sans CJK,
// 444 from x 36 fits)
float msgScale(const App& app, float points) {
    if (!app.font.loaded()) return 2.2f;
    const bool wideLatin = !cjkTextLanguage(app) && !app.fontLatin.loaded();
    return cr::Hud::scaleForEm(2 * points * (wideLatin ? 0.94f : 1.0f));
}

// A message page in the game's message window, across the whole screen's width: the parchment
// while portraits are up, else the grey band; `next`: the page waits for a tap (the diamond)
// The page's lines at (x, y): as one block, or - when a line is centred (0x17 flips a line; the
// windowless style 0x10 centres them all unless flipped) - one by one, the centred ones about the
// layout's middle (CmdFont: tex2d x 240); a flipped line in the boxless style starts at `flipX` (CmdFont
// 24946-24951: tex2d 8 for English, French, German and Spanish, else where the others do). The lines
// 24 tex2d apart (PutMsg 25018-25048: + 0x18 a slot)
void drawMessageLines(App& app, const std::vector<std::string>& page, float x, float y, float scale, bool centreAll,
                      float flipX) {
    drawFrontFade(app); // (the text over the front fade)
    app.order2d.text = ++app.order2d.seq;
    cr::Renderer& r = app.renderer;
    app.dialogueHud.setLineRatio(kMsgLineStep / kMsgPoints);
    bool any = centreAll;
    for (const std::string& l : page) any |= !l.empty() && l[0] == '\x01';
    const std::vector<std::string> shown = typedPage(page, app.textLimit); // typing: centred on the whole line
    // (x, y) is _CmdFont's (2.2.0 0x2bdf0): the glyphs' box - the Hud's rasterised text has a
    // margin round it
    const float pad = cr::Hud::pad(scale);
    if (!any) {
        app.dialogueHud.drawAt(r, shown, x - pad, y - pad, scale, 0, 0, 0.0f);
        return;
    }
    const float step = app.dialogueHud.lineStep(scale);
    for (size_t k = 0; k < page.size() && k < app.lineHud.size(); ++k) {
        const bool flip = !page[k].empty() && page[k][0] == '\x01';
        const std::string text = flip ? page[k].substr(1) : page[k];
        cr::Hud& h = app.lineHud[k];
        float tint[3];
        app.dialogueHud.tint(tint);
        h.setTint(tint[0], tint[1], tint[2]);
        const float w = h.measure(r, {text}, scale);
        const float lx = flip != centreAll ? cr::Renderer::kLogicalW / 2 - w / 2 : (flip ? flipX : x) - pad;
        if (k >= shown.size()) break; // (not typed yet)
        const std::string& part = shown[k];
        const std::string drawn = flip && !part.empty() ? part.substr(1) : part;
        if (!drawn.empty()) h.drawAt(r, {drawn}, lx, y - pad + step * float(k), scale, 0, 0, 0.0f);
    }
}

// The Android build's message strip for the screen's width (tex2d_setup_tex: window_cutin_480 ..
// _1366, the first at least as wide). Width is in layout units, so the separate parchment
// also works with Android art in the iPad / iPhone layouts. Wider screens stretch the largest.
int androidCutinWidth(float wv) {
    static const int kWidths[] = {480, 800, 854, 960, 1024, 1280, 1366};
    const int* w = std::find_if(std::begin(kWidths), std::end(kWidths), [&](int k) { return int(wv) <= k; });
    return w == std::end(kWidths) ? 0 : *w;
}

const cr::Texture* androidCutin(App& app, float width) {
    const int w = androidCutinWidth(std::min(width, 1366.0f));
    if (w == 0 || !app.android.isOpen()) return nullptr;
    const std::string name = "window_cutin_" + std::to_string(w) + ".mct";
    if (name != app.cutinWideName) {
        app.renderer.destroy(app.cutinWideTex);
        cr::Image img;
        if (loadImage(app, name, img)) app.cutinWideTex = app.renderer.upload(img);
        app.cutinWideName = name;
    }
    return app.cutinWideTex.id ? &app.cutinWideTex : nullptr;
}

void refreshFanArt(App& app) {
    if (!app.rendererReady) return;
    cr::Image wi;
    if (loadImage(app, "window_hd.mct", wi, &app.androidWindow)) { // (as HD Textures' switch does)
        app.renderer.destroy(app.windowTex);
        app.windowTex = app.renderer.upload(wi);
        noteWindowAtlas(app, wi);
        app.parchSplitFor = 0; // (the phone parchment split from it again, whatever id it got)
    }
    app.renderer.destroy(app.charSheet), app.charSheet = cr::Texture(), app.charSheetTried = false;
    charSheet(app);
    app.renderer.destroy(app.scenariosSheet), app.scenariosSheet = cr::Texture(); // (the rest as they next load)
    for (cr::Texture& t : app.titleArt) app.renderer.destroy(t), t = cr::Texture();
}

// The phone parchment (window_hd's (1024, 240, 960, 256): the iPhone's and the Vita's, the name streak
// painted into its top-left corner) split as Android keeps it - the streak as a piece of its own (392 x 80,
// as Android's (1024, 240)) and the paper without it - so a wider screen can have the paper scaled to it and
// the streak where the iPhone puts it. The streak is told from the paper by colour (blue / green over the
// paper's beige); under it the torn edge runs on between its ends with the tear's detail from the paper
// beside it, mirrored, and the paper's own tone column by column
bool splitParchment(App& app) {
    if (app.parchSplitFor == app.windowTex.id) return app.parchPaperTex.id && app.parchStreakTex.id;
    app.parchSplitFor = app.windowTex.id;
    app.renderer.destroy(app.parchPaperTex);
    app.renderer.destroy(app.parchStreakTex);
    cr::Image wi;
    if (!loadImage(app, "window_hd.mct", wi) || wi.rgba.empty()) return false;
    const int lw = wi.logicalW > 0 ? wi.logicalW : wi.width;
    const float k = float(wi.width) / float(std::max(lw, 1));
    auto P = [&](float u) { return int(std::lround(u * k)); };
    const int W = P(960), H = P(256), ox = P(1024), oy = P(240), BX = P(392), BY = P(80);
    if (W < 16 || ox + W > wi.width || oy + H > wi.height) return false;
    std::vector<float> px(size_t(W) * size_t(H) * 4);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W * 4; ++x) px[size_t(y) * size_t(W) * 4 + size_t(x)] = wi.rgba[(size_t(oy + y) * size_t(wi.width) + size_t(ox)) * 4 + size_t(x)];
    auto at = [&](std::vector<float>& v, int x, int y) { return &v[(size_t(y) * size_t(W) + size_t(x)) * 4]; };
    std::vector<float> m(size_t(W) * size_t(H), 0.0f);
    int s0 = W, s1 = -1;
    for (int y = 0; y < BY; ++y)
        for (int x = 0; x < BX; ++x) {
            const float* c = at(px, x, y);
            const float v = c[3] > 8 ? std::clamp((std::max(c[1], c[2]) - c[0] - 6) / 40.0f, 0.0f, 1.0f) : 0.0f;
            m[size_t(y) * size_t(W) + size_t(x)] = v;
            if (v > 0.3f) s0 = std::min(s0, x), s1 = std::max(s1, x);
        }
    if (s1 < 0) return false;
    std::vector<float> edgeY(static_cast<size_t>(W), static_cast<float>(H));
    for (int x = 0; x < W; ++x)
        for (int y = 0; y < H; ++y)
            if (at(px, x, y)[3] > 128) { edgeY[size_t(x)] = float(y); break; }
    const int L = 0, R = std::min(s1 + 3, W - 1), span = std::min(P(150), W - R - 2); // (from the piece's left edge)
    if (span < 10) return false;
    float refMean = 0;
    for (int i = 1; i <= span; ++i) refMean += edgeY[size_t(R + i)];
    refMean /= float(span);
    auto mirror = [](int i, int n) { const int t = i % (2 * n); return t < n ? t : 2 * n - 1 - t; };
    // the paper's broad tone per column (well inside it), smoothed across columns
    std::vector<float> band(size_t(W) * 3, 0.0f), tone(size_t(W) * 3, 0.0f);
    const int b0 = std::min(P(150), H - 2), b1 = std::min(P(250), H);
    for (int x = 0; x < W; ++x)
        for (int y = b0; y < b1; ++y)
            for (int c = 0; c < 3; ++c) band[size_t(x) * 3 + size_t(c)] += at(px, x, y)[c] / float(b1 - b0);
    const int kw = std::max(1, P(20));
    for (int x = 0; x < W; ++x)
        for (int c = 0; c < 3; ++c) {
            float sum = 0;
            for (int d = -kw; d <= kw; ++d) sum += band[size_t(std::clamp(x + d, 0, W - 1)) * 3 + size_t(c)];
            tone[size_t(x) * 3 + size_t(c)] = sum / float(2 * kw + 1);
        }
    std::vector<float> paper = px;
    const float taper = float(std::max(1, P(24))), deep = float(P(60)), blendLen = float(std::max(1, P(30)));
    for (int x = L; x < R; ++x) {
        const float w = std::min({1.0f, float(x - L + 1) / taper, float(R - x) / taper});
        const int c = R + 1 + mirror(x - L, span);
        // (Android's strip runs its torn top level under the streak, below the paper beside it and rising
        // where the tail ends - Part 1 66 s: about 45 px lower under the streak than past it; the piece's own
        // edge drops away to the left, under the portrait, so it is not followed there)
        const float drop = float(P(34)) * std::min(1.0f, float(R - x) / taper); // (level, rising where the tail ends)
        const float ex = edgeY[size_t(R)] + drop + w * (edgeY[size_t(c)] - refMean);
        for (int y = 0; y < H; ++y) {
            const float d = float(y) - ex;
            float* o = at(paper, x, y);
            if (d < -2) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
            const int yc = int(std::lround(edgeY[size_t(c)] + d));
            if (yc >= H) break;
            if (yc < 0) continue;
            const float* rc = at(px, c, yc);
            const float t = d < deep ? 0.0f : std::min(1.0f, (d - deep) / blendLen); // (back into the piece's own paper deeper down)
            for (int ch = 0; ch < 3; ++ch) {
                const float v = std::clamp(rc[ch] + tone[size_t(x) * 3 + size_t(ch)] - tone[size_t(c) * 3 + size_t(ch)], 0.0f, 255.0f);
                o[ch] = v * (1 - t) + at(px, x, y)[ch] * t;
            }
            o[3] = d < deep ? rc[3] : 255.0f;
        }
    }
    app.parchTop = refMean / k;
    cr::Image pi, si;
    pi.width = W, pi.height = H, pi.rgba.resize(size_t(W) * size_t(H) * 4);
    for (size_t i = 0; i < pi.rgba.size(); ++i) pi.rgba[i] = uint8_t(std::lround(std::clamp(paper[i], 0.0f, 255.0f)));
    si.width = BX, si.height = BY, si.rgba.resize(size_t(BX) * size_t(BY) * 4);
    for (int y = 0; y < BY; ++y)
        for (int x = 0; x < BX; ++x) {
            const float* c = at(px, x, y);
            uint8_t* o = &si.rgba[(size_t(y) * size_t(BX) + size_t(x)) * 4];
            o[0] = uint8_t(c[0]), o[1] = uint8_t(c[1]), o[2] = uint8_t(c[2]);
            o[3] = uint8_t(std::lround(c[3] * m[size_t(y) * size_t(W) + size_t(x)]));
        }
    if (k != 1.0f) pi.logicalW = 960, pi.logicalH = 256, si.logicalW = 392, si.logicalH = 80;
    app.parchPaperTex = app.renderer.upload(pi);
    app.parchStreakTex = app.renderer.upload(si);
    return app.parchPaperTex.id && app.parchStreakTex.id;
}

bool drawAndroidMessagePanel(App& app, float x, float y, float w, float h, float nameX, float nameY) {
    const cr::Texture* strip = androidCutin(app, w);
    if (!strip) return false;
    app.renderer.drawQuadUV(*strip, x, y, w, h, 0, 0, std::min(w, 1366.0f), h);
    static const float kWinNamePhone[4] = {1024, 240, 392, 80};
    drawWinPiece(app, kWinNamePhone, nameX, nameY, 392, 80);
    return true;
}

// _PutMsg's "next" mark (2.2.0 0x2bf84), steady (no blink), by the window's style: the parchment's
// (2) olive at tex2d (452, 296), the others' white - style 4 at y 100, a tutorial band's (8) 84
// below its top, 0x10 at 296, and 0x20 (alone) at 296; none otherwise (the grey panel 0x40, the bare
// text 0x80 / 0x200 without those bits). The iPad's (1.0.1) sits 48 above the bottom, 88 in from the right. Android
// adds its edges (ox, and oy but for styles 4 and 8). `right` / `bottom`: the safe area's edges in
// logical units; `rectY` the style's rect y (tex2d)
void drawMessageMark(App& app, int style, int rectY, float right, float bottom) {
    const cr::Renderer& r = app.renderer;
    const float ex = 2 * androidEdgeX(app), ey = 2 * androidEdgeY(app);
    const float x = right - (r.phoneLayout() ? 56.0f : 88.0f) + ex;
    float y;
    if (style & 2) y = bottom - 48 + ey;
    else if (style & 4) y = 2.0f * 100 + 64;
    else if (style & 8) y = 2.0f * float(rectY + 84) + 64;
    else if (style & 0x30) y = bottom - 48 + ey;
    else return;
    drawWinPiece(app, kWinNext[style & 2 ? 0 : 1], x, y, 40, 40);
}

// _PutMsg's skip button: tex2d (444, 0) on the iPhone - 36 in from the safe area's right, at its
// top (Android: + ox, - oy) - drawn while a scene plays
// PutMsg (2.2.0 25027-25110): only with the window up (state 3); in the band style (0x20) only once a line
// has characters or a message is being typed (0x337cc) - not with the bare band
void drawMessageSkip(App& app, float right, float top, bool shown) {
    if (!app.runner.running() || !shown) return;
    drawWinPiece(app, kWinSkip, right - 72 + 2 * androidEdgeX(app), top - 2 * androidEdgeY(app), 64, 64);
}

void drawMessageBox(App& app, const std::vector<std::string>& page, const std::string& speaker, bool next,
                    const std::string& pageNo) {
    cr::Renderer& r = app.renderer;
    const float W = cr::Renderer::kLogicalW;
    // (the iPad / Vita layout's parchment is as wide as the screen and its name streak part of the same piece: under
    // a cutout's interface shrink the parchment, its name and lines are drawn unshrunk - the paper reaching the
    // screen's edges, the name on its streak - the name, lines and mark moved in clear of the cutout instead)
    struct Picture {
        cr::Renderer& r;
        bool was;
        ~Picture() { r.setPictureLayer(was); }
    } picture{r, r.pictureLayer()};
    // The screen's edges in the 1024 layout's units - in the iPhone layout (2.2.0) the safe area
    // tex2d (0, 0)..(480, 320), which its corners keep to (the skip button at (444, 0), the "next"
    // mark at y 296)
    const bool phone = r.phoneLayout();
    const float H = phone ? 704.0f : float(cr::Renderer::kLogicalH), top = phone ? 64.0f : 0.0f;
    const float left = phone ? 32.0f : -r.uiX(), width = phone ? 960.0f : r.screenW();
    bool portraits = false;
    for (const App::Portrait& p : app.portraits) portraits = portraits || (p.tex.id && p.alpha > 0.5f);
    // PrcWin / PutWin: the window fades in and out (its alpha); PutMsg draws the text, the name and
    // the mark only while it is up (state 3) - a window never opened by a script draws as is
    const int ws = app.msgWin.state;
    const bool fading = ws == 1 || ws == 2 || ws == 4 || ws == 5, textOn = !fading;
    const float wa = fading ? app.msgWin.alpha : 1.0f;
    if (!app.windowTex.id) { // no window art: a plain box
        app.dialogueHud.setTint(1, 1, 1);
        app.dialogueHud.drawAt(r, typedPage(page, app.textLimit), 60, H - 210, 2.0f, W - 120, 170);
        return;
    }
    // __EvtOpen's style picks the window (PutWin) and the text's place (PutMsg): its rect from
    // 0xd3d30 (tex2d x, y and the text's y below it; logical = 2 tex2d + (32, 64))
    const int style = app.msgStyle;
    const int base = style & 2 ? 0 : style & 4 ? 2 : style & 8 ? 4 : style & 0x10 ? 6 : style & 0x20 ? 8 : style & 0x40 ? 10 : 0;
    static const short kRect[12][2] = {{176, 60}, {176, 60}, {8, 8},  {224, 8}, {16, 16}, {108, 16},
                                       {0, 44},   {0, 0},    {0, 264}, {0, 0},  {8, 16},  {216, 16}};
    const short* rect = kRect[base | (app.msgLines == 1)];
    const float right = left + width;
    const float ex = 2 * androidEdgeX(app); // (Android: how far the phone's edges lie outside the centred screen)
    // The bands across the screen (style 0x20's black, a tutorial's): its whole width - the iPhone layout's 960 is
    // 2.2.0's 3:2 screen, a wider one (a 20:9 phone) the band stopping short of its edges otherwise
    float bandL = left - ex, bandW = width + 2 * ex;
    if (phone && ex == 0) {
        const float lr = r.layoutRight(); // (the visible screen's right edge in the layout's units; its left the mirror)
        bandL = (r.screenW() - lr) - r.uiX() - 1, bandW = 2 * (lr - r.screenW() / 2) + 2;
    }
    if (base != 0 || style & 0x80 || style & 0x200) {
        const float wy = 2.0f * rect[0] + 64, ty = 2.0f * (rect[0] + rect[1]) + 64;
        float tx = 2.0f * 36 + 32;
        bool outline = false;
        if (style & 0x80 || style & 0x210) { // no window: the text alone (0x10: outlined in black)
            outline = (style & 0x10) != 0;
        } else if (style & 0x20) { // a black band across the bottom (tex2d y 252..352), the name on its edge
            // (draw_vista; Android 1.1.1 0x7d678: x - ox / scale - 1 .. 480 + ox / scale + 1, the phone's whole width)
            r.fillRect(bandL, 2.0f * 252 + 64, bandW, 768 - (2.0f * 252 + 64), 0, 0, 0, wa);
            if (!speaker.empty() && textOn) { // PutMsg: drawfont_l at tex2d (16, 236), just above the band
                // draw_vista2 (2.2.0 0x1c640): the grey streak under the name - window (612, 14)
                // 140 x 22 at tex2d (0, 238) (the HD binary's iPad at (-16, 238))
                static const float kWinNameStreak[4] = {1224, 28, 280, 44};
                drawWinPiece(app, kWinNameStreak, 2.0f * (phone ? 0 : -16) + 32, 2.0f * 238 + 64, 280, 44, wa);
                // The name: drawfont_l(0x1f, 16, 236, .., 0xff000000) (25058) - black, so _drawfont_l (33187-33190)
                // edges it white: 8 copies a tex2d unit off (+-1, +-1), then the text; its line's top at y.
                // 17 points (16 in Japanese, Chinese, Korean: _PrcMsg 0x15)
                const float s = msgScale(app, cjkTextLanguage(app) ? 16.0f : 17.0f);
                const float nx = 2.0f * 16 + 32, ny = 2.0f * 236 + 64, namePad = cr::Hud::pad(s); // (the line's top-left)
                drawFrontFade(app); // (the name: text, over the front fade)
                app.nameHud.setTint(1, 1, 1);
                for (int k = 0; k < 9; ++k)
                    if (k != 4) app.nameHud.drawAt(r, {speaker}, nx - namePad + 2.0f * float(k % 3 - 1), ny - namePad + 2.0f * float(k / 3 - 1), s, 0, 0, 0.0f);
                app.nameHud.setTint(0, 0, 0);
                app.nameHud.drawAt(r, {speaker}, nx - namePad, ny - namePad, s, 0, 0, 0.0f);
            }
        } else if (style & 8) { // a tutorial's band: dark, its edges soft (8 / 88 / 8 tex2d), the text further left
            // (draw_abeblack: 0xc0 at the window's alpha; Android 1.1.1 0x7d48c: x - ox / scale .. the
            // phone's right edge - its whole width)
            const float a = 0.75f * wa, y1 = wy + 16, y2 = wy + 192, bl = bandL, bw = bandW;
            for (int k = 0; k < 8; ++k) { // the 2D path has no per-vertex colour: the edges in strips
                const float t = (float(k) + 0.5f) / 8.0f;
                r.fillRect(bl, wy + 2.0f * float(k), bw, 2.0f, 0, 0, 0, a * t);
                r.fillRect(bl, y2 + 2.0f * float(k), bw, 2.0f, 0, 0, 0, a * (1 - t));
            }
            r.fillRect(bl, y1, bw, y2 - y1, 0, 0, 0, a);
            if (!cjkTextLanguage(app)) tx = 2.0f * 8 + 32; // (PutMsg 25023-25027: x 8 unless FUN_000373e4 - English, French, German, Spanish)
        } else if (style & 0x40) { // the grey panel (960 x 192 at its rect)
            drawWinPiece(app, kWinMessagePanel, 32, wy, 960, 192, wa);
            if (!speaker.empty() && textOn) {
                drawWinPiece(app, kWinSmallPanel, 32, wy - 36, 300, 40);
                drawFrontFade(app); // (the name: text, over the front fade)
                app.nameHud.setTint(1, 1, 1);
                const float s = msgScale(app, kNamePoints); // (14 points; the line where the port had it - this small panel is the port's)
                app.nameHud.drawAt(r, {speaker}, 62 + cr::Hud::pad(1.9f) - cr::Hud::pad(s), wy - 34 + cr::Hud::pad(1.9f) - cr::Hud::pad(s), s, 0, 0, 0.0f);
            }
        }
        const bool centreAll = (style & 0x10) != 0;
        const float s = msgScale(app, kMsgPoints);
        // a flipped line in the boxless style: x 8 in English, French, German, Spanish (CmdFont 24946-24951)
        const float flipX = cjkTextLanguage(app) ? tx : 2.0f * 8 + 32;
        if (outline && textOn) {
            app.dialogueHud.setTint(0, 0, 0);
            for (int k = 0; k < 8; ++k) {
                static const float d[8][2] = {{-2, -2}, {0, -2}, {2, -2}, {-2, 0}, {2, 0}, {-2, 2}, {0, 2}, {2, 2}};
                drawMessageLines(app, page, tx + d[k][0], ty + d[k][1], s, centreAll, flipX + d[k][0]);
            }
        }
        // The ink (FUN_0002bd10, 24892-24899, as __EvtMsg opens the text): black (0xff000000), white when the
        // style has 8 / 0x10 / 0x20 / 0x40 (& 0x78)
        const float ink = style & 0x78 ? 1.0f : 0.0f;
        app.dialogueHud.setTint(ink, ink, ink);
        if (textOn) drawMessageLines(app, page, tx, ty, s, centreAll, flipX);
        (void)pageNo; // (PutMsg draws no page count)
        if (next && textOn) drawMessageMark(app, style, rect[0], right, H);
        bool lines = false;
        for (const std::string& l : page) lines = lines || !l.empty();
        drawMessageSkip(app, right, top, textOn && (!(style & 0x20) || lines));
        return;
    }
    (void)portraits;
    float textY;
    float textX = left + 68, markRight = right;
    float clearL = 0; // (how far the name and lines move in, clear of a cutout)
    if (!phone && r.interfaceShrink() < 1) {
        r.setPictureLayer(true);
        clearL = std::max(0.0f, r.safeLeft() + 16 - (left + 44 + r.uiX()));
        markRight = std::min(right, right - (r.safeRight() + 8 - 48));
        textX += clearL;
    }
    if (phone) { // 2.2.0 (FUN_0001c940, the Retina path): the parchment's 480 x 128 - window_hd
        // (1024, 240, 960, 256) - at tex2d (0, y + 16); the name (drawfont_text) at (24, 206), the
        // lines at (36, y + text y) - no +18 - (the port's font offsets as for the iPad)
        static const float kWinParchmentPhone[4] = {1024, 240, 960, 256};
        const short* pr = kRect[app.msgLines == 1];
        const float stripW = r.screenW() / r.layoutScale();
        const float stripY = 2.0f * pr[0] + 20 + 64;
        const float stripBottom = r.layoutTop() + cr::Renderer::kLogicalH / r.layoutScale();
        // Android's atlas needs its separate full-width strip and overlaid name streak even
        // when the selected layout is iPhone (including Auto), rather than Android.
        float parchK = 1, parchX = 32;
        const float parchY = 2.0f * (pr[0] + 16) + 64;
        if (!((app.androidWindow || r.androidScreen()) && !fading &&
              drawAndroidMessagePanel(app, (W - stripW) / 2, stripY, stripW, stripBottom - stripY,
                                      32, 2.0f * (pr[0] + 16) + 64))) {
            // (a screen wider than the iPhone's: the Vita stretches the piece across it, dragging the
            // streak. The port scales the paper alike on both axes, to the screen's width from its
            // left edge - no distortion, the bottom reaching the screen's - and keeps the streak where
            // the iPhone has it, as Android's separate strip and streak do)
            const float x0 = std::min(32.0f, std::floor((W - stripW) / 2)), x1 = std::max(992.0f, std::ceil((W + stripW) / 2));
            const float K = (x1 - x0) / 960.0f;
            if (K > 1.001f && splitParchment(app)) {
                const float ptop = app.parchTop * (K - 1); // (scaled about its top edge: the edge stays where the streak expects it)
                app.renderer.drawQuadUV(app.parchPaperTex, x0, parchY - ptop, 960 * K, 256 * K, 0, 0, 960, 256, 1, 1, 1, wa);
                app.renderer.drawQuadUV(app.parchStreakTex, 32, parchY, 392, 80, 0, 0, 392, 80, 1, 1, 1, wa);
            } else {
                parchK = K, parchX = x0;
                drawWinPiece(app, kWinParchmentPhone, x0, parchY, 960 * parchK, 256 * parchK, wa);
            }
        }
        if (!speaker.empty() && textOn) {
            drawFrontFade(app); // (the name: text, over the front fade)
            app.nameHud.setTint(1, 1, 1);
            // (drawfont_text(0x1f, 24, 206, .., white): the line's top-left there, 14 points)
            const float nx = parchX + (2.0f * 24 + 32 - 32) * parchK, ny = parchY + (2.0f * 206 + 64 - parchY) * parchK;
            const float s = msgScale(app, kNamePoints);
            app.nameHud.drawAt(r, {speaker}, nx - cr::Hud::pad(s), ny - cr::Hud::pad(s), s, 0, 0, 0.0f);
        }
        app.dialogueHud.setTint(0, 0, 0); // (black: FUN_0002bd10's 0xff000000 for style 2)
        textX = 2.0f * 36 + 32;
        textY = 2.0f * (pr[0] + pr[1]) + 64;
    } else if (true) { // the parchment (style 2, and the default)
        if (!app.androidWindow || fading || !drawAndroidMessagePanel(app, left, H - 280, width, 280, left, H - 280))
            drawWinPiece(app, kWinParchment, left, H - 280, width, 280, wa);
        if (!speaker.empty() && textOn) {
            drawFrontFade(app); // (the name: text, over the front fade)
            app.nameHud.setTint(1, 1, 1);
            const float s = msgScale(app, kNamePoints); // (14 points; the line where the port had it on the iPad's streak)
            app.nameHud.drawAt(r, {speaker}, left + 44 + clearL - cr::Hud::pad(s), H - 274 + cr::Hud::pad(2.0f) - cr::Hud::pad(s), s, 0, 0,
                               0.0f); // on the streak (piece y 14..52)
        }
        app.dialogueHud.setTint(0, 0, 0); // ink (black: FUN_0002bd10's 0xff000000 for style 2)
        textY = H - 196;
    } else {
        drawWinPiece(app, kWinMessagePanel, left, H - 170, width, 170);
        if (!speaker.empty()) {
            drawWinPiece(app, kWinSmallPanel, left, H - 206, 300 - left, 40);
            drawFrontFade(app); // (the name: text, over the front fade)
            app.nameHud.setTint(1, 1, 1);
            app.nameHud.drawAt(r, {speaker}, left + 30, H - 204, 1.9f, 0, 0, 0.0f);
        }
        app.dialogueHud.setTint(1, 1, 1);
        textY = H - 140;
    }
    if (textOn) drawMessageLines(app, page, textX, textY, msgScale(app, kMsgPoints), false, textX); // text and name from the screen's left
    if (next && textOn) drawMessageMark(app, style, 0, markRight, H); // (steady: PutMsg doesn't blink it)
    r.setPictureLayer(picture.was);
    drawMessageSkip(app, right, top, textOn); // a scene is playing
}

void drawWinPiece(App& app, const float* piece, float x, float y, float w, float h, float alpha) {
    app.renderer.drawQuadUV(app.windowTex, x, y, w, h, piece[0], piece[1], piece[2], piece[3], 1, 1, 1, alpha);
}

// The follow windows over the field's NPCs (__menuf_mainPut, 2.2.0 32366-32410: every one of the 8
// slots that is up). Type 0, the "!" bubble: one per NPC in reach, lingering 10 frames after
// (FollowWindow::set / FlagWindow::update), tex2d (468, 440) 44 x 48 at (x - 22, y - 24) (0x365c0-0x36634:
// s18 -22 on x, s20 -24 on y). Type 1, FlagWindow's marker (init 78668-78740, update 78481-78660, the
// Vita's 40140-40245 the same): a plain red "!" (480, 16) 32 x 32 at (x - 16, y - 16) over a person
// (row +14 & 0x10) whose row +22 flag is set - a hall NPC with something new to say, the flag set by
// the hall's script (j001_t01 0x4d10's per-chapter list) and cleared when talked to; the bubble takes
// its slot while it is up. `vp` maps the world to the 3D rectangle (rx, ry, rw, rh) of the logical screen.
void drawPrompt(App& app, const cr::Mat4& vp, float rx, float ry, float rw, float rh) {
    app.promptX = app.promptY = -1;
    if (app.runner.running() || !app.dialogue.empty() || app.itemWindowOpen) return;
    // FlagWindow::setFollowWindow (78388-78434, asm 0x7cd24-0x7cd4c - it fixes the point every frame, after FollowWindow::
    // update): ctl's pos + the record's offset y on all three axes (an original slip: only the town folk 401..408's
    // (0, -5, 0) show it) + (0, sizeY, 0)
    auto project = [&](const cr::FieldNpc& n, float& sx, float& sy) {
        const float k = n.model == 0 || n.model == 1 ? 1.0f : 0.0f;
        const float p[3] = {n.pos[0] + k * n.offset[0] + n.offset[1], n.pos[1] + (k + 1) * n.offset[1] + n.box[1],
                            n.pos[2] + k * n.offset[2] + n.offset[1]};
        const float* m = vp.m;
        const float cw = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
        if (cw <= 0) return false;
        sx = rx + ((m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12]) / cw * 0.5f + 0.5f) * rw;
        sy = ry + (0.5f - (m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13]) / cw * 0.5f) * rh;
        return true;
    };
    float sx, sy;
    if (app.windowTex.id && app.havePlayer)
        for (const cr::FieldNpc& n : app.npcs) {
            const bool bubble = app.examineLinger.count(n.id) && npcExaminable(app, n);
            const bool marker = !bubble && (n.kind & 0x10) && n.link[0] > 0 && app.game.flag(n.link[0]) &&
                                npcActive(app, n) && n.pos[1] < 900.0f; // (FlagWindow::init / update 78560-78725 ask no
                                // model: the Arenas' doors - NPC 1 of each Ark hall, model -1 - wear it, video 06 3 s)
            if (!(bubble || marker) || !project(n, sx, sy)) continue;
            if (bubble) drawWinPiece(app, kWinBadge, sx - 44, sy - 48, 88, 96);
            else drawWinPiece(app, kWinFlag, sx - 32, sy - 32, 64, 64);
        }
    const cr::FieldNpc* n = interactTarget(app);
    if (!n || !project(*n, sx, sy)) return;
    app.promptX = sx, app.promptY = sy;
    if (!app.windowTex.id) app.promptHud.drawAt(app.renderer, {"[E]"}, sx - 24, sy - 16, 2.0f, 0, 0, 0.8f);
}

void selectAction(App& app, int delta) {
    LoadedModel& lm = app.model;
    const int n = int(lm.actions.size()) + 1; // + rest pose
    lm.action = wrap(lm.action + 1 + delta, size_t(n)) - 1;
    lm.time = 0;
    updateTitle(app);
}

void drawCheckerboard(cr::Renderer& r) {
    const int W = cr::Renderer::kLogicalW, H = cr::Renderer::kLogicalH;
    for (int y = 0; y < H; y += 32)
        for (int x = 0; x < W; x += 32) {
            const float c = ((x + y) / 32) % 2 ? 0.25f : 0.18f;
            r.fillRect(float(x), float(y), 32, 32, c, c, c, 1);
        }
}

// FieldCamera::setCamera3D for a script's camera in a room without a painting: the stage view's
// viewport (the view doubled as fldread_prc does on the iPad - viewW x viewH screen pixels -
// centred on the 1024 x 768 screen, moved by the quake) with aspect viewW / viewH in whole
// numbers and the stage's FOV: a 1024 view is a 2048 x 2048 frame of which the screen shows the
// middle. That frustum, mapped onto the whole screen (wider screens see past its sides)
// FieldCamera::setCamera3D's near and far planes (2.2.0 0x413ac, 1.0.1 0x3c494 the same), from the live
// eye and target and the map: near = 1 + an offset - eye y / 10 above 200, else the eye's distance / 10
// when it is over 100 and eye and target differ in height by over 25 (not on maps 45, 86, 87), else 10;
// none on maps 19, 28, 62 and 13, 29, 46, 63, 88, 102, 106, 113; 500 on map 42 for the second pair
// (_prty + 0xc18 = 1) - far 2000, 1000 on maps 86 and 87
void fieldDepthRange(const App& app, const cr::Vec3& eye, const cr::Vec3& target, float& zNear, float& zFar) {
    const int map = app.mapNumber;
    auto in = [map](std::initializer_list<int> l) { return std::find(l.begin(), l.end(), map) != l.end(); };
    float off = 10;
    if (eye.y > 200) off = eye.y / 10;
    else {
        const cr::Vec3 d = eye - target;
        const float dist = std::sqrt(cr::dot(d, d));
        if (dist > 100 && std::fabs(eye.y - target.y) > 25 && !in({45, 86, 87})) off = dist / 10;
    }
    if (in({19, 28, 62})) off = 0;
    if (fieldRoute(app) == 1 && map == 42) off = 500;
    if (in({13, 29, 46, 63, 88, 102, 106, 113})) off = 0;
    zNear = 1 + off;
    zFar = in({86, 87}) ? 1000.0f : 2000.0f;
    if (zNear >= zFar * 0.5f) zNear = zFar * 0.5f; // (a guard: the original has none)
}

cr::Mat4 scriptCameraView(const App& app, const cr::Vec3& eye, const cr::Vec3& target) {
    const cr::StageCamera& sc = app.stageCam;
    const float SW = app.renderer.screenW(), H = cr::Renderer::kLogicalH;
    const float fz = fieldFillZoom(app);
    const float w = fieldViewW(app) * fz, h = fieldViewH(app) * fz;
    // (setCamera3D casts the corner's sum to int: a corner left of the screen moves a pixel on a
    // positive fraction - the shake's whole pixels taken against the corner, the layout's own
    // centring left as it is)
    const float cx0 = (cr::Renderer::kLogicalW - w) / 2, cy0 = (H - h) / 2;
    const float rx = app.renderer.uiX() + cx0 + (std::trunc(cx0 + app.fieldQuake.off[0]) - std::trunc(cx0));
    const float ry = cy0 + (std::trunc(cy0 + app.fieldQuake.off[1]) - std::trunc(cy0));
    cr::Mat4 toScreen;
    toScreen.m[0] = w / SW, toScreen.m[5] = h / H;
    toScreen.m[12] = (2 * rx + w) / SW - 1, toScreen.m[13] = 1 - (2 * ry + h) / H;
    const float whole = float(std::max(1, sc.viewWidth / std::max(1, sc.viewHeight)));
    float zNear, zFar;
    fieldDepthRange(app, eye, target, zNear, zFar);
    return toScreen * cr::Mat4::perspective(sc.fovDegrees * 3.14159265f / 180.0f, whole, zNear, zFar) *
           cr::Mat4::lookAt(eye, target, {0, 1, 0});
}

// btl_lose (flag 0xffd set by the defeat, btl_main 0x4b1): an ordinary battle lost - back to the
// pair's Ark (area 7 / 13 / 19 / 25, room 103, or 111 once flag 1881 (route 2) / 2281 (route 3)
// is set) at (-140, -1, 25) facing 180, a fifth of the Oz gone (the same in 1.0.1 and 2.2.0)
void loseToArk(App& app) {
    endBattle(app, false, true);
    const int pair = std::clamp(app.playerChar / 2, 0, 3);
    cr::WarpRequest w;
    w.valid = true;
    w.area = 7 + 6 * pair;
    w.map = (pair == 2 && app.game.flag(1881)) || (pair == 3 && app.game.flag(2281)) ? 111 : 103;
    w.pos[0] = -140, w.pos[1] = -1, w.pos[2] = 25;
    w.angleDegrees = 180;
    cr::addOz(app.game, -(app.game.oz * 20 / 100));
    // (the Ark's field missing or unreadable - performWarp refuses it and the field in play stays -: no area
    // script 0 queued against that field; a warp there without a leader is false yet arrived, the map and area its)
    if (!performWarp(app, w, -1) && (app.mapNumber != w.map || app.area != w.area)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "lost battle: the Ark (map %d, %s) didn't load; staying on map %d", w.map,
                     cr::kMapCollisionFile[w.map], app.mapNumber);
        app.lastEvent = "lost: the Ark didn't load";
        return;
    }
    // _btl_lose (2.2.0 0xb6f8) stores the load flags as 0x27: bit 1 runs the area's script 0
    // (fldread_evt_init2), bit 3 clear - no room entry script (EvrStart 5)
    app.pendingEntry = App::Entry::Area;
    app.lastEvent = "lost: back to the Ark";
}

// The menu asking for the mask, and its shape (as their Set / Prc / Clr calls have it): the camp,
// options, the shop, the World Select, the last battle's pairs and a battle's results the slant
// (1), the save screen and the tutorials' pictures the whole screen (0; the save screen at once,
// MuCom_MenuOneFrSetMask). -1: none
int menuMaskWanted(const App& app, bool& atOnce) {
    atOnce = false;
    if (app.mode != Mode::Maps) return -1;
    // (__menuu_SaveLoadSet sets the mask in mode 1 alone - the title's, MuCom_MenuOneFrSetMask - 2.2.0 and 1.0.1
    // alike: saving from the field (modes 2..4) leaves the scene as it is. Part 01 921 / 923 s: the hall's top
    // 50.0 / 50.1 before and under "Save data?")
    if (app.saveScreen.open) {
        atOnce = true;
        return app.saveScreen.load ? 0 : -1;
    }
    if (app.tutoTex.on && !app.campOpen) return 0; // (the Camp's 56010 picture keeps CampMainSet's no mask)
    // (the Camp's: none under a once-only message - CampMainSet masks only once 56010 is read (63017-63033, 63192),
    // the first Items tap clears it for 56016 (63266-63274) - nor from CampMain 0xd on, the frame after Back:
    // MuCom_MenuClrMask, the Camp closing seven frames later)
    // (the Emergency Exit: CampMain 0xd's MuCom_MenuClrMask as the windows go, 64172-64173 - frame 10 after Yes, the
    // white fade at 16; the Status details: CampMainPrc 3 state 4's FUN_00050b38(2), 63893 - the mirrored slant behind
    // the state board, the portrait's side bright - till the member choice's 1 again, 63788)
    if (app.campOpen) {
        const App::Camp& c = app.camp;
        if (c.notice || c.leaving >= 2 || (c.phase == App::Camp::Exit && c.exitT >= 10)) return -1;
        return c.page == App::Camp::Status && c.phase == App::Camp::Slot ? 2 : 1;
    }
    if ((app.optionsOpen && !optionsAbout(app)) || app.shop.open || app.worldChoiceOpen || app.lastBattle.open) return 1;
    if (app.battle.active && app.battle.phase == App::Battle::Results && app.battle.result.stage != 3) return 1; // (MbResultPrc 0 .. 10)
    return -1;
}

int menuMaskAlpha(const App& app) {
    const App::MenuMask& m = app.menuMask;
    return m.from + (m.to - m.from) * std::min(m.t, m.ms) / std::max(1, m.ms);
}

// A frame: a menu opening fades the mask in (0 -> 0xa0 over 400 ms, or at once), one closing
// fades it out from where it is; a change of shape between menus keeps it
void stepMenuMask(App& app) {
    App::MenuMask& m = app.menuMask;
    bool atOnce = false;
    const int want = menuMaskWanted(app, atOnce);
    if (want >= 0 && (m.want < 0 || (atOnce && want != m.type))) m.from = 0, m.to = 0xa0, m.t = 0, m.ms = atOnce ? 1 : 400;
    else if (want < 0 && m.want >= 0) m.from = menuMaskAlpha(app), m.to = 0, m.t = 0, m.ms = 400;
    else m.t = std::min(m.t + 50, m.ms);
    if (want >= 0) m.type = want;
    m.want = want;
}

void settleMenuMask(App& app) { // (captures: the menu's mask as it stands once in)
    stepMenuMask(app);
    app.menuMask.t = app.menuMask.ms;
}

// _Uty_GetItem_Put (2.2.0 0x25654), in tex2d units (menu units less (16, 32)): a black band 0x90
// over the screen's width, 32 high at y = slide x 32 - 32; the icon at (206 - w / 2, y + 1) and
// the message (w wide) at (240 - w / 2, y + 8) - centred on x 240. Fading out, the band loses
// 0x12 a frame, the icon and text 0x32
std::string itemBandText(const App& app) { // FUN_00039a5c(0, 0, 0, 6, n, 0x10): var 9 the Oz, string 9 the item's name
    std::vector<std::vector<std::string>> pages;
    const int item = app.itemWindowItem;
    if (app.systemText.message(app.itemWin.message, textLanguage(app), [&](int n) {
            const auto it = app.game.vars.find(n);
            return n == 9 ? item : it == app.game.vars.end() ? 0 : int(it->second);
        }, pages,
                               nullptr, [&](int) { return itemName(app, item); }) &&
        !pages.empty() && !pages[0].empty())
        return pages[0][0];
    return "You got " + itemName(app, item) + "!";
}
void drawItemBand(App& app) {
    const App::ItemWin& w = app.itemWin;
    cr::Renderer& r = app.renderer;
    const float y = float(w.slide) * 32 - 32;
    const float band = float(std::max(0, 0x90 - 0x12 * w.fade)) / 255.0f, a = float(std::max(0, 0xff - 0x32 * w.fade)) / 255.0f;
    const float keep = r.origin();
    r.setOrigin(0);
    r.fillRect(0, (y + 32) * 2, r.screenW(), 64, 0, 0, 0, band); // (the full width, widescreen too)
    r.setOrigin(keep);
    const std::string text = itemBandText(app);
    if (!app.windowTex.id || a <= 0) return;
    cr::MenuPainter& m = app.menu;
    m.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
    r.setOrigin(r.uiX());
    const float tw = m.textWidth(text, 16); // (_Uty_GetItem_Init 20399: 16 pt - video 02 474 s "You got Plum!")
    if (w.icon >= 0) m.piece(16 + 206 - tw / 2, 32 + y + 1, float(w.icon % 16 * 32), 248 + float(w.icon / 16 * 32), 32, 32, a);
    m.text(text, 16 + 240 - tw / 2, 32 + y + 8, false, a, 16);
}

// PutMask's quad (tex2d-space +-512 x +-384 at z -1: over the 3D, under the 2D); widescreen
// carries the shapes out to the screen's sides
void drawMenuMask(App& app) {
    const int alpha = menuMaskAlpha(app);
    if (alpha <= 0) return;
    cr::Renderer& r = app.renderer;
    r.setOrigin(0);
    const float a = float(alpha) / 255.0f, SW = r.screenW(), H = cr::Renderer::kLogicalH, x0 = r.uiX();
    switch (app.menuMask.type) {
    case 1: { const float q[8] = {0, 0, x0 + 427, 0, x0 + 747, H, 0, H}; r.fillQuad(q, 0, 0, 0, a); break; }
    case 2: { const float q[8] = {x0 + 597, 0, SW, 0, SW, H, x0 + 277, H}; r.fillQuad(q, 0, 0, 0, a); break; }
    case 3: // the bottom's corners at 0x10 at most: bands down the screen
        for (int k = 0; k < 16; ++k) {
            const float t = (float(k) + 0.5f) / 16, bottom = std::min(a, 16.0f / 255.0f);
            r.fillRect(0, H * float(k) / 16, SW, H / 16 + 1, 0, 0, 0, a + (bottom - a) * t);
        }
        break;
    default: r.fillRect(0, 0, SW, H, 0, 0, 0, a); break;
    }
}

void drawFrame(App& app, bool present) {
    if (app.battle.active && app.battle.exit) { // the battle's way out, between frames
        const int e = app.battle.exit;
        app.battle.exit = 0;
        if (e == 1) endBattle(app, false);
        else if (e == 4) endBattle(app, true);
        else if (e == 3) loseToArk(app);
        else bootTitle(app);
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(app.window, &w, &h);
    auto& r = app.renderer;
    { // the display's safe area, in the window's pixels (CR_SAFE_INSETS "l,t,r,b": tests)
        float l = 0, t = 0, rr = 0, b = 0;
        int ww = 0, wh = 0;
        SDL_Rect safe;
        if (const char* e = SDL_getenv("CR_SAFE_INSETS"); e && std::sscanf(e, "%f,%f,%f,%f", &l, &t, &rr, &b) == 4) {
        } else if (SDL_GetWindowSafeArea(app.window, &safe) && SDL_GetWindowSize(app.window, &ww, &wh) && ww > 0 && wh > 0) {
            const float sx = float(w) / float(ww), sy = float(h) / float(wh);
            l = float(safe.x) * sx, t = float(safe.y) * sy, rr = float(ww - safe.x - safe.w) * sx, b = float(wh - safe.y - safe.h) * sy;
        }
#ifdef SDL_PLATFORM_ANDROID
        { // (and Android's own DisplayCutout - SDL's safe area can stay zero on some phones: GameActivity.cutoutInsets)
            float c[4];
            if (androidCutout(app, c)) l = std::max(l, c[0]), t = std::max(t, c[1]), rr = std::max(rr, c[2]), b = std::max(b, c[3]);
        }
#endif
        bool avoid = app.video.avoidCutout, bars = app.video.cutoutBars;
        if (const char* e = SDL_getenv("CR_CUTOUT"); e && *e) // (tests: avoid | bars | ignore, over Options)
            avoid = SDL_strcmp(e, "ignore") != 0, bars = SDL_strcmp(e, "bars") == 0;
        if (!avoid) l = t = rr = b = 0; // (Options: the picture to the screen's edges, under a camera's cutout too)
        r.setSafeInsets(l, t, rr, b);
        r.setCutoutBars(avoid && bars); // (Black Bars: the whole picture boxed clear of it)
    }
    r.beginFrame(w, h);
    r.setPictureLayer(true); // (the scene - its painting, 3D view, effects, the bubbles over its people -: the picture's, never the interface's shrink)
    { // what the system gives the game, and how the game fits itself in it - logged once, and when it changes
      // (a phone's fold, a rotation, a window's resize: chaosrings.log - iOS's in the Files app)
        int pw = 0, ph = 0, ww = 0, wh = 0;
        SDL_GetWindowSize(app.window, &ww, &wh);
        SDL_GetWindowSizeInPixels(app.window, &pw, &ph);
        SDL_Rect safe{}, bounds{}, usable{};
        SDL_GetWindowSafeArea(app.window, &safe);
        const SDL_DisplayID d = SDL_GetDisplayForWindow(app.window);
        SDL_GetDisplayBounds(d, &bounds);
        SDL_GetDisplayUsableBounds(d, &usable);
        char line[512];
        SDL_snprintf(line, sizeof line,
                     "window %dx%d pt, %dx%d px (density %.2f, scale %.2f), display %dx%d at %d,%d (usable %dx%d at %d,%d), safe area %dx%d at %d,%d; "
                     "layout %s%s, %s, cutout %s: logical screen %.0f x %d at %.3f px per unit",
                     ww, wh, pw, ph, SDL_GetWindowPixelDensity(app.window), SDL_GetWindowDisplayScale(app.window), bounds.w, bounds.h, bounds.x, bounds.y,
                     usable.w, usable.h, usable.x, usable.y, safe.w, safe.h, safe.x, safe.y, r.phoneLayout() ? "iPhone" : "iPad",
                     vitaLayout(app) ? " (Vita)" : "", app.video.widescreen ? "wide" : "fixed", !app.video.avoidCutout ? "ignored" : app.video.cutoutBars ? "black bars" : "avoided", r.screenW(),
                     int(cr::Renderer::kLogicalH), r.pixelScale());
        if (app.screenLogged != line) app.screenLogged = line, SDL_Log("screen: %s", line);
    }
    // the examine prompt ("!" over what can be checked): placed through the scene's camera, drawn
    // with the UI once the scene is done - not upscaled with it (FSR / DLSS / MetalFX)
    struct {
        bool on = false;
        cr::Mat4 vp;
        float x = 0, y = 0, w = 0, h = 0;
    } prompt;
    bool fieldHiddenDrawn = false; // (the field pass left the field out itself: no black over it)
    ++app.frameNo;
    auto promptLater = [&](const cr::Mat4& vp, float x, float y, float pw, float ph) { prompt.on = true, prompt.vp = vp, prompt.x = x, prompt.y = y, prompt.w = pw, prompt.h = ph; };
    // W: the game's 2D layout (1024); SW: the whole logical screen (wider in widescreen)
    const float W = cr::Renderer::kLogicalW, H = cr::Renderer::kLogicalH, SW = r.screenW();
    const Uint64 now = app.clock.ticksNS();
    const float realDt = std::min(app.lastTicks && now >= app.lastTicks ? float(double(now - app.lastTicks) * 1e-9) : 0.0f, 0.1f);
    app.lastTicks = now;
    if (app.mode == Mode::Maps && !app.booting && !app.titleOpen && (app.havePlayer || app.battle.active))
        app.playSeconds += realDt;
    // Field Speed / Battle Speed: the battles, and the field while the player walks it, faster
    const float dt = realDt * float(app.mode == Mode::Maps && app.battle.active && !app.optionsOpen && !app.manualOpen ? app.battleSpeed
                                         : padField(app)                                                           ? app.fieldSpeed
                                                                                                                   : 1);
    app.drawFrames = dt * kFramesPerSecond;

    if (app.mode == Mode::Textures) {
        drawCheckerboard(r);
        if (app.currentTex.id) {
            const float tw = float(app.currentTex.width), th = float(app.currentTex.height);
            const float s = std::min({SW / tw, H / th, 1.0f});
            r.drawQuad(app.currentTex, (SW - tw * s) / 2, (H - th * s) / 2, tw * s, th * s);
        }
    } else if (app.mode == Mode::Maps && app.battle.active) {
        drawBattle(app, dt);
    } else if (app.mode == Mode::Maps && app.booting) {
        // The title: no field; the boot script runs at 20 Hz by itself (it shows its pictures
        // through Tex2d, drawn with the 2D below)
        r.fillRect(0, 0, SW, H, 0, 0, 0, 1);
        for (app.bootClock += dt; app.bootClock >= 1.0f / kFramesPerSecond; app.bootClock -= 1.0f / kFramesPerSecond) {
            stepEvents(app);
        }
    } else if (app.mode == Mode::Maps && app.showBackground) {
        // The field as the game composes it: background, 3D through the stage camera, foreground.
        // The background is the scene rendered from that camera, so both share one rectangle: the
        // stage view. Originally (FieldCamera::setCamera3D) that is the doubled view centred on the
        // screen and moved by the scroll; the options can show the whole painting instead, at the
        // screen's height (wider screens get bars at the sides) or its width (top and bottom cut).
        r.fillRect(0, 0, SW, H, 0, 0, 0, 1);
        // A room without a painting is fully 3D: there a script's free camera films the whole screen
        // (CameraPlayer leaves the live eye / target as the last shot set them, until the map is
        // loaded again - FieldCamera keeps them; only fldread_prc copies the stage record back)
        const bool scriptCam = app.cam.set && !app.background.id;
        cr::Vec3 eye, tgt;
        cr::Mat4 mvp;
        const bool have3D = app.haveStageCam || scriptCam;
        if (have3D) {
            const cr::StageCamera& sc = app.stageCam;
            cr::Vec3 camEye, camTarget; // (the script's camera as this frame shows it)
            shownCamera(app, camEye, camTarget);
            eye = scriptCam ? camEye : cr::Vec3{sc.eye[0], sc.eye[1], sc.eye[2]};
            tgt = scriptCam ? camTarget : cr::Vec3{sc.target[0], sc.target[1], sc.target[2]};
            const float aspect = scriptCam ? SW / H : sc.viewHeight > 0 ? float(sc.viewWidth) / float(sc.viewHeight) : 1.0f;
            const float fov = app.haveStageCam ? sc.fovDegrees : 60.0f;
            float zNear, zFar; // (FieldCamera::setCamera3D's, the script's camera and the stage's alike)
            fieldDepthRange(app, eye, tgt, zNear, zFar);
            app.nearPlane = zNear, app.farPlane = zFar;
            mvp = cr::Mat4::perspective(fov * 3.14159265f / 180.0f, aspect, zNear, zFar) * cr::Mat4::lookAt(eye, tgt, {0, 1, 0});
            if (scriptCam && app.haveStageCam && sc.viewWidth > 0 && sc.viewHeight > 0) mvp = scriptCameraView(app, eye, tgt);
            r.setCamera(zNear, zFar, fov * 3.14159265f / 180.0f);
            animateModel(app, dt);
            animateNpcs(app, dt);
            updatePlayer(app, dt, std::atan2(eye.x - tgt.x, eye.z - tgt.z));
        } else if (!app.havePlayer) {
            updatePlayer(app, dt, 0); // (no leader, no camera: its Options' Return to Title count alone, as with one)
        }
        // The stage view on screen (vx, vy, vw, vh)
        float vx, vy, vw, vh;
        if (scrollingField(app)) {
            followPlayerScroll(app, dt);
            const float fz = fieldFillZoom(app);
            vw = fieldViewW(app) * fz;
            vh = fieldViewH(app) * fz;
            float sx, sy;
            shownScroll(app, sx, sy);
            vx = (SW - vw) / 2 + sx * fz;
            vy = (H - vh) / 2 - sy * fz;
        } else {
            vw = vh = std::min(SW, H);
            vx = (SW - vw) / 2;
            vy = (H - vh) / 2;
        }
        // FieldCamera::setCameraBack / setCamera3D: the viewport moves by the quake's offset
        // (whole pixels: the corner's sum is cast to int - toward zero, so a corner left of the
        // screen moves a pixel on any positive fraction, as the original's 1-pixel tremors do)
        vx += std::trunc(vx + app.fieldQuake.off[0]) - std::trunc(vx), vy += std::trunc(vy + app.fieldQuake.off[1]) - std::trunc(vy);
        // Layers are drawn at native pixel size, centred in the stage view (viewW x viewH:
        // 1024 for most fields, 512 for d0108/d0117/d0208/d0219). 512x1024 backgrounds such
        // as d0501/d0507/d0511 occupy the middle strip x 256..768
        const float viewSize = app.haveStageCam && app.stageCam.viewWidth > 0 ? float(app.stageCam.viewWidth) : 1024.0f;
        auto drawLayer = [&](const cr::Texture& t) {
            const float k = vw / viewSize, w = t.width * k, h = t.height * k;
            r.drawQuad(t, vx + (vw - w) / 2, vy + (vh - h) / 2, w, h);
        };
        // Screen's toggle (gac + 0x3a08e in 2.2.0): drawBack (0x1d68c's caller) leaves out the painting
        // and mdl_put every model (the effects' too); npc_shodow's shadows and the scene layers are
        // drawn all the same
        const bool hidden = app.fieldHidden;
        fieldHiddenDrawn = hidden;
        // (the tower's scrolling backdrop - ScnEffect set 4, z -1998 - behind the painting, whose sky is see-through
        // there (d05xx-f00a00): ScnEffect's tex2d_prc_3d first, FUN_0001d6f8's slots 0 / 1, then the 3D)
        drawSpaceBackdrop(app, false);
        // (the painting at the screen's own origin, as the 3D view below is placed - not the 2D layout's: in
        // widescreen that left it uiX to the right of the 3D, the Ark hall's door model off its arch)
        r.setOrigin(0);
        if (app.background.id && !hidden) drawLayer(app.background);
        { // (chaosrings.log: the field's view when it changes - the painting's scroll, zoom and place, and the 3D view's
          // camera - to place a picture / 3D mismatch seen on a device: the iPhone Duo's Ark door)
            float ssx = 0, ssy = 0;
            if (scrollingField(app)) shownScroll(app, ssx, ssy);
            char line[400];
            SDL_snprintf(line, sizeof line,
                         "map %d: view %.0f,%.0f %.0fx%.0f on screen %.0fx%.0f (origin %.0f), scroll %.0f,%.0f, fill %.2f, stage %d (rect %d,%d %dx%d), "
                         "camera %s%s, layout %s%s, interface shrink %.3f",
                         app.mapNumber, vx, vy, vw, vh, SW, H, r.origin(), ssx, ssy, scrollingField(app) ? fieldFillZoom(app) : 1.0f, int(viewSize),
                         app.stageCam.rect[0], app.stageCam.rect[1], app.stageCam.rect[2], app.stageCam.rect[3],
                         app.cam.free ? "free" : app.cam.set ? "scripted" : "stage", app.scroll.scripted ? ", scroll scripted" : "",
                         r.phoneLayout() ? "iPhone" : "iPad", vitaLayout(app) ? " (Vita)" : "", r.interfaceShrink());
            static std::string last;
            if (last != line) last = line, SDL_Log("field view: %s", line);
        }
        r.setOrigin(0);
        if (have3D) {
            if (scriptCam) {
                const bool whole = app.haveStageCam && app.stageCam.viewWidth > 0; // (scriptCameraView places the view, quake and all)
                r.begin3DRect(whole ? 0 : std::trunc(app.fieldQuake.off[0]), whole ? 0 : std::trunc(app.fieldQuake.off[1]), SW, H);
            }
            else r.begin3DRect(vx, vy, vw, vh);
            // Field props are occlusion geometry: all their materials are untextured / solid-alpha
            // and black-diffuse, placed over pillars and door frames of the painting. They only
            // write depth, so the player and NPCs disappear behind them
            if (!hidden) {
                r.setColorWrite(false);
                if (app.showProps) drawLoaded(app, app.model, mvp);
                r.setColorWrite(true);
                // mdl_put (2.2.0 0x14a70): slot 0 (the alpha model) drawn at once, then every other slot
                // into the draw queue (FUN_000948a0) in slot order - the player's (1, gac + 0x83c) before
                // the NPCs' -: a blended NPC with depth writes no longer hides the player behind it
                if (app.havePlayer && playerShown(app))
                    drawLoaded(app, app.player, mvp * playerWorld(shownWalker(app)), nullptr, shownPlayerAlpha(app), -1.0f, app.playerFaded),
                        modelDrawn(app);
                drawNpcs(app, mvp);
            }
            drawFieldShadows(app, mvp); // (draw order 990: after the models)
            if (app.puzzle.stage >= 0) puzzle::drawFx(app, mvp);
            if (!hidden) drawEffects(app, app.fieldEffects, mvp, &eye, &tgt);
            if (app.showCollision && app.collision.vao) {
                cr::Material colMat; // translucent so the painted floor shows through
                colMat.culling = 2; // (none)
                colMat.properties = 8;
                colMat.blendSrc = 4;
                colMat.blendDst = 5;
                colMat.diffuse[3] = 0.45f;
                colMat.ambient[0] = colMat.ambient[1] = colMat.ambient[2] = 0;
                r.drawMesh(app.collision, nullptr, mvp, colMat);
                if (app.triggerMesh.vao) r.drawMesh(app.triggerMesh, nullptr, mvp, colMat);
            }
            r.end3D();
            if (scriptCam) promptLater(mvp, 0, 0, SW, H);
            else promptLater(mvp, vx, vy, vw, vh);
        }
        r.setOrigin(0); // (the foreground with the painting and the 3D: the screen's origin)
        if (app.foreground.id && !hidden) drawLayer(app.foreground);
        drawSceneEffects(app);
        r.setOrigin(0);
    } else { // Models and Maps share the 3D path
        animateModel(app, dt);
        if (app.mode == Mode::Maps) {
            animateNpcs(app, dt);
            updatePlayer(app, dt, app.yaw);
        }

        r.fillRect(0, 0, SW, H, 0.22f, 0.24f, 0.28f, 1);
        const LoadedModel& m = app.model;
        const float dist = m.radius * 2.6f * app.zoom;
        // Orbit in Y-up world space; Z-up models are rotated into it
        const cr::Mat4 world = app.zUp ? cr::Mat4::zUpToYUp() : cr::Mat4{};
        const cr::Vec3 c = app.zUp ? cr::Vec3{m.center.x, m.center.z, -m.center.y} : m.center;
        const cr::Vec3 eye{c.x + dist * std::cos(app.pitch) * std::sin(app.yaw), c.y + dist * std::sin(app.pitch),
                           c.z + dist * std::cos(app.pitch) * std::cos(app.yaw)};
        const cr::Mat4 view = cr::Mat4::lookAt(eye, c, {0, 1, 0});
        const cr::Mat4 proj = cr::Mat4::perspective(0.8f, r.aspect(), m.radius * 0.01f, m.radius * 20.0f);
        r.setCamera(m.radius * 0.01f, m.radius * 20.0f, 0.8f);
        const cr::Mat4 mvp = proj * view * world;
        r.begin3D();
        if (app.mode == Mode::Maps) {
            cr::Material occluder; // field props: shown as translucent grey in the 3D view
            occluder.culling = 2; // (none)
            occluder.properties = 8;
            occluder.blendSrc = 4;
            occluder.blendDst = 5;
            occluder.ambient[0] = occluder.ambient[1] = occluder.ambient[2] = 0.35f;
            occluder.diffuse[0] = occluder.diffuse[1] = occluder.diffuse[2] = 0;
            occluder.diffuse[3] = 0.5f;
            drawLoaded(app, m, mvp, &occluder);
            drawNpcs(app, mvp);
        } else {
            drawLoaded(app, m, mvp);
        }
        if (app.mode == Mode::Maps && app.havePlayer && playerShown(app))
            drawLoaded(app, app.player, mvp * playerWorld(shownWalker(app)), nullptr, shownPlayerAlpha(app), -1.0f, app.playerFaded), modelDrawn(app);
        if (app.mode == Mode::Maps) drawFieldShadows(app, mvp);
        if (app.mode == Mode::Maps && app.puzzle.stage >= 0) puzzle::drawFx(app, mvp);
        if (app.mode == Mode::Maps) drawEffects(app, app.fieldEffects, mvp, &eye, &c);
        if (app.mode == Mode::Maps && app.collision.vao && app.showCollision) {
            cr::Material colMat;          // opaque, untextured, double-sided, depth test + write
            colMat.culling = 2; // (none)
            colMat.properties = 8 | 16;
            colMat.ambient[0] = colMat.ambient[1] = colMat.ambient[2] = 0;
            r.drawMesh(app.collision, nullptr, mvp, colMat);
            if (app.triggerMesh.vao) r.drawMesh(app.triggerMesh, nullptr, mvp, colMat);
        }
        r.end3D();
        if (app.mode == Mode::Maps) promptLater(mvp, 0, 0, SW, H);
    }
    // On-screen status: window title bars are unreliable (Wayland) or absent (Android)
    std::vector<std::string> lines{app.status};
    if (app.mode == Mode::Maps)
        lines.insert(lines.end(), {"Left/Right: map   PgUp/PgDn: jump 10   B: background   C: collision   F: smooth filter",
                                   "M: other map using this collision   drag/wheel: camera   Tab: textures",
                                   "WASD: walk (Shift: run)   E/Enter: examine   P: player   O: party member   N: NPCs   V: volume"});
    else if (app.mode == Mode::Models)
        lines.insert(lines.end(), {"Left/Right: model   PgUp/PgDn: jump 10   N/B: animation   Space: pause",
                                   "-/=: speed   U: up-axis   F: smooth filter   drag/wheel: camera   Tab: maps"});
    else
        lines.push_back("Left/Right texture  Tab models");
    r.endScene(); // the scene is complete: upscaled to the frame (when on); the UI over it at full size
    if (prompt.on) {
        r.setOrigin(0);
        drawPrompt(app, prompt.vp, prompt.x, prompt.y, prompt.w, prompt.h);
    }
    if (app.mode == Mode::Maps) {
        if (app.fieldHidden && !app.booting && !fieldHiddenDrawn) r.fillRect(0, 0, SW, H, 0, 0, 0, 1); // Screen's toggle: the field not drawn (drawBack / mdl_put skipped)
        // (Screen's fade (189): drawFrontFade, over the portraits and the message window, under the text)
        for (app.menuMask.clock += dt; app.menuMask.clock >= 1.0f / kFramesPerSecond; app.menuMask.clock -= 1.0f / kFramesPerSecond)
            stepMenuMask(app);
        if (const float ba = backFadeAlpha(app); ba > 0.001f) // (Screen op 58's back mask: under all the 2D)
            r.fillRect(0, 0, SW, H, app.backFade.grey, app.backFade.grey, app.backFade.grey, ba);
        drawMenuMask(app);
    }
    r.setPictureLayer(false); // (the interface from here: kept clear of a camera's cutout - the pictures among it marked as they come)
    r.setOrigin(r.uiX()); // the game's 2D from here on: its 1024 x 768 layout, centred
    app.order2d = App::Order2D();
    // A message window this frame (the calls of drawMessageBox below): the front fade waits for its
    // text - else it goes over the portraits at once
    const bool heldNow = app.heldPage && !(!app.runner.running() || !app.dialogue.empty() || app.lastPage.empty());
    const bool messageNow = app.mode == Mode::Maps && (!app.dialogue.empty() || ((app.choiceFlag >= 0 || app.choiceOut > 0) && !app.lastPage.empty()) ||
                                                       (app.choiceFlag < 0 && app.choiceOut == 0 && (heldNow || (app.msgWin.state != 0 && app.msgWin.state != 6))));
    if (app.mode == Mode::Maps) {
        if (!app.dialogue.empty()) { // 0x1c: 1 = the left speaks, 2 = the right; the other side dims
            const size_t pi = std::min(app.dialoguePage, app.dialogue.size() - 1);
            if (pi < app.dialogueInfo.size() && app.dialogueInfo[pi].side)
                for (App::Portrait& p : app.portraits)
                    if (p.side) p.shade = (p.side < 0) == (app.dialogueInfo[pi].side == 1) ? 1.0f : 128.0f / 255.0f;
        }
        for (const App::Portrait& p : app.portraits) // Tex2d: portraits and title cards (over a battle in its talks)
            if (p.tex.id && p.alpha > 0.001f && (!app.battle.active || battletalk::on(app))) {
                // (a full-screen card or a picture in the middle - a title card, a door laid over the painting -: the
                // picture's; a side portrait, with the speakers' window: the interface's)
                r.setPictureLayer((p.flags & 0x8000) != 0 || p.side == 0);
                if (p.flags & 0x8000) { // a full-screen card (tex2d_img_prc): the iPad's sheets hold a
                    // 1024 x 768 picture for the screen (tex2d (-32, -64)), 2.2.0's and the Vita's a 960 x
                    // 640 one for tex2d (0, 0) 480 x 320. Scaled to cover the screen - the whole width in
                    // widescreen -, centred and cut at the sides or top and bottom (the iPhone layout's
                    // screen: (32, 64) 960 x 640); the slide moves it
                    const bool phone = r.phoneLayout(), small = app.phoneData || app.vitaOnly;
                    const float pw = small ? 960.0f : 1024.0f, ph = small ? 640.0f : 768.0f;
                    // (the iPhone layout's visible screen in its units - 960 x 640 at 3:2, wider on a wider phone -, covered
                    // as the other layouts' are: a 20:9 phone's screen filled, not pillarboxed)
                    const float vw = phone ? r.screenW() / r.layoutScale() : SW, vh = phone ? 640.0f : float(H), top = phone ? 64.0f : 0.0f;
                    const float k = std::max(vw / pw, vh / ph);
                    r.drawQuadUV(p.tex, 512 - pw * k / 2 + p.x, top + (vh - ph * k) / 2 + p.y, pw * k, ph * k, 0, 0, pw, ph,
                                 p.shade, p.shade, p.shade, p.alpha);
                    app.order2d.portrait = ++app.order2d.seq;
                    continue;
                }
                // (an _hd picture at half its pixels in tex2d units - the screen's pixels here -, any other whole)
                const float bw = float(p.tex.width) * (p.hd ? 1.0f : 2.0f), bh = float(p.tex.height) * (p.hd ? 1.0f : 2.0f);
                const float w = bw * p.scale, h = bh * p.scale; // zooms about its centre
                // Widescreen: side portraits keep to the screen's edges (as the later widescreen
                // release does), centre images to the middle
                const float edge = p.side < 0 ? wideLeft(app) - r.uiX() : p.side > 0 ? wideRight(app) - r.uiX() : 0.0f; // (inside the safe area)
                const float x = edge + p.x - (w - bw) / 2, y = p.y - (h - bh) / 2;
                r.drawQuadUV(p.tex, x, y, w, h, p.side == 1 ? float(p.tex.width) : 0, 0,
                             p.side == 1 ? -float(p.tex.width) : float(p.tex.width), float(p.tex.height), p.shade,
                             p.shade, p.shade, p.alpha); // right-hand portraits are mirrored (slot +0xe)
                app.order2d.portrait = ++app.order2d.seq;
            }
        r.setPictureLayer(false);
        if (app.itemWindowOpen) drawItemBand(app); // Uty_GetItem
        if (!messageNow && !(app.mode == Mode::Maps && app.battle.active)) drawFrontFade(app); // (a battle's: over its 2D, below)
    }
    if (fieldMenuWanted(app)) { // the corner button and its bar
        app.fieldMenu.fade = fieldSceneRunning(app) ? 0 : 320; // (back the frame the scene ends)
        for (app.fieldMenu.clock += dt; app.fieldMenu.clock >= 1.0f / kFramesPerSecond; app.fieldMenu.clock -= 1.0f / kFramesPerSecond)
            stepFieldMenu(app), stepPuzzleHud(app), stepTouchPad(app);
        drawFieldMenu(app);
        drawTouchPad(app);
        r.setOrigin(r.uiX());
    } else {
        app.fieldMenu.fade = 0, app.fieldMenu.clock = 0, touchPadUp(app);
        // (_MfMenu_RestFieldState 32570-32588, from CampMainClr / OptionClr / SaveLoadClr: the bar shut,
        // its buttons back in the corner)
        if (app.campOpen || app.optionsOpen || app.saveScreen.open) app.fieldMenu.open = false, app.fieldMenu.anim = 0;
    }
    if (app.mode == Mode::Maps && app.puzzleBanner.on) { // Uty_PuzzleStart_Put, over the scene that runs it
        drawPuzzleBanner(app);
        r.setOrigin(r.uiX());
    }
    r.setPictureLayer(true); // (script pictures and logos: the picture's - a door laid over the painting stays on it)
    if (app.mode == Mode::Maps && app.texDisp.on) drawTexDisp(app);
    if (app.mode == Mode::Maps && app.vitaLogo.phase) drawVitaLogo(app);
    r.setPictureLayer(false);
    if (app.mode == Mode::Maps && app.tutoTex.on) drawTutoTex(app);
    if (app.mode == Mode::Maps && app.exclamation) drawExclamation(app);
    if (app.mode == Mode::Maps && app.padArt) drawPadArt(app);
    if (app.mode == Mode::Maps && app.battle.active) {
        drawBattleHud(app, W, H);
        // (gameapp_prc, 2.2.0 0x5b28: tex2d_prc_2d - the battle's 2D - then PutMask: the opening white washes the
        // badge, the rows and the banner with the scene)
        if (!messageNow) drawFrontFade(app);
    }
    if (app.mode == Mode::Maps && app.titleOpen && !app.optionsOpen && !app.saveScreen.open && // (the offer's windows over it)
        !app.charSelectOpen && !app.scenariosOpen && !app.manualOpen)
        drawTitleMenu(app);
    if (app.optionsOpen) {
        for (app.optionsClock += dt; app.optionsClock >= 1.0f / kFramesPerSecond; app.optionsClock -= 1.0f / kFramesPerSecond)
            stepOptions(app);
        if (!app.campOpen && !app.saveScreen.open) drawOptions(app, W, H); // (else above those, below)
    }
    if (!app.hideHud && app.showHud) app.hud.draw(r, lines);
    if (app.mode == Mode::Maps && app.worldChoiceOpen) { // Util 1: the World Select
        for (app.worldSelect.clock += dt; app.worldSelect.clock >= 1.0f / kFramesPerSecond && app.worldChoiceOpen;
             app.worldSelect.clock -= 1.0f / kFramesPerSecond)
            stepWorldSelect(app);
        drawWorldSelect(app);
        r.setOrigin(r.uiX());
    }
    if (app.mode == Mode::Maps && (app.choiceFlag >= 0 || app.choiceOut > 0)) { // Util 3: Yes / No beside the question
        if (app.dialogue.empty() && !app.lastPage.empty()) drawMessageBox(app, app.lastPage, "", false, "");
        // __menuu_EventPut: ComUty_YesNoChoiceDraw - the plates at (336, 104) and (336, 160) of
        // window 0, which slides in from 360 to the right - linearly, fading in (ComUty_WinDispOn(.., 0x168, 0): PrcWin
        // state 2 / SetWinXY2, 360 270 180 90 0 at alpha 0 63 127 191 255; YesNoChoicePosDraw with the window's alpha);
        // answered on F (choiceOut 2), home and whole on F, then out to the right linearly (SetWinXY2) - 90 px whole on
        // F+1 - fading from F+2 to 0 on F+5 (WinDispOff: ClrWin's whole frame, FUN_0001c260): campWinOff
        const float t = std::min(1.0f, float(app.choiceAnim) / 4.0f);
        const CampWin out = campWinOff(app.choiceOut, 2, 360);
        const float dx = app.choiceOut > 0 ? out.dx : 360 * (1 - t), pa = std::floor(255 * (app.choiceOut > 0 ? out.a : t)) / 255.0f;
        if (app.windowTex.id) {
            app.menu.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
            r.setOrigin(r.uiX());
            const PhoneMenu phoneMenu(app, app.menu);
            // (__menuu_EventPrc 0x76e24 clears the lit plate (DAT_000d36f0) every frame and
            // ComUty_YesNoChoiceProc sets it only while a finger is down on one: touch play shows both
            // dark; keys and pads keep the cursor's lit. The Vita's EventPrc (0x81052a0a) keeps its
            // DAT_81121cc8 between frames: a cursor, lit after a tap too)
            // (a finger on one lights it - held, answered as it lifts there: pressRelease)
            const bool lit = menuCursorLit(app);
            const bool hy = pressIn(app, kPressChoice, r.uiX(), 336, 104, 136, 40), hn = pressIn(app, kPressChoice, r.uiX(), 336, 160, 136, 40);
            const bool on = app.choiceFlag >= 0;
            app.menu.plate(336 + dx, 104, 0, 0, on && ((lit && !hn && app.choiceCursor == 0) || hy), pa, false);
            app.menu.plate(336 + dx, 160, 1, 1, on && ((lit && !hy && app.choiceCursor == 1) || hn), pa, false);
        } else {
            const float cx = W - 260, cy = H - 360;
            r.fillRect(cx, cy, 200, 110, 0.05f, 0.08f, 0.2f, 0.85f);
            app.choiceHud.drawAt(r, {std::string(app.choiceCursor == 0 ? "> " : "  ") + "Yes",
                                     std::string(app.choiceCursor == 1 ? "> " : "  ") + "No"},
                                 cx + 36, cy + 24, 2.0f, 0, 0, 0.0f);
        }
    }
    if (app.heldPage && (!app.runner.running() || !app.dialogue.empty() || app.lastPage.empty())) app.heldPage = false;
    if (app.mode == Mode::Maps && app.dialogue.empty() && app.heldPage && app.choiceFlag < 0 && app.choiceOut == 0) { // (a page that ended itself)
        std::string speaker;
        std::vector<std::vector<std::string>> name;
        if (app.lastPageInfo.nameId >= 0 && app.systemText.message(app.lastPageInfo.nameId, textLanguage(app), nullptr, name) &&
            !name.empty() && !name[0].empty())
            speaker = name[0][0];
        drawMessageBox(app, app.lastPage, speaker, false, "");
    }
    if (app.mode == Mode::Maps && !app.dialogue.empty()) {
        const size_t pi = std::min(app.dialoguePage, app.dialogue.size() - 1);
        std::string speaker; // PrcMsg 0x15: the name plate
        if (pi < app.dialogueInfo.size() && app.dialogueInfo[pi].nameId >= 0) {
            std::vector<std::vector<std::string>> name;
            if (app.systemText.message(app.dialogueInfo[pi].nameId, textLanguage(app), nullptr, name) && !name.empty() &&
                !name[0].empty())
                speaker = name[0][0];
        }
        const cr::MessageInfo* info = pageInfo(app);
        if (app.typeOn) app.textLimit = app.dialogueTyped;
        drawMessageBox(app, app.dialogue[pi], speaker, pageTyped(app) && !(info && info->closeAfter >= 0), std::string());
        app.textLimit = 1 << 30;
    } else if (app.mode == Mode::Maps && !app.heldPage && app.choiceFlag < 0 && app.choiceOut == 0 && app.msgWin.state != 0 && app.msgWin.state != 6) {
        // The window alone (PutWin draws it in every state but 6): fading in before its text, up
        // without any (the opening's black band stands 600 frames before its first line), or fading out
        drawMessageBox(app, {}, "", false, "");
    }
    drawFrontFade(app); // (189: over the message window, when no text came)
    r.setOrigin(r.uiX());
    if (app.nowLoading.on && app.nowLoading.cell >= 0 && app.windowTex.id) { // NowLoadProc (draw order 500): 8 frames of (820 + 24k, 96, 24 x 24) at tex2d (464, 320)
        app.menu.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
        r.setOrigin(r.uiX());
        const bool phone = app.renderer.phoneLayout(); // 2.2.0: (448, 288), the iPhone screen's corner
        app.menu.piece((phone ? 448 : 464) + 16, (phone ? 288 : 320) + 32, 820 + 24.0f * float(app.nowLoading.cell), 96, 24, 24, 1);
    }
    // The menus over everything else (Options draws above them)
    if (app.charSelectOpen) {
        ++app.charSelectAnim;
        drawCharSelect(app);
    }
    if (app.scenariosOpen) {
        for (app.scenariosClock += dt; app.scenariosClock >= 1.0f / kFramesPerSecond && app.scenariosOpen;
             app.scenariosClock -= 1.0f / kFramesPerSecond)
            stepScenarios(app);
        if (app.scenariosOpen) drawScenarios(app);
    }
    if (app.campOpen && !app.optionsOpen) {
        for (app.campClock += dt; app.campClock >= 1.0f / kFramesPerSecond && app.campOpen; app.campClock -= 1.0f / kFramesPerSecond)
            stepCamp(app);
        if (app.campOpen) drawCamp(app);
    }
    if (app.mapScreen.open) {
        for (app.mapScreen.clock += dt; app.mapScreen.clock >= 1.0f / kFramesPerSecond; app.mapScreen.clock -= 1.0f / kFramesPerSecond)
            stepMapScreen(app);
        drawMapScreen(app);
    }
    if (app.lastBattle.open) {
        for (app.lastBattle.clock += dt; app.lastBattle.clock >= 1.0f / kFramesPerSecond; app.lastBattle.clock -= 1.0f / kFramesPerSecond)
            stepLastBattle(app);
        drawLastBattle(app);
    }
    if (app.staffRoll.open) {
        const bool* keys = SDL_GetKeyboardState(nullptr); // the corner button held: Space / Enter, or the mouse there
        float mx = 0, my = 0;
        const bool held = SDL_GetMouseState(&mx, &my) & SDL_BUTTON_LMASK;
        bool corner = false;
        if (held) {
            int ww = 0, wh = 0;
            SDL_GetWindowSize(app.window, &ww, &wh);
            float lx, ly, tx, ty;
            r.toLogical(mx * (ww > 0 ? float(r.frameWidth()) / float(ww) : 1.0f), my * (wh > 0 ? float(r.frameHeight()) / float(wh) : 1.0f), lx, ly);
            logicalToTex2d(app, lx, ly, tx, ty);
            const float ey = app.staffRoll.edgeY; // (Android: the button at y -oy)
            corner = app.staffRoll.phone ? tx >= 444 && tx < 476 && ty >= -ey && ty < 32 - ey : tx >= 460 && tx < 492 && ty >= -32 && ty < 0;
        }
        app.staffRoll.fast = keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_RETURN] || corner ||
                             (app.pad && SDL_GetGamepadButton(app.pad, SDL_GAMEPAD_BUTTON_WEST)); // (the Vita's □ held: __menuu_StaffRollPrc 2, 0x8000)
        for (app.staffRoll.clock += dt; app.staffRoll.clock >= 1.0f / kFramesPerSecond; app.staffRoll.clock -= 1.0f / kFramesPerSecond)
            stepStaffRoll(app);
        drawStaffRoll(app);
    }
    if (app.shop.open) {
        for (app.shopClock += dt; app.shopClock >= 1.0f / kFramesPerSecond; app.shopClock -= 1.0f / kFramesPerSecond)
            stepShop(app);
        if (app.shop.open) drawShop(app);
    }
    if (app.saveScreen.open) {
        for (app.saveClock += dt; app.saveClock >= 1.0f / kFramesPerSecond; app.saveClock -= 1.0f / kFramesPerSecond)
            stepSaveScreen(app);
        if (app.saveScreen.open) drawSaveScreen(app);
    }
    if (app.resumePrompt && !app.optionsOpen) drawResumePrompt(app);
    if (app.optionsOpen && (app.campOpen || app.saveScreen.open)) drawOptions(app, W, H);
    if (app.manualOpen) {
        for (app.manualMsg.clock += dt; app.manualMsg.clock >= 1.0f / kFramesPerSecond && app.manualOpen;
             app.manualMsg.clock -= 1.0f / kFramesPerSecond)
            stepManual(app);
        if (app.manualOpen) drawManual(app);
    }
    drawQuitAsk(app); // (Esc / Back's question over the field and its screens: the title draws its own)
    stepTrophies(app, realDt); // (the system's notification: over everything, at its own pace)
    drawTrophyNotice(app);
    drawStickPointer(app); // (the port's: a controller's touch in a puzzle room)
    r.setOrigin(0);
    r.endFrame(present);
}

void setMode(App& app, Mode mode) {
    app.mode = mode;
    if (mode == Mode::Models) showModel(app, app.modelIndex);
    if (mode == Mode::Maps) showMap(app, app.mapIndex);
    updateTitle(app);
}

void step(App& app, int delta) {
    if (app.mode == Mode::Textures) showTexture(app, app.texIndex + delta);
    else if (app.mode == Mode::Models) showModel(app, app.modelIndex + delta);
    else showMap(app, app.mapIndex + delta);
}

} // namespace crapp
