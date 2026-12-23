#include "app/app.hpp"

namespace crapp {

// ---- Battles (btl_main) ----

// The pair's average level (the encounter tables' minimum levels)
int partyLevel(const App& app) {
    const int route = std::clamp(app.playerChar / 2, 0, 3);
    return (app.game.party[size_t(2 * route)].level + app.game.party[size_t(2 * route + 1)].level) / 2;
}

// A system text's first line (sys.evt ids >= 51000), empty if none; `name` fills string 0
std::string sysText(const App& app, int id, const std::string& name) {
    std::vector<std::vector<std::string>> pages;
    if (app.systemText.message(id, textLanguage(app), nullptr, pages, nullptr,
                               [&](int n) { return n == 0 || n == 9 ? name : std::string(); }) &&
        !pages.empty() && !pages[0].empty())
        return pages[0][0];
    return std::string();
}

// The package action for battle action slot `slot`: the built-in action numbered slot + 1
// (named "built-in <n>.<m>"); -1 if the package has none

// _btl_anm_load: the package slots a battle fighter's model has - those _btlanmtbl marks
// (_read_mdl_mem_mca2: model * 15 + slot, flat, so past the row's end the next model's), the party's
// 1, 4, 6 and 7 always (_read_mdl_set3); the rest stay empty
void battleSlotsLoaded(LoadedModel& lm, int modelId, bool party, bool six) {
    int count = 0; // (the package's slots: its built-in actions' numbers)
    for (int i = 0; i < lm.builtin && i < int(lm.actions.size()); ++i) {
        const std::string& n = lm.actions[size_t(i)].name;
        if (n.rfind("built-in ", 0) == 0) count = std::max(count, SDL_atoi(n.c_str() + 9));
    }
    lm.slotOn.assign(size_t(std::max(count, 1)), 0);
    const signed char* table = &cr::kBattleAnimTable[0][0];
    const int total = cr::kNumBattleModels * cr::kBattleAnimTableWidth;
    for (int s = 0; s < int(lm.slotOn.size()); ++s) {
        const int at = modelId * cr::kBattleAnimTableWidth + s;
        lm.slotOn[size_t(s)] = (modelId >= 0 && at < total && table[at] != 0) || (party && (s == 1 || s == 4 || s == 6 || s == 7)) ||
                               (six && s == 6);
    }
}

// _mdl_set_act_motion_nextanm: a slot whose motion is 3 frames or less (an empty one, or a 1-frame
// stand-in) passes to the next, round the model's slots, until one has more
int realSlot(const LoadedModel& lm, int slot) {
    int count = 0;
    for (int i = 0; i < lm.builtin && i < int(lm.actions.size()); ++i) {
        const std::string& n = lm.actions[size_t(i)].name;
        if (n.rfind("built-in ", 0) == 0) count = std::max(count, SDL_atoi(n.c_str() + 9));
    }
    for (int k = 0; k < count; ++k) {
        const int s = (slot + k) % count, i = battleAction(lm, s);
        if (i >= 0 && lm.actions[size_t(i)].duration > 3) return s;
    }
    return slot;
}

int battleAction(const LoadedModel& lm, int slot) {
    if (!lm.slotOn.empty() && (slot < 0 || slot >= int(lm.slotOn.size()) || !lm.slotOn[size_t(slot)])) return -1; // (not loaded)
    const std::string want = "built-in " + std::to_string(slot + 1) + ".";
    for (int i = 0; i < lm.builtin && i < int(lm.actions.size()); ++i)
        if (lm.actions[size_t(i)].name.rfind(want, 0) == 0) return i;
    return -1;
}

App::Battle::Actor* battleActor(App& app, int fighter) {
    for (App::Battle::Actor& a : app.battle.actors)
        if (a.fighter == fighter) return &a;
    return nullptr;
}

// _btlanm_get_max_frm (2.2.0 0x41c18, decomp 39963-39975): the fighter's model's action `slot` (+0x398 + slot x
// 0x18, the raw slot - no passing on as nextanm does) frames less one, truncated
int battleMaxFrame(App& app, int fighter, int slot) {
    const App::Battle::Actor* u = battleActor(app, fighter);
    if (!u) return 0;
    const LoadedModel& lm = app.battle.models[u->model];
    const int i = battleAction(lm, slot);
    return i >= 0 ? std::max(0, int(lm.actions[size_t(i)].duration - 1.0f)) : 0;
}

// Plays action slot `slot` from its start; `then` >= 0 follows it once it ends (else it loops).
// mdl_set_act_motion / _nextanm / _loop (2.2.0 10270-10345, 9805-9853): the slot already playing (the
// model's +0x564 against the slot asked for) goes on as it is - _loop's only clears its follower -;
// another blends in over 2 frames from this frame (MotionBlend::change: the old at its next frame
// under the new at 0, then the new alone at 0). `cut`: _mdl_set_act / _mdl_set_act_nextanm2 (9033-9058,
// 9704-9732) - bound with no controllers, the new at 0 at once, started over even when playing
void playSlot(App& app, App::Battle::Actor& a, int slot, int then, bool cut) {
    const LoadedModel& lm = app.battle.models[a.model];
    if (!cut && a.action >= 0 && a.slot == slot) {
        if (then == -1) a.then = -1;
        return;
    }
    const int oldAction = a.action;
    const float oldEnd = oldAction >= 0 && oldAction < int(lm.actions.size()) ? lm.actions[size_t(oldAction)].duration - 1 : 0;
    const float oldTime = std::clamp(a.time, 0.0f, std::max(oldEnd, 0.0f)); // (its frame as this frame would show it)
    slot = realSlot(lm, slot);
    a.slot = slot;
    a.action = battleAction(lm, slot);
    if (a.action < 0) { // the model hasn't that one: stand
        a.slot = btlui::kSlotIdle;
        a.action = battleAction(lm, btlui::kSlotIdle);
    }
    a.time = 0;
    a.then = then;
    a.castRest = false;
    a.loopFrom = a.loopTo = -1;
    a.blend.change(a.action, oldTime, cut, lm.actions);
}

// _mdl_set_act_nextanm(model, 0) (2.2.0 9079-9091): the slot playing keeps on, its loop cleared, and
// the idle follows it once it ends (nothing when the idle plays)
void endIntoIdle(App::Battle::Actor& a) {
    if (a.action >= 0 && a.slot == btlui::kSlotIdle) return;
    a.then = btlui::kSlotIdle;
    a.loopFrom = a.loopTo = -1;
}

float actorDuration(App& app, const App::Battle::Actor& a) {
    const LoadedModel& lm = app.battle.models[a.model];
    return a.action >= 0 && a.action < int(lm.actions.size()) ? lm.actions[size_t(a.action)].duration : 0.0f;
}

// The frames an actor's action loops over as stepBattle wraps it (mdl_set_act_motion_loop's, else the slot's,
// else the whole clip), for its pose between two steps: the loop's last frame blends toward its first, not into
// the clip's frames past the loop. Only a looping action (then -1); held ones (-2 / -3) never wrap
// (metastigma's fork, PR #12)
void actorLoopRange(App& app, const App::Battle::Actor& a, float& start, float& end) {
    start = end = -1.0f;
    if (a.then != -1) return;
    if (a.loopTo > a.loopFrom) {
        start = float(a.loopFrom), end = float(a.loopTo);
        return;
    }
    const cr::BattleAnim anim = app.battleData.anim(a.modelId, a.slot);
    if (anim.loopEnd > anim.loopStart) {
        start = float(anim.loopStart), end = float(anim.loopEnd);
        return;
    }
    const float duration = actorDuration(app, a);
    if (duration > 0.0f) start = 0.0f, end = duration;
}

// Where the damage numbers start: over the actor's model
cr::Vec3 actorHead(App& app, const App::Battle::Actor& a) {
    // __dmg_set: btlcamera_getpos(actor, 0x44e) - the model's node 1102 (else over its bounds)
    const cr::Vec3 p = actorPoint(app, a, 1102);
    if (p.x != a.pos.x || p.y != a.pos.y || p.z != a.pos.z) return p;
    const LoadedModel& lm = app.battle.models[a.model];
    return a.pos + cr::Vec3{0, (lm.center.y + lm.radius * 0.6f) * a.scale, 0};
}

// btlcamera_set: camera `id` (sys.evt section 15), its values over 9000 relative to fighter `actor`
void setBattleCamera(App& app, int id, int actor, bool held) {
    // _btlcamera_set (2.2.0 0x5fd6c): the camera (+0xa80 / +0xa8e), its actor (+0xa8c), held (+0xa90). A
    // moving (raw[7]) or turning (raw[14]) one starts its count (+0xa88) again over raw[15] (+0xa8a) unless
    // the actor is -98..-1; a turning one given a negative actor makes one step (raw[15] negated, actor 0);
    // a turning one's 10000..10002 is the battle's counter (+0xae0: camHold), 10003 40
    App::Battle& b = app.battle;
    const cr::BattleCamera* c = app.battleData.camera(id);
    if (!c) return;
    const int16_t* r = c->raw;
    b.cam = id;
    b.camActor = actor;
    b.camHeld = held;
    b.camLive = true;
    ++b.camSets;
    if ((r[7] != 0 || r[14] != 0) && (actor >= 0 || actor < -98)) {
        b.camFrame = 0;
        b.camDur = r[15];
        if (r[7] == 0) {
            if (actor < 0) b.camDur = -r[15], b.camActor = 0;
            if (b.camDur >= 10000 && b.camDur <= 10002) b.camDur = b.camHold;
            if (b.camDur == 10003) b.camDur = 40;
        }
    }
}

// _btlcamera_prc (0x6007c, end of btl_main) and btl_prc's FUN_0000b4d8 / b580: the wanted eye and target -
// still (once; any negative actor), turning raw[14] degrees about the target over the count (yaw from
// mceUtil3D_atan2 less a quarter turn, the eye at the whole 3D distance), or moving from the first pair of
// points to the second; the count goes up before it's used. A camera ends when its count is over (a still
// one at once), but 10001 / 10002 hold and 0x48 turns for ever. Unless held, the shown eye and target chase
// the wanted by a fifth a frame (+0xfc / +0x100 = 5.0) for the formation (< 0x0e), victory (0x45..0x47),
// cast (0x49..0x5c) and 0x21b cameras once their count passes 1, and cut (_Clr_evcv) for the rest
void stepBattleCamera(App& app) {
    App::Battle& b = app.battle;
    b.camSnapped = false;
    if (b.camLive) {
        const cr::BattleCamera* c = app.battleData.camera(b.cam);
        if (!c) { b.camLive = false; return; }
        const int16_t* r = c->raw;
        cr::Vec3 base{0, 0, 0};
        if (b.camActor >= 0)
            for (const App::Battle::Actor& a : b.actors) // btlcamera_getpos: its node 1003 (0x3eb) as it moves
                if (a.fighter == b.camActor) base = actorPoint(app, a, 1003);
        auto rel = [](int v, float at) { return v > 9000 ? float(v - 10000) + at : float(v); };
        b.camRoll = float(r[6]); // (+0xf8 = raw[6]; a moving camera's goes on to raw[13] below)
        if ((r[7] == 0 && r[14] == 0) || b.camActor < 0) {
            b.camWantEye = {rel(r[0], base.x), rel(r[1], base.y), rel(r[2], base.z)};
            b.camWantTarget = {rel(r[3], base.x), rel(r[4], base.y), rel(r[5], base.z)};
            b.camLive = false;
        } else if (r[7] == 0) {
            const cr::Vec3 e{rel(r[0], base.x), rel(r[1], base.y), rel(r[2], base.z)};
            const cr::Vec3 t{rel(r[3], base.x), rel(r[4], base.y), rel(r[5], base.z)};
            const cr::Vec3 d = t - e;
            const float dist = std::sqrt(cr::dot(d, d)), flat = std::sqrt(d.x * d.x + d.z * d.z);
            ++b.camFrame;
            const float turn = 2.0f * 3.14159265f;
            float yaw = std::atan2(d.z, d.x) - turn * 0.25f;
            yaw += float(r[14]) * float(b.camFrame) / float(std::max(1, std::abs(b.camDur))) / 360.0f * turn;
            const float pitch = std::atan2(d.y, flat);
            b.camWantTarget = t;
            b.camWantEye = {t.x + std::sin(yaw) * dist, t.y - std::sin(pitch) * dist, t.z - std::cos(yaw) * dist};
            if (b.camFrame >= b.camDur) { // (2.2.0 0x6007c: only 0x48 starts again - 10001 / 10002 end like the rest)
                if (b.cam == 0x48) b.camFrame = 0;
                else b.camLive = false;
            }
        } else {
            ++b.camFrame;
            const float k = b.camDur != 0 ? float(b.camFrame) / float(b.camDur) : 1.0f;
            auto at = [&](int i, float o) { return rel(r[i], o) + (rel(r[i + 7], o) - rel(r[i], o)) * k; };
            b.camWantEye = {at(0, base.x), at(1, base.y), at(2, base.z)};
            b.camWantTarget = {at(3, base.x), at(4, base.y), at(5, base.z)};
            b.camRoll = float(r[6]) + float(r[13] - r[6]) * k;
            if (b.camFrame >= b.camDur) b.camLive = false;
        }
        if (!b.camHeld) {
            const int id = b.cam;
            if (b.camFrame > 1 && (id < 0x0e || (id >= 0x49 && id <= 0x5c) || (id >= 0x45 && id <= 0x47) || id == 0x21b))
                b.camEase = 5;
            else b.camSnapped = true; // (_Clr_evcv: flag 0x800, cleared after the frame)
        }
    }
    if (b.camSnapped) b.camEye = b.camWantEye, b.camTarget = b.camWantTarget;
    b.camEye = b.camEye + (b.camWantEye - b.camEye) * (1.0f / b.camEase);
    b.camTarget = b.camTarget + (b.camWantTarget - b.camTarget) * (1.0f / b.camEase);
    if (SDL_getenv("CR_BATTLE_CAMLOG")) // debugging: the shown camera each battle frame
        std::printf("camlog %d phase %d/%d cam %#x actor %d count %d/%d ease %.0f eye %.3f %.3f %.3f target %.3f %.3f %.3f roll %.1f\n", b.frames,
                    int(b.phase), b.phaseFrames, b.cam, b.camActor, b.camFrame, b.camDur, b.camEase, b.camEye.x, b.camEye.y, b.camEye.z,
                    b.camTarget.x, b.camTarget.y, b.camTarget.z, b.camRoll);
}

// The camera shown this frame: the eased eye and target, and the roll (+0xf8, not eased)
void battleCameraView(App& app, cr::Vec3& eye, cr::Vec3& target, float* roll = nullptr) {
    eye = app.battle.camEye, target = app.battle.camTarget;
    if (roll) *roll = app.battle.camRoll;
}

// The cameras the menus and actions use (menub_mainPrc, btlord_make_select, btlact_*_init)
int monsterSize(const App& app, int fighter) {
    const cr::Fighter& f = app.battle.rules.f[size_t(std::clamp(fighter, 0, 4))];
    return f.def ? f.def->size : 1;
}
// read_btlcpl's per-slot camera index (0xd3220): formation row, enemy slot
int enemyCameraSlot(const App& app, int fighter) {
    static const short kSlot[16][3] = {{0, 0, 0},   {0, 0, 0},    {23, 24, 0},  {25, 0, 0},   {0, 0, 0},    {1, 2, 0},
                                       {3, 4, 5},   {6, 0, 0},    {7, 8, 0},    {9, 10, 11},  {12, 13, 0},  {14, 0, 0},
                                       {15, 16, 0}, {17, 18, 19}, {20, 21, 0},  {22, 0, 0}};
    if (fighter < 2) return 0;
    return kSlot[std::clamp(app.battle.formation, 0, 15)][std::clamp(fighter - 2, 0, 2)];
}

// __menub_mainPrc (12411 / 12572-12579): the target cursor's camera - cut to as the targets come up,
// then, as the cursor moves, eased in by a half a frame (+0xfc / +0x100 = 2.0) and set held
// (btlcamera_set(.., 1): btlcamera_prc leaves the easing alone)
void cameraForTarget(App& app, int target, bool group, bool cursor) {
    App::Battle& b = app.battle;
    if (target < 2) setBattleCamera(app, group ? 0x26 + (b.rules.pair ? 1 : 0) : b.rules.pair ? 30 : 28 + target, 0, cursor); // (_btlord_make_select: a party-wide scope's 0x26 + pair)
    else if (group) setBattleCamera(app, b.formation + 0x26, 2, cursor);
    else {
        const int size = monsterSize(app, target);
        setBattleCamera(app, size == 1 ? target + 0x1d : size + 0x20, target, cursor);
    }
    if (cursor) b.camEase = 2;
}

// _btlact_attack_init (2.2.0 0x15548, 10587-10633): random(3) drawn for every blow (que +0xc); a blow
// at a member (target +0x8e < 2) frames the attacker's camera slot (+0xa8; an enemy pair's 0x19) x 3 +
// 0x1b0 / 0x1b1 by the member hit (the pair's 0x1b2); a blow at a monster the target's slot x 4 +
// the draw + 0x78 for member 0's (+0x84 the attacker), 0xe0 for member 1's (the pair's 0x148)
void cameraForTurn(App& app, const cr::BattleTurn& t) {
    App::Battle& b = app.battle;
    b.attackVariant = -1, b.attackCam2At = -1;
    const int user = t.actors[0], target = firstTarget(t);
    if (t.kind == cr::kCmdAttack && target >= 0) {
        const int r = b.rules.random(3);
        b.attackVariant = r;
        if (target < 2) {
            const int slot = b.rules.enemyPair ? 0x19 : enemyCameraSlot(app, user);
            setBattleCamera(app, slot * 3 + (b.rules.pair ? 0x1b2 : target == 0 ? 0x1b0 : 0x1b1));
        } else
            setBattleCamera(app, r + enemyCameraSlot(app, target) * 4 + (b.rules.pair ? 0x148 : user == 0 ? 0x78 : 0xe0));
        return;
    }
    if (t.kind == cr::kCmdGene || t.kind == cr::kCmdItem) b.camHold = 25; // (gene_init / item_init: +0xae0 = 0x19)
    if (t.kind == cr::kCmdGene || t.kind == cr::kCmdItem || t.kind == cr::kCmdAttack) castCamera(app, t.kind, user);
}

// The camera on a gene's or item's user as it casts (_btlact_gene_init 0x3ef28 / _btlact_item_init
// 0x4033c; _btlact_none_init's is the item's): a member's 0x49 / 0x53 + member (the pair's + 2, actor
// 0), a size-1 monster's + 1 + its slot (an enemy pair's + 5), a bigger one's size + 4
void castCamera(App& app, int kind, int user) {
    const App::Battle& b = app.battle;
    const int first = kind == cr::kCmdItem ? 0x53 : 0x49;
    if (user < 2) setBattleCamera(app, b.rules.pair ? first + 2 : first + user, b.rules.pair ? 0 : user);
    else if (monsterSize(app, user) == 1) setBattleCamera(app, b.rules.enemyPair ? first + 5 : user + first + 1, user);
    else setBattleCamera(app, monsterSize(app, user) + first + 4, user);
}

// _btlact_gene (38345-38411) / _btlact_item (39085-39142) at the hit (state 1000), and state 0x100e
// after a barrier's bounce (38710-38772 / 39009-39071; the users now the targets): a side-wide action
// (scope 3 / 5) frames the first target's side - 0x67 / 0x68 (the pair) for the party, 0x69 / 0x6a (an
// enemy pair) for a size-1 monster, formation + 0x67 else (actor 0); a single target its own - member
// + 0x5d (the pair's 0x5f, actor 0), monster + 0x5e (an enemy pair's 0x62) or size + 0x61; some actions
// stay on the formation's view (formation + 0xc): genes 0xd7-0xd9, 0xde, 0xe8, 0x197, 0x19a, 0x1b1
// (0x100e: not 0x1b1), items 0x76-0x78 (0x100e: 0xd7-0xd9, 0xde, 0xe0, 0xe8, 0x197, 0x19a); model 8's
// gene 0xe4 the formation + 0x67; at 1000 an action on its own user keeps the cast camera
void hitCamera(App& app, const cr::BattleTurn& t, int target, bool bounce) {
    App::Battle& b = app.battle;
    const cr::BattleActionDef* a = app.battleActions.get(t.action);
    if (!a || target < 0) return;
    if (a->scope == 3 || a->scope == 5) {
        const int id = target < 2 ? (b.rules.pair ? 0x68 : 0x67) : monsterSize(app, target) == 1 ? (b.rules.enemyPair ? 0x6a : 0x69) : b.formation + 0x67;
        return setBattleCamera(app, id, 0);
    }
    const int x = t.action;
    const bool item = t.kind == cr::kCmdItem;
    const bool genes = (x >= 0xd7 && x <= 0xd9) || x == 0xde || x == 0xe8 || x == 0x197 || x == 0x19a;
    const bool still = bounce ? genes || (item && x == 0xe0) : item ? x >= 0x76 && x <= 0x78 : genes || x == 0x1b1;
    if (still) return setBattleCamera(app, b.formation + 0xc, 0);
    if (!bounce && !item && x == 0xe4) // (the user's model 8)
        if (const App::Battle::Actor* u = battleActor(app, t.actors[0]); u && u->modelId == 8) return setBattleCamera(app, b.formation + 0x67, 0);
    if (!bounce && target == t.actors[0]) return;
    if (target < 2) {
        if (b.rules.pair) setBattleCamera(app, 0x5f, 0);
        else setBattleCamera(app, target + 0x5d, target);
    } else if (monsterSize(app, target) == 1) setBattleCamera(app, b.rules.enemyPair ? 0x62 : target + 0x5e, target);
    else setBattleCamera(app, monsterSize(app, target) + 0x61, target);
}

// _btlact_attack_init (10777-10822, 10860-10945): where an attacker steps to - the formation table
// (kBattlePosition, PTR_DAT_000c50cc: rows of 12 (x, z)): a member's blow at monster t the formation's
// row, entry 3 + (t - 2) (the pair's 6 + 2(t - 2), member 1 7 + 2(t - 2)); a monster's at member t row
// 0 (with the party's pair row 1), entry 3 + t (an enemy pair's 6 + 2t, its second 7 + 2t), z - 10 for
// a size-3 monster and + 5 for size 2 (the first only). Against the pair a lone monster's x and z are
// both row 1 entry 3 + t's x (the code reads +0x3c twice)
bool attackSpot(const App& app, int user, int k, int target, cr::Vec3& out) {
    const App::Battle& b = app.battle;
    const int formation = std::clamp(b.formation, 0, 15);
    auto at = [](int row, int entry) { return cr::Vec3{float(cr::kBattlePosition[row][entry][0]), 0, float(cr::kBattlePosition[row][entry][1])}; };
    if (user < 2) {
        if (target < 2 || target > 4) return false;
        const int t = target - 2;
        out = !b.rules.pair ? at(formation, 3 + t) : at(formation, 6 + 2 * t + (k == 1 ? 1 : 0));
        return true;
    }
    if (target < 0 || target > 1) return false;
    const int row = b.rules.pair ? 1 : 0;
    if (k == 1) { out = at(row, 7 + 2 * target); return true; }
    if (b.rules.enemyPair) out = at(row, 6 + 2 * target);
    else if (b.rules.pair) out = at(1, 3 + target), out.z = out.x;
    else out = at(0, 3 + target);
    const int size = monsterSize(app, user);
    if (size == 3) out.z -= 10;
    else if (size == 2) out.z += 5;
    return true;
}

// ---- Battle effects (eff3d_*) ----
// eff.bin is an index of 100 (u32 offset, u32 size) entries, each a model package. An effect plays
// its first action once at a point (an actor's origin, or the node of its bone whose record user
// id the table 0xd37c0 names: 1101 the body, 1102 the head, 1003 the root, 1201.. the limbs) and
// is deleted at its end (eff3d_prc). Its materials (diffuse alpha 0 at rest) take their colour
// from the package action their Appearance's refGid names (by gid; segment 1, keyType 12 RGBA).
namespace effects {
constexpr short kNode[100] = {0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,
                              0,    0,    0,    0,    0,    0,    0,    1204, 1203, 1101, 1101, 1102, 1003, 1101, 0,
                              0,    1101, 1206, 0,    1101, 1101, 0,    0,    1101, 1102, 1101, 1101, 1102, 1101, 1101,
                              1102, 1101, 1101, 1102, 0,    1101, 1101, 1101, 0,    0,    0,    0,    0,    0,    1101,
                              1101, 1101, 1101, 1101, 1101, 1102, 1102, 1102, 0,    1102, 1102, 1102, 1101, 1101, 1101,
                              1101, 1101, 1101, 0,    0,    1101, 1101, 1101, 1101, 1101, 1101, 1101, 1101, 1101, 1101,
                              1101, 1101, 1101, 100,  100,  100,  200,  250,  300,  0};
// What the calcs show (btlcalc_*'s eff3d_set_btl ids)
constexpr int kHit = 0x18, kCritical = 0x19, kFall = 0x1a, kFixed = 0x1c, kSacrifice = 0x22, kGene = 0x23,
              kStatus = 0x24, kDrain = 0x25, kHeal = 0x2f, kRevive = 0x31, kCast = 0x15, kBuff = 0x35, kAnalyze = 0x36;
} // namespace effects
int effectNode(int id) { return id >= 0 && id < 100 ? effects::kNode[id] : 0; }

LoadedModel* effectModel(App& app, int id) {
    if (id < 0 || id >= 100) return nullptr;
    if (auto it = app.effectModels.find(id); it != app.effectModels.end()) return it->second.meshes.empty() ? nullptr : &it->second;
    // (eff.bin read first: a read that fails caches nothing, the next call tries again; an entry it can't make is kept empty)
    if (app.effBin.empty() && !cr::readFile(app.dataDir + "eff.bin", app.effBin)) return nullptr;
    LoadedModel& out = app.effectModels[id];
    auto u32 = [&](size_t p) {
        return p + 4 <= app.effBin.size() ? uint32_t(app.effBin[p]) | uint32_t(app.effBin[p + 1]) << 8 |
                                                 uint32_t(app.effBin[p + 2]) << 16 | uint32_t(app.effBin[p + 3]) << 24
                                           : 0u;
    };
    const uint32_t off = u32(size_t(id) * 8), size = u32(size_t(id) * 8 + 4);
    if (!size || size_t(off) + size > app.effBin.size()) return nullptr;
    const std::vector<uint8_t> part(app.effBin.begin() + off, app.effBin.begin() + off + size);
    cr::Model m;
    if (!cr::loadModelPackage(part, m)) return nullptr;
    // eff3d_set_with_pos (0x60c08) and _with_pos_and_ang (0x608c4), after read_mdl_mem: property bits 0
    // and 1 cleared - glColor colour 1 -, no alpha test (threshold 0), no depth writes (drawEffects),
    // draw order + 1000 - both alike in CR1 (Omega's angled one keeps the depth writes)
    for (cr::Material& mt : m.materials) mt.unlit = 1, mt.alphaThreshold = 0;
    for (const auto& img : m.textures) {
        cr::Image t = img;
        if (app.video.hdTextures) applyHd(app, t);
        out.textures.push_back(app.renderer.upload(t));
    }
    for (const auto& mesh : m.meshes) out.meshes.push_back(app.renderer.upload(mesh));
    out.packageActions = m.actions;
    out.materialTable = boundActionTable(m.actions);
    // Its motion: the action table's action for the transform tree - one segment a node, and not one
    // of its materials' (9 segments, only segment 1's colour and 6 / 8's texture offset and scale:
    // they can come first - 30 of Omega's effects - and with 9 nodes they'd fit) - else the first
    // that fits the skeleton (or its first nodes)
    auto materials = [](const cr::Action& a) {
        for (size_t k = 0; k < a.segments.size(); ++k)
            for (const cr::Track& t : a.segments[k])
                if (!(k == 1 && t.type == 12) && !((k == 6 || k == 8) && (t.type == 1 || t.type == 11))) return false;
        return true;
    };
    for (auto& a : m.actions)
        if (out.actions.empty() && !materials(a) && a.segments.size() == m.skeleton.nodes.size() && !a.segments.empty())
            out.actions.push_back(a);
    for (auto& a : m.actions)
        if (out.actions.empty() && a.segments.size() == m.skeleton.nodes.size() && !a.segments.empty()) out.actions.push_back(a);
    for (auto& a : m.actions)
        if (out.actions.empty() && !a.segments.empty() && a.segments.size() <= m.skeleton.nodes.size())
            out.actions.push_back(a);
    m.actions.clear();
    out.action = out.actions.empty() ? -1 : 0;
    out.cpu = std::move(m);
    return out.meshes.empty() ? nullptr : &out;
}

// btlcamera_getpos: the world position of an actor's bone by its record user id (0: the actor)
cr::Vec3 actorPoint(App& app, const App::Battle::Actor& a, int user) {
    LoadedModel& lm = app.battle.models[a.model];
    const cr::Model& m = lm.cpu;
    int node = -1;
    if (user > 0)
        for (const auto& t : m.records)
            if (t.user == user)
                for (const auto& [obj, n] : m.objectNodes)
                    if (obj == t.id) node = n;
    if (node < 0 || m.skeleton.nodes.empty()) return a.pos;
    const cr::Action* act = a.action >= 0 && a.action < int(lm.actions.size()) ? &lm.actions[size_t(a.action)] : nullptr;
    float loopStart, loopEnd;
    actorLoopRange(app, a, loopStart, loopEnd);
    poseWorld(m.skeleton, lm.actions, act, a.time, a.blend, lm.world, loopStart, loopEnd);
    if (node >= int(lm.world.size())) return a.pos;
    const float* w = lm.world[size_t(node)].m;
    const float c = std::cos(a.yaw), sn = std::sin(a.yaw);
    const float x = w[12] * a.scale, y = w[13] * a.scale, z = w[14] * a.scale;
    return {a.pos.x + c * x + sn * z, a.pos.y + y, a.pos.z - sn * x + c * z};
}

// eff3d_set_btl: effect `id` on fighter `fighter` (at its table node)
void spawnEffect(App& app, int id, int fighter) {
    App::Battle& b = app.battle;
    if (id < 0 || id >= 100 || b.effects.size() >= 32 || !effectModel(app, id)) return;
    const App::Battle::Actor* a = battleActor(app, fighter);
    if (!a) return;
    Effect e;
    e.id = id, e.pos = actorPoint(app, *a, effects::kNode[id]);
    // on a monster all but 22, 23 and 30 at its size class's scale (0xd387a: 100 100 100 200 250 300)
    const cr::Fighter& f = b.rules.f[size_t(std::clamp(fighter, 0, 4))];
    if (fighter > 1 && f.def && id != 22 && id != 23 && id != 30) {
        static const short kScale[6] = {100, 100, 100, 200, 250, 300};
        e.scale = float(kScale[std::clamp(f.def->size, 0, 5)]) / 100.0f;
    }
    b.effects.push_back(e);
}

// eff3d_set_with_pos into `list` (32 slots): its handle, 0 when none was free
int startEffect(App& app, std::vector<Effect>& list, int id, cr::Vec3 at, bool loop, float scale, float yaw) {
    if (id < 0 || id >= 100 || list.size() >= 32 || !effectModel(app, id)) return 0;
    if (&list == &app.fieldEffects) ++app.fieldEffectCount[size_t(id)];
    Effect e;
    e.id = id, e.pos = at, e.loop = loop, e.scale = scale, e.yaw = yaw, e.handle = ++app.effectHandles;
    list.push_back(e);
    return e.handle;
}

void spawnEffectAt(App& app, int id, cr::Vec3 at) { startEffect(app, app.battle.effects, id, at, false, 1.0f, 0.0f); }
// eff3d_set_btl / eff3d_set_with_pos, then the model's +0x56f cleared: the effect keeps its own angles instead of
// facing the camera - 2.2.0's _btlact_430_init 0x59 (decomp 70178), _btlact_430's 0x5a (70230), _btlact_434_init's
// 0x1e (75138), _btlact_435's 0x21 (75307)
void keepEffectAngles(App& app, size_t before) {
    if (app.battle.effects.size() > before) app.battle.effects.back().keepAngles = true;
}

void stopEffect(std::vector<Effect>& list, int handle) { // eff3d_delete
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Effect& e) { return handle && e.handle == handle; }), list.end());
}

void stepEffects(App& app, std::vector<Effect>& list) { // eff3d_prc: each ends with its action (a loop starts again)
    for (auto& e : list) {
        e.time += 1;
        auto it = app.effectModels.find(e.id);
        const float dur = it == app.effectModels.end() || it->second.actions.empty() ? 30 : it->second.actions[0].duration;
        if (e.loop && e.time >= std::max(dur, 1.0f)) e.time = std::fmod(e.time, std::max(dur, 1.0f));
    }
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Effect& e) {
                                  auto it = app.effectModels.find(e.id);
                                  const float dur = it == app.effectModels.end() || it->second.actions.empty()
                                                        ? 30
                                                        : it->second.actions[0].duration;
                                  return !e.loop && e.time >= std::max(dur, 1.0f);
                              }),
               list.end());
}
void stepEffects(App& app) { stepEffects(app, app.battle.effects); }

// An effect material's action (its refGid): segment 1 the colour, 6 texture unit 0's transform, 8
// unit 1's (keyType 1 the offset, 11 the scale; segment 8 only on two-unit materials). The refGid is
// an action's gid in the bound table, not its place (_mceFigure_bindAction -> _mceActionTable_findAction:
// action +0x28 == refGid); none there, the Appearance has no action and keeps its own colours
const cr::Action* effectMaterialAction(const LoadedModel& lm, const cr::Material* mt) {
    const int64_t g = mt ? int64_t(int32_t(mt->refGid)) : -1;
    if (g < 0) return nullptr;
    for (const cr::Action& a : lm.packageActions)
        if (a.table == lm.materialTable && int64_t(a.gid) == g) return &a;
    return nullptr;
}

// A texture unit's motion at `time`: uv * scale + shift (false: it has none)
bool effectUvMotion(const LoadedModel& lm, const cr::Material* mt, float time, float shift[2], float scale[2], int unit) {
    const cr::Action* ma = effectMaterialAction(lm, mt);
    const size_t seg = unit == 0 ? 6 : 8;
    bool moves = false;
    if (ma && ma->segments.size() > seg)
        for (const cr::Track& t : ma->segments[seg]) {
            float v[4] = {};
            if (t.comps != 3 || !cr::evaluateTrack(t, std::min(time, ma->duration), v)) continue;
            if (t.type == 1) shift[0] = v[0], shift[1] = v[1], moves = true;
            if (t.type == 11) scale[0] = v[0], scale[1] = v[1], moves = true;
        }
    return moves;
}

// Texture unit 1 of a mesh (its material's second texture), and where it samples: uv2 maps the
// coordinates the mesh holds - unit 0's, moved - to unit 1's (uv * xy + zw). Null: none
const cr::Texture* secondUnit(const LoadedModel& lm, size_t mesh, const cr::Material* mt, float time, float uv2[4]) {
    const cr::Model& m = lm.cpu;
    if (!mt || mt->textureRef2 < 0 || mesh >= m.meshes.size()) return nullptr;
    const int t = m.meshes[mesh].texture2;
    if (t < 0 || t >= int(lm.textures.size())) return nullptr;
    float o0[2] = {0, 0}, s0[2] = {1, 1}, o1[2] = {0, 0}, s1[2] = {1, 1};
    if (time >= 0) effectUvMotion(lm, mt, time, o0, s0, 0), effectUvMotion(lm, mt, time, o1, s1, 1);
    for (int k = 0; k < 2; ++k) {
        const float r = s1[k] / (std::fabs(s0[k]) > 1e-6f ? s0[k] : 1.0f);
        uv2[k] = r, uv2[2 + k] = o1[k] - o0[k] * r;
    }
    return &lm.textures[size_t(t)];
}

// Effects face the camera: mdl_put turns every model eff3d placed (flag 0x837) about Y to the
// camera's heading, atan2(eye - target) in x and z, each frame - so a sun is seen from the front
// whichever way the shot looks (their quads are culled from behind). Battles draw through mdl_put
// too, with the battle camera (Calc_ev / Calc_cv: gac +0xcc / +0xd8), so theirs turn the same way.
void drawEffects(App& app, const std::vector<Effect>& list, const cr::Mat4& vp, const cr::Vec3* eye, const cr::Vec3* target) {
    static const bool noScroll = SDL_getenv("CR_NO_UV_SCROLL") != nullptr; // tests: before / after
    for (const Effect& e : list) {
        LoadedModel* found = effectModel(app, e.id);
        auto it = app.effectModels.find(e.id);
        if (!found || it == app.effectModels.end()) continue;
        LoadedModel& lm = it->second;
        const cr::Model& m = lm.cpu;
        auto matOf = [&](size_t i) -> const cr::Material* {
            const int ap = i < m.meshes.size() ? m.meshes[i].appearance : -1;
            return ap >= 0 && ap < int(m.materials.size()) ? &m.materials[size_t(ap)] : nullptr;
        };
        auto materialAction = [&](const cr::Material* mt) { return effectMaterialAction(lm, mt); };
        auto uvMotion = [&](const cr::Material* mt, float shift[2], float scale[2]) {
            return effectUvMotion(lm, mt, e.time, shift, scale);
        };
        if (lm.meshes.size() == m.meshes.size()) {
            const bool posed = !m.skeleton.nodes.empty();
            if (posed) cr::computeWorld(m.skeleton, lm.actions.empty() ? nullptr : &lm.actions[0], e.time, lm.world);
            static const std::vector<cr::Mat4> kUnposed;
            const std::vector<cr::Mat4>& pose = posed ? lm.world : kUnposed; // (bound once: no copy a mesh)
            for (size_t i = 0; i < m.meshes.size(); ++i) {
                float shift[2] = {0, 0}, scale[2] = {1, 1};
                const bool moves = !noScroll && uvMotion(matOf(i), shift, scale);
                if (!posed && !moves) continue;
                cr::skinMesh(m, m.meshes[i], pose, lm.skinned);
                if (moves) { // the texture scrolls (uv * scale + offset)
                    lm.uvScratch = m.meshes[i].uvs;
                    for (size_t k = 0; k + 1 < lm.uvScratch.size(); k += 2) {
                        lm.uvScratch[k] = lm.uvScratch[k] * scale[0] + shift[0];
                        lm.uvScratch[k + 1] = lm.uvScratch[k + 1] * scale[1] + shift[1];
                    }
                }
                app.renderer.updatePositions(lm.meshes[i], lm.skinned, moves ? lm.uvScratch : m.meshes[i].uvs, m.meshes[i].colors);
            }
        }
        // scaled, turned (Euler XYZ, mdl_put: R = Rz Ry Rx), at its point
        // (a battle's effects face the camera - not those whose +0x56f was cleared; a field's only those FrmPlayEff flagged)
        const bool face = eye && target && ((&list == &app.battle.effects && !e.keepAngles) || e.faceCamera);
        const float yaw = face ? std::atan2(eye->x - target->x, eye->z - target->z) : e.yaw;
        const float cx = std::cos(e.pitch), sx = std::sin(e.pitch), cy = std::cos(yaw), sy = std::sin(yaw);
        const float cz = std::cos(e.roll), sz = std::sin(e.roll), k = e.scale;
        cr::Mat4 world;
        world.m[0] = cy * cz * k, world.m[1] = cy * sz * k, world.m[2] = -sy * k;
        world.m[4] = (sx * sy * cz - cx * sz) * k, world.m[5] = (sx * sy * sz + cx * cz) * k, world.m[6] = sx * cy * k;
        world.m[8] = (cx * sy * cz + sx * sz) * k, world.m[9] = (cx * sy * sz - sx * cz) * k, world.m[10] = cx * cy * k;
        world.m[12] = e.pos.x, world.m[13] = e.pos.y, world.m[14] = e.pos.z;
        cr::Mat4 mvp = vp * world;
        // (eff3d_set_with_pos / _and_ang 61228-61234, 61323-61330: in a battle (G+0x2c0 bit 0x20) every material gets
        // property 0x80 and polygon offset (1.1, -400) - glPolygonOffset on 2.2.0's 16-bit depth (1238): 400 / 65535 of
        // the window's depth nearer, so a spark at a body node sits over its surface. Here as the clip z pulled by
        // 2 x that x w (GL's -1..1 depth); the slope factor left out)
        if (&list == &app.battle.effects) {
            cr::Mat4 pull;
            pull.m[14] = -2.0f * 400.0f / 65535.0f;
            mvp = pull * mvp;
        }
        // drawn last, depth tested but not written (draw order + 1000, eff3d_set_with_pos_and_ang)
        std::vector<size_t> order(lm.meshes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) {
            const cr::Material *a = matOf(x), *c = matOf(y);
            return (a ? a->drawOrder : 0) < (c ? c->drawOrder : 0);
        });
        for (size_t i : order) {
            if (i < m.meshes.size() && !m.meshes[i].visible) continue;
            const cr::Material* base = matOf(i);
            if (!base) continue;
            cr::Material mat = *base;
            if (const cr::Action* ma = materialAction(base); ma && ma->segments.size() > 1) // the colour track
                for (const cr::Track& t : ma->segments[1]) {
                    float v[4] = {1, 1, 1, 1};
                    if (t.type == 12 && t.comps == 4 && cr::evaluateTrack(t, std::min(e.time, ma->duration), v))
                        for (int k = 0; k < 4; ++k) mat.diffuse[k] = std::clamp(v[k], 0.0f, 1.0f);
                }
            if (mat.diffuse[3] <= 0.004f && mat.blended()) continue;
            mat.properties &= ~16u; // no depth writes
            const cr::GpuMesh& mesh = lm.meshes[i];
            const cr::Texture* tex = mesh.texture >= 0 && mesh.texture < int(lm.textures.size()) ? &lm.textures[size_t(mesh.texture)] : nullptr;
            float uv2[4];
            const cr::Texture* tex2 = secondUnit(lm, i, base, noScroll ? -1.0f : e.time, uv2);
            app.renderer.drawMesh(mesh, tex, mvp, mat, app.smoothFilter, tex2, uv2);
        }
    }
}
void drawEffects(App& app, const cr::Mat4& vp, const cr::Vec3& eye, const cr::Vec3& target) {
    drawEffects(app, app.battle.effects, vp, &eye, &target);
}

// read_btlcpl / btl_prty_init: the stage (kBattleStageFile), the pair at formation 0's first two
// places facing the enemies, the group's monsters at their formation's places; then the battle
// music (__bgmgo: var 58 when it names a track, else 8)
// ---- The battles' talks (_chk_karaok_*, EvrStart 2) ----
//
// In a battle the event script (PrcEvnt) runs only while flag 0xfff is set, and the battle waits
// meanwhile (btl_main's states check it); the HUD gives way to the portraits and the message
// box. Two kinds: an event battle's own script, waiting after its Battle, goes on when one of the
// story bosses' moments comes (by group and route, below) until it clears the flag; and in other
// battles the area's EvrStart 2 - the tutorials, keyed by var 1 - starts the first time each
// thing happens (flags 0xff1.. mark them seen), the battle's script ending with the flag.
namespace battletalk {
constexpr int kAnyRoute = -1;
struct Moment { int route, group, when, arg, seen; }; // when: 0 a round, 1 HP <= max / arg, 2 the 0x104 case
// _chk_karaok_frist: at the start
constexpr Moment kFirst[] = {{2, 0x156, 0, 0, -1}, {kAnyRoute, 0x164, 0, 0, -1}, {kAnyRoute, 0x165, 0, 0, -1},
                             {kAnyRoute, 0x166, 0, 0, -1}, {kAnyRoute, 0x167, 0, 0, -1}};
// _chk_karaok_end: as the last enemy falls
constexpr Moment kEnd[] = {{0, 0x154, 0, 0, -1}, {0, 0x158, 0, 0, -1}, {0, 0x160, 0, 0, -1}, {1, 0x155, 0, 0, -1},
                           {1, 0x11b, 0, 0, -1}, {1, 0x159, 0, 0, -1}, {1, 0x161, 0, 0, -1}, {2, 0x162, 0, 0, -1},
                           {3, 0x157, 0, 0, -1}, {3, 0x15b, 0, 0, -1}, {3, 0x163, 0, 0, -1}};
// _chk_karaok_between: after a round - its number (when 0), or enemy 2's HP at most its most / arg
// (when 1) while flag `seen` is clear
constexpr Moment kBetween[] = {
    {0, 0x104, 2, 3, 0x4d0},  {0, 0x173, 0, 3, -1},      {0, 0xad, 0, 2, -1},       {0, 0x105, 0, 3, -1},
    {0, 0x154, 0, 3, -1},     {0, 0x158, 0, 2, -1},      {0, 0x160, 1, 2, 0x4d7},   {0, 0x170, 1, 2, 0x4d9},
    {1, 0x118, 0, 3, -1},     {1, 0x119, 0, 3, -1},      {1, 0x159, 0, 2, -1},      {1, 0x161, 1, 2, 0x665},
    {1, 0x170, 1, 2, 0x667},  {2, 0x178, 0, 2, -1},      {2, 300, 0, 3, -1},        {2, 0x176, 0, 3, -1},
    {2, 0x156, 1, 5, 0x7f3},  {2, 0x17a, 0, 3, 0x7f4},   {2, 0x15e, 0, 5, 0x7f5},   {2, 0x162, 1, 2, 0x7f6},
    {2, 0x170, 1, 2, 0x7f8},  {3, 0x140, 0, 3, -1},      {3, 0x177, 0, 1, -1},      {3, 0x15b, 0, 2, -1},
    {3, 0x163, 1, 2, 0x985},  {3, 0x170, 1, 2, 0x987},   {kAnyRoute, 0x164, 1, 2, 0x4db},
    {kAnyRoute, 0x165, 1, 2, 0x4dd}, {kAnyRoute, 0x166, 1, 2, 0x4df}, {kAnyRoute, 0x167, 1, 2, 0x4e1}};
// _chk_karaok_dmg_hp: until flag `seen` is set nobody falls in these
constexpr Moment kKeepAlive[] = {
    {0, 0x104, 0, 0, 0x4d0}, {0, 0x173, 0, 0, 0x4d1}, {0, 0xad, 0, 0, 0x4a9},  {0, 0x105, 0, 0, 0x4d2},
    {0, 0x154, 0, 0, 0x4d3}, {0, 0x158, 0, 0, 0x4d5}, {0, 0x160, 0, 0, 0x4d7}, {0, 0x170, 0, 0, 0x4d9},
    {1, 0x118, 0, 0, 0x65f}, {1, 0x119, 0, 0, 0x660}, {1, 0x159, 0, 0, 0x663}, {1, 0x161, 0, 0, 0x665},
    {1, 0x170, 0, 0, 0x667}, {2, 0x178, 0, 0, 0x7ef}, {2, 300, 0, 0, 0x7f0},   {2, 0x176, 0, 0, 0x7f1},
    {2, 0x156, 0, 0, 0x7f3}, {2, 0x17a, 0, 0, 0x7f4}, {2, 0x15e, 0, 0, 0x7f5}, {2, 0x162, 0, 0, 0x7f6},
    {2, 0x170, 0, 0, 0x7f8}, {3, 0x140, 0, 0, 0x97f}, {3, 0x177, 0, 0, 0x980}, {3, 0x15b, 0, 0, 0x983},
    {3, 0x163, 0, 0, 0x985}, {3, 0x170, 0, 0, 0x987}, {kAnyRoute, 0x164, 0, 0, 0x4db},
    {kAnyRoute, 0x165, 0, 0, 0x4dd}, {kAnyRoute, 0x166, 0, 0, 0x4df}, {kAnyRoute, 0x167, 0, 0, 0x4e1}};

int route(const App& app) { return std::clamp(app.playerChar / 2, 0, 3); } // G+0xc18
bool on(const App& app) { return app.battle.active && app.game.flag(kFlag); }
template <size_t N> bool meets(const App& app, const Moment (&list)[N], const std::function<bool(const Moment&)>& more) {
    const App::Battle& b = app.battle;
    if (!b.eventBattle) return false;
    for (const Moment& m : list)
        if ((m.route == kAnyRoute || m.route == route(app)) && m.group == b.start.group && more(m)) return true;
    return false;
}
void open(App& app) { app.game.setFlag(kFlag, true); } // (__menub_karaok_on)

// The scripted rules of this battle, as they stand now (chk_karaok_dmg_hp, btlcalc_status_prc)
void rules(App& app) {
    App::Battle& b = app.battle;
    cr::BattleRules& r = b.rules;
    r.keepAlive = meets(app, kKeepAlive, [&](const Moment& m) { return !app.game.flag(m.seen); });
    r.regenFull = {};
    if (!b.eventBattle) return;
    const int g = b.start.group, rt = route(app);
    for (int i = 2; i < 5; ++i) // enemies: whole again each round until their moment
        r.regenFull[size_t(i)] = (rt == 0 && g == 0x104 && !app.game.flag(0x4d0) && !r.lateAttack) ||
                                 (rt == 2 && i == 2 && g == 0x17a && !app.game.flag(0x7f4)) ||
                                 (rt == 2 && i == 2 && g == 0x15e && !app.game.flag(0x7f5));
}

// btl_main 300 -> 400: the battle's first moment, else the first battle's tutorial (0xff1)
void first(App& app) {
    if (meets(app, kFirst, [](const Moment&) { return true; })) open(app);
    else if (tutorial(app, 0xff1)) setBattleCamera(app, app.battle.formation + 0xc, 0); // (6413-6417: the menu's camera with it)
}
// btl_main 899: a round over and everyone standing
void between(App& app) {
    const cr::BattleRules& r = app.battle.rules;
    const cr::Fighter& e = r.f[2];
    if (meets(app, kBetween, [&](const Moment& m) {
            if (m.when == 2) // 0x104: the third round, then the pair attack landing after it
                return r.round == 3 || (r.round > 3 && r.lateAttack && !app.game.flag(m.seen));
            if (m.seen >= 0 && app.game.flag(m.seen)) return false;
            if (m.when == 0) return r.round == m.arg;
            return e.hp <= e.hpMax / m.arg;
        }))
        open(app);
}
// btlord_chk 2: the enemies are down - a last word first? (btl_main 8000 waits for it)
bool end(App& app) {
    if (!meets(app, kEnd, [](const Moment&) { return true; })) return false;
    open(app);
    return true;
}
// EvrStart 2 with var 1 = `key` (0xff1 the first battle, 0xff2 the Break, 0xff3..0xff5 an element
// taken / a status / a gene learned, 0xfa8 / 0xfa9 the Genes / Defend commands), once each: not
// while a script runs (an event battle's waits) or a talk is on
bool tutorial(App& app, int key) {
    if (!app.battle.active || app.game.flag(kFlag) || app.game.flag(key) || app.runner.running() || app.testNoTutorials)
        return false;
    const uint32_t at = app.events.returnEntry(2);
    if (!at || !app.runner.startAt(app.events, at, 0, app.game, app.area, app.mapNumber)) return false;
    app.runnerWhat = "battle tutorial";
    app.game.vars[1] = key;
    open(app);
    app.runner.setGate(kFlag);
    return true;
}
// A battle frame with the talk on: the script's step (its pages, portraits and pictures), the
// battle held. Once the script clears the flag an event battle's waits again; another ends.
void step(App& app) {
    if (!app.runner.running()) { app.game.setFlag(kFlag, false); return; }
    stepEvents(app);
    if (app.game.flag(kFlag)) return;
    if (!app.battle.eventBattle) app.runner.stop();
}
} // namespace battletalk

// btl_main 0's FUN_0000bcc4 (2.2.0 0xbcc4): the sound a battle opens with, by its group (__effgo) -
// 0x18 for groups 9-10, 0x2a-0x2b, 0x48-0x49, 0x7a-0x7b, 0xac-0xad, 0x154-0x163, 0x168-0x16f and 0x179;
// 0x19 for 0x104-0x106, 0x118-0x11b, 0x12c-0x12e, 0x140-0x142, 0x170, 0x173, 0x176, 0x178; 0x1a for
// 0x164-0x167; else 0x17 (Omega's table, its sounds 0xa8..0xab)
int battleInSound(int g) {
    for (int base : {9, 0x2a, 0x48, 0x7a, 0xac})
        if (g == base || g == base + 1) return 0x18;
    if ((g >= 0x154 && g <= 0x163) || (g >= 0x168 && g <= 0x16f) || g == 0x179) return 0x18;
    if ((g >= 0x104 && g <= 0x106) || (g >= 0x118 && g <= 0x11b) || (g >= 0x12c && g <= 0x12e) || (g >= 0x140 && g <= 0x142) ||
        g == 0x170 || g == 0x173 || g == 0x176 || g == 0x178)
        return 0x19;
    if (g >= 0x164 && g <= 0x167) return 0x1a;
    return 0x17;
}

void startBattle(App& app, const cr::BattleStart& start, int flags) {
    app.renderer.resetHistory(); // a cut: the upscaler starts over
    App::Battle& b = app.battle;
    const std::array<int, 3> ids = app.battleData.group(start.group);
    if (!app.battleData.loaded() || !ids[0] || start.stage < 0 || start.stage >= cr::kNumBattleStages) {
        app.unsupported.push_back("battle " + std::to_string(start.group) + " on map " + std::to_string(app.mapNumber));
        return;
    }
    app.sound.stopDialogueVoices();
    app.voiceQueue.clear();
    app.voiceHold = false;
    app.game.setFlag(0xffe, false); // (btl_main 0, 6272-6273: the defeat's and the scripted early end's flags cleared)
    app.game.setFlag(0xffd, false);
    b.active = true;
    b.start = start;
    b.flags = flags;
    b.eventBattle = false;
    b.breakFx = {};
    app.runner.setGate(battletalk::kFlag); // PrcEvnt in battle mode
    // CRView::prc's encounter frame (2.2.0 decomp 932-933): one get_random(2), then SetFade(white, 255,
    // 255, 1 ms) - solid white at once; btl_main 0 -> 10 -> 100 -> 199 -> 200 run under it, and 200
    // starts the fade in (SetFade(white, 255, 0, 1000 ms): the Intro phase, kIntroWhite steps on)
    app.rng.get(2);
    app.fadeGrey = 1, app.fadeFrom = 1, app.fadeTo = 1, app.fadeFrames = 20, app.fadeT = 0;
    b.frames = 0;
    b.clock = 0;
    b.formation = std::max(0, app.battleData.formation(ids));
    b.actors.clear();
    b.phase = App::Battle::Intro;
    b.phaseFrames = 0;
    b.introStep = 300;
    b.roundFirst = false;
    b.steps = 0;
    b.menu = App::Battle::Top;
    b.cursor = 0, b.topCursor = 0, b.cmdCursor[0] = b.cmdCursor[1] = 0; // (__menub_mainSet)
    b.member = 0;
    b.view = {};
    b.page = 0, b.viewState = 0, b.slide = battleSlideDistance(app), b.slideHold = 0, b.menuGone = 100, b.roundWait = false;
    b.turnOn = false, b.pairHeld = false;
    b.handover = 0, b.breakDue = false, b.tutorialDue = 0;
    for (App::Battle::Popup& p : b.popups) p = App::Battle::Popup();
    b.hudSlide = 0;
    b.banner.clear();
    b.bannerFrames = 0;
    b.bannerShown.clear();
    b.notices.clear();
    b.levelled.clear();
    b.settled = false;
    b.exit = 0;
    b.quake = {};
    b.voiceRng = uint32_t(SDL_GetTicks()) | 1u;
    for (int& v : b.voiceVariant) { b.voiceRng = b.voiceRng * 1103515245u + 12345u; v = int((b.voiceRng >> 16) % 3); } // reset_variants
    for (bool& c : b.commandSaid) c = false;
    b.voiceRound = -1;
    b.flash = {};
    b.stageAction = 0;
    b.breakPop = 0;
    b.gaugeShown = 0;
    b.cam = -1, b.camLive = false, b.camHeld = false, b.camEase = 1, b.camHold = 25;
    loadModelFile(app, cr::kBattleStageFile[start.stage], b.stage, false);
    readMdlHdRules(b.stage, cr::kBattleStageFile[start.stage], start.stage); // (btl_main 100: read_mdl_hd)
    auto add = [&](int modelId, const short* place, float yaw, int fighter) -> App::Battle::Actor& {
        App::Battle::Actor a;
        a.modelId = modelId;
        a.model = cr::kBattleModelFile[modelId];
        if (!b.models.count(a.model)) loadModelFile(app, a.model, b.models[a.model], true), readMdl2Rules(b.models[a.model]); // (read_mdl2)
        if (fighter >= 0 && fighter < 5) battleSlotsLoaded(b.models[a.model], modelId, fighter < 2, false);
        a.pos = a.home = {float(place[0]), 0.0f, float(place[1])};
        // (read_btlcpl 5814-5832: m102 / m103 (models 9, 10) and m216a..c (0x3a..0x3c) 20 nearer the pair, m217a..c
        // (0x3d..0x3f) 30)
        if (fighter >= 2) a.pos.z = a.home.z += modelId == 9 || modelId == 10 || (modelId >= 0x3a && modelId <= 0x3c) ? 20.0f
                                                 : modelId >= 0x3d && modelId <= 0x3f                                  ? 30.0f
                                                                                                                       : 0.0f;
        a.yaw = a.homeYaw = a.wantYaw = yaw; // (+0x558 = 15: btl_main 100, read_btlcpl)
        a.fighter = fighter;
        b.actors.push_back(a);
        playSlot(app, b.actors.back(), btlui::kSlotIdle);
        return b.actors.back();
    };
    // The rules: the pair from the party, the monsters grown to their level
    const int route = std::clamp(app.playerChar / 2, 0, 3);
    cr::BattleRules& rules = b.rules;
    rules = cr::BattleRules();
    rules.useRandom(&app.rng); // the one stream, as the original's
    rules.strike = start.strike;
    // __menub_mainPrc / __menub_mainPut: Escape is dimmed and refused while a script runs (gac+0x2c0
    // bit 0 - a scene's battle); the opcode's flags byte (gac+0x354c6) is never read
    rules.escapeBlocked = app.runner.running();
    rules.formation = b.formation; // (btlord_enemy_rand: the enemy pair only in formation 2)
    (void)flags;
    rules.setupParty(app.game, app.itemTable, route);
    // Options' cheats (the port's): the rules' own - the party's HP and MP kept, one-hit kills, EXP scaled
    rules.cheatHp = app.cheats.hp, rules.cheatMp = app.cheats.mp, rules.cheatOneHit = app.cheats.oneHit;
    rules.expScale = std::max(1, app.cheats.exp);
    rules.cheatBreak = app.cheats.fullBreak;
    if (app.cheats.fullBreak) rules.breakStarted = true, rules.breakTarget = rules.breakGauge = 8; // (full from the start)
    if (app.cheats.mp)
        for (int k = 0; k < 2; ++k) rules.f[size_t(k)].mp = rules.f[size_t(k)].mpMax; // (Infinite MP: from a full bar)
    // btl_enemy_init_lv: a monster without a level of its own takes the route's World Select band
    // (prty+0xc10[pair], 0..9: levels band x 10 + 1..10, kept near the pair's)
    const int worldBand = app.game.bands[size_t(route)];
    rules.setupSpecial(app.game, app.itemTable, start.group, route); // the story battles' line-ups
    rules.setupEnemies(app.battleData, ids, worldBand);
    for (int k = 0; k < 2; ++k) // Uty_Btl_ParamUp01 / 02 called before this battle began
        if (app.paramUp[k]) {
            for (int st = cr::kStatusAttackUp; st <= cr::kStatusLuckUp; ++st) rules.f[size_t(k)].status[st] = 6;
            app.paramUp[k] = false;
        }
    for (int k = 0; k < 2; ++k) { // the pair (or who fights): j001..j008
        if (!rules.f[size_t(k)].present) continue;
        const int c = rules.f[size_t(k)].character;
        App::Battle::Actor& a = add(c, cr::kBattlePosition[0][k], 3.14159265f, k);
        // (MuStr_GetCharNameId 49111: c + 0x1d - character 7 as Shea, 0x2f, under MuCom_GetManaSheaCheck: flag 0x996 on
        // the fourth pair or flag 0x997; btl_prty_init's +0xaa likewise, 5651-5679)
        const bool shea = c == 7 && ((app.game.flag(0x996) && route == 3) || app.game.flag(0x997));
        a.name = sysText(app, 58000 + (shea ? 0x2f : 0x1d + c)); // the name plates' character names
        a.level = rules.f[size_t(k)].level;
    }
    for (int k = 0; k < 3; ++k) {
        const cr::MonsterDef* m = app.battleData.monster(ids[size_t(k)]);
        if (!m || m->model >= cr::kNumBattleModels || !rules.f[size_t(2 + k)].present) continue;
        App::Battle::Actor& a = add(m->model, cr::kBattlePosition[b.formation][k], 0.0f, 2 + k);
        a.enemy = true;
        a.monster = m->id;
        a.level = rules.f[size_t(2 + k)].level;
        a.hp = a.hpMax = uint32_t(rules.f[size_t(2 + k)].hpMax);
        // (read_btlcpl 5770-5781: ids 71..73 (Mana as a foe) as id + 2 - Shea - under the same flags)
        const bool sheaFoe = m->id >= 71 && m->id <= 73 && ((app.game.flag(0x996) && route == 3) || app.game.flag(0x997));
        a.name = sysText(app, 53000 + (sheaFoe ? m->id + 2 : m->id - 1)); // font block 2: monster names
        // read_btlcpl (0xceec-0xcf14): slot 0's frame get_random(btlanm_get_max_frm(slot 0)) - the
        // monsters' idles out of step
        a.time = float(app.rng.get(int(actorDuration(app, a) - 1.0f)));
    }
    for (int i = 0; i < 5; ++i) {
        b.shownHp[i] = rules.f[size_t(i)].hp;
        b.shownMp[i] = rules.f[size_t(i)].mp;
        if (i < 2) b.rollHp[i] = 0, b.rollMp[i] = 0; // (btlpcparam_prty_init, 2.2.0 decomp 29859 / 29868: shown +0x60 /
                                                     // +0x68 from 0 - the rows count up under the opening white)
    }
    setBattleCamera(app, std::max(0, b.formation - 2), -1); // (under the white; btl_main 200 sets it again)
    stepBattleCamera(app);
    // btl_main 0 (6271-6293), the frame after the encounter's (stepBattle's first): FUN_0000bcc4(group) - the battle's
    // opening sound (__effgo) - and __bgmgo: var 58 under 29 names the battle's track; else the route's World Select band
    // (prty+0xc10[pair], the byte btl_enemy_init_lv levels the monsters by) picks 8, or 9 from band 5
    b.openSound = uint32_t(battleInSound(start.group));
    const auto v58 = app.game.vars.find(58);
    b.openTrack = v58 != app.game.vars.end() && v58->second >= 0 && v58->second < 29 ? v58->second : worldBand < 5 ? 8 : 9;
    app.revealHold = 0, app.bgmDueIn = 0; // (a load's wait and its music: the battle's now)
    app.dialogue.clear();
    ++app.battlesFought;
    SDL_Log("battle: group %d on stage %s (formation %d, %s)", start.group, cr::kBattleStageFile[start.stage],
            b.formation, start.strike == 1 ? "first strike" : start.strike == 2 ? "ambush" : "normal");
    updateTitle(app);
}

// What the battle leaves in the save (once): MP back to the party, and when they won the
// experience (levels) and the Oz
void settleBattle(App& app) {
    App::Battle& b = app.battle;
    if (b.settled || !b.active) return;
    b.settled = true;
    // MbResultSet: the boards from where the members were, the takings, the items grouped
    App::Battle::Result& rs = b.result;
    rs = App::Battle::Result();
    for (int k = 0; k < 2; ++k) {
        const cr::Fighter& x = b.rules.f[size_t(k)];
        if (!x.present || x.guest) continue;
        const cr::PartyMember& pm = app.game.party[size_t(x.character)];
        rs.character[k] = x.character, rs.level[k] = pm.level, rs.exp[k] = float(pm.exp), rs.hp0[k] = x.hp;
    }
    b.levelled = b.rules.applyRewards(app.game);
    int most = 0;
    for (int k = 0; k < 2; ++k) {
        if (rs.character[k] < 0) continue;
        const cr::PartyMember& pm = app.game.party[size_t(rs.character[k])];
        rs.levelTo[k] = pm.level, rs.expTo[k] = float(pm.exp), rs.levels[k] = pm.level - rs.level[k];
        rs.expStep[k] = (rs.expTo[k] - rs.exp[k]) / float((rs.levels[k] + 1) * 60);
        most = std::max(most, rs.levels[k]);
        if (rs.levels[k] > 0) rs.ups.push_back({k, rs.levels[k]});
    }
    rs.count = (most + 1) * 60;
    rs.expTotal = b.rules.expGained * (b.rules.doubleExp ? 2 : 1) * std::max(1, b.rules.expScale);
    rs.ozTotal = b.rules.ozGained * (b.rules.doubleOz ? 2 : 1);
    // (MbResultSet 58480-58527, DAT_000d2aea: the count ticks unless no HP bar refills and either every
    // member is level 100 or nothing - no EXP, no Oz - was earned)
    bool refill = false, all100 = true;
    for (int k = 0; k < 2; ++k)
        if (rs.character[k] >= 0) refill |= rs.hp0[k] != b.rules.f[size_t(k)].hpMax, all100 &= rs.level[k] == 100;
    rs.tick = refill || (!all100 && (rs.expTotal > 0 || rs.ozTotal > 0));
    rs.purseTo = app.game.oz;
    rs.shownPurse = float(std::max(0, rs.purseTo - (b.rules.outcome() == 2 ? rs.ozTotal : 0)));
    auto addItem = [&](int item) {
        for (auto& [it, n] : rs.items)
            if (it == item) { ++n; return; }
        rs.items.push_back({item, 1});
    };
    for (int item : b.rules.drops) addItem(item); // (a Steal Item catch and the abilities are in the bag already, unlisted)
}

// Back to the field: its music again, the encounter count restarted (fldencount_init), and the
// area's EvrStart 2 script (run after battles)
void endBattle(App& app, bool won, bool keepMusic) {
    app.renderer.resetHistory(); // a cut: the upscaler starts over
    app.sound.stopBattleLines(); // _btlvoice_stop_all
    App::Battle& b = app.battle;
    settleBattle(app);
    std::string names;
    for (const auto& a : b.actors)
        if (a.enemy) names += (names.empty() ? "" : ", ") + (a.name.empty() ? "monster " + std::to_string(a.monster) : a.name);
    unloadLoaded(app, b.stage);
    for (auto& [name, lm] : b.models) unloadLoaded(app, lm);
    b.models.clear();
    for (auto& [id, lm] : app.effectModels) unloadLoaded(app, lm);
    app.effectModels.clear();
    b.effects.clear();
    app.fieldEffects.clear();
    b.actors.clear();
    b.active = false;
    app.renderer.destroy(b.gameOver);
    b.lostTap = false;
    // (_btl_lose 5158: load flags 0x27, bit 3 clear - _fldread_prc returns before __bgmgo (37628-37630): the
    // defeat tune plays on until the Ark's script 0 plays its own)
    if (!keepMusic) { // fldread_prc's return from a battle (the load flag's bit 3): var 60 says what plays - 998 nothing
      // (the battle's music faded out at its end), under 29 that track, else the field's last request
      // (G+0x358e0, which __EvtBattle zeroes: a scene's battle without a var 60 gets track 0)
        // (fldread -1 the second field frame - FieldScene 1's onTerm the first: under the black, bgmDueIn)
        const auto v60 = app.game.vars.find(60);
        const int after = v60 != app.game.vars.end() ? v60->second : 999;
        app.bgmDue = after == 998 ? 1u << 29 : after >= 0 && after < 29 ? uint32_t(after) : uint32_t(app.bgmNo);
        app.bgmDueIn = 2;
    }
    cr::EncounterTable table;
    const bool have = cr::encounterTable(app.events, app.mapNumber, table);
    app.encounters.enterMap(have ? &table : nullptr);
    resetFieldNpcs(app); // (the field read back: load flags | 0xd, npc_read_setup, then npc_setup)
    app.lastEvent = (won ? "won against " : "ran from ") + names;
    // Back on the field (fldread_prc): an event battle's script goes on from its Battle; after any
    // other the room's entry script (EvrStart 5) runs again, as the field reloads
    app.runner.setGate(-1);
    app.game.setFlag(battletalk::kFlag, false);
    // FieldScene::onLoading's SetMask2(1): the field revealed out of the battle's black over 10 frames - once
    // fldread_prc's states are through (load flags | 0xd: -1, 10, 20, 30, 50, 60, 70, 9999 a frame each after FieldScene
    // 1's onTerm - its 1 the 9th field frame)
    app.fadeGrey = 0, app.fadeFrom = 1, app.fadeTo = 0, app.fadeFrames = 10, app.fadeT = 0;
    app.revealHold = 9;
    b.ending = false, b.endFrames = b.pendingExit = 0;
    if (b.eventBattle) {
        b.eventBattle = false;
    } else {
        app.runner.stop(); // (a battle tutorial cut short)
        app.pendingEntry = App::Entry::Room;
    }
    updateTitle(app);
}

void setBanner(App& app, const std::string& text, int frames) {
    app.battle.banner = text;
    app.battle.bannerFrames = text.empty() ? 0 : frames;
}

// ---- The commands (menub_mainPrc) ----


void battleMenu(App& app, App::Battle::Menu menu) {
    App::Battle& b = app.battle;
    b.menu = menu;
    ++b.page;
    b.cursor = 0;
    // the Vita's pad cursors (__menub_mainPrc): the first page's kept (DAT_81120298), the commands' cleared
    // as it comes in (state 1); a member's commands page on its own (DAT_8112029c + member)
    if (menu == App::Battle::Top) b.cursor = b.topCursor, b.cmdCursor[0] = b.cmdCursor[1] = 0;
    else if (menu == App::Battle::Commands) b.cursor = b.cmdCursor[b.rules.pair ? 0 : std::clamp(b.member, 0, 1)];
    b.pick = 0;
    b.listScroll.key = -1; // (a new list: settled on its focus - scrlist::ready)
    // the pages' own kept lines (the target prompt) go with them; a timed message stays until it runs out
    // or the next replaces it - 2.2.0's __menub_mainPrc (0x17920) writes slot 11 only for the escape question
    if (menu != App::Battle::Targets && b.bannerFrames > (1 << 19)) setBanner(app, "");
    // the camera: the field of battle for the first menu, the member (or the pair) choosing
    if (menu == App::Battle::Top || menu == App::Battle::EscapeAsk) setBattleCamera(app, b.formation + 12);
    else if (menu == App::Battle::Commands) {
        setBattleCamera(app, b.rules.pair ? 30 : 28 + b.member);
        btlvoice::command(app, b.rules.pair ? 0 : b.member); // __menub_mainPrc: the member's line
    }
}

// _btlord_make_select (2.2.0 0x32e40, 30124-30247): the targets page's table for the action's scope (+0x980)
// - 1 the user (in pair mode both), 2 / 3 the user's side, 4 / 5 the other side, 6 / 7 everyone - less the
// fallen and the fled (not for 0x6c / 0xe6, the revivals); each with its camera and group: a whole side's
// (3 / 5) one group, everyone (7) one group under the field's camera (formation + 0xc), in pair mode the
// pair's two plates one group under camera 0x1e; a member alone 0x1c + member, a monster 0x1d + slot (size
// 1) or 0x20 + size
void battleMakeSelect(App& app, const cr::BattleActionDef& a, int user) {
    App::Battle& b = app.battle;
    b.picks.clear(), b.pickCam.clear(), b.pickGroup.clear();
    const bool party = user < 2, pair = b.rules.pair;
    std::vector<int> list;
    auto side = [&](bool partySide) {
        for (int i = partySide ? 0 : 2; i < (partySide ? 2 : 5); ++i) list.push_back(i);
    };
    switch (a.scope) {
    case 1:
        if (party && pair) list = {0, 1};
        else list.push_back(user);
        break;
    case 2: case 3: side(party); break;
    case 4: case 5: side(!party); break;
    case 6: case 7: side(true), side(false); break;
    default: break;
    }
    const bool revive = a.id == 0x6c || a.id == 0xe6;
    for (int k : list) {
        const cr::Fighter& f = b.rules.f[size_t(k)];
        if (!f.present || ((f.gone || f.hp <= 0) && !revive)) continue;
        int cam = 0, group = 0;
        if (a.scope == 7) cam = b.formation + 0xc;
        else if (k > 1) {
            if (a.scope == 3 || a.scope == 5) cam = b.formation + 0x26, group = 2;
            else cam = monsterSize(app, k) == 1 ? k + 0x1d : monsterSize(app, k) + 0x20, group = k;
        } else if (a.scope == 3 || a.scope == 5) cam = 0x26 + (pair ? 1 : 0);
        else if (!pair) cam = k + 0x1c, group = k;
        else cam = 0x1e;
        b.picks.push_back(k), b.pickCam.push_back(cam), b.pickGroup.push_back(group);
    }
}

// The targets page's camera on its cursor's entry: cut to the first as the page comes (state 900:
// btlcamera_set(cam, fighter, 0)); moved by the cursor (0x385, 12572-12579), eased in by a half a frame
// (+0xfc / +0x100 = 2.0) and set held (btlcamera_set(.., 1): btlcamera_prc leaves the easing alone)
void battleTargetCamera(App& app, bool cursor) {
    App::Battle& b = app.battle;
    if (b.pick < 0 || b.pick >= int(b.picks.size()) || b.pickCam.size() != b.picks.size()) return;
    setBattleCamera(app, b.pickCam[size_t(b.pick)], b.picks[size_t(b.pick)], cursor);
    if (cursor) b.camEase = 2;
}

// 0x385's swipe (and the Vita's pad): the cursor to the next entry (or the one before) of another group,
// round the table (none when it is all one group)
void battleTargetStep(App& app, int dir) {
    App::Battle& b = app.battle;
    const int n = int(b.picks.size());
    if (n <= 0 || b.pickGroup.size() != b.picks.size()) return;
    const int from = std::clamp(b.pick, 0, n - 1), group = b.pickGroup[size_t(from)];
    for (int i = (from + dir + n) % n; i != from; i = (i + dir + n) % n)
        if (b.pickGroup[size_t(i)] != group) {
            b.pick = i;
            battleTargetCamera(app, true);
            return;
        }
}

// Every choice the targets page follows - an attack (0x66 case 1), a gene or an item from the lists (0xca /
// 0x12e) - goes to state 900 whatever the scope: the table, the first entry's camera, "Target: ..." (slot 11,
// 57066 + scope), then 0x385 waits for a tap on a plate (or the tap box) to confirm it
void battleOpenTargets(App& app, int action) {
    App::Battle& b = app.battle;
    const cr::BattleActionDef* a = app.battleActions.get(action);
    if (!a) return;
    battleMakeSelect(app, *a, b.rules.pair ? 0 : b.member);
    if (b.picks.empty()) { menuSound(app, se::kBuzzer); return; } // (the port's: no scope offers none)
    b.menu = App::Battle::Targets;
    ++b.page;
    b.pick = 0;
    b.targetAction = action;
    battleTargetCamera(app, false);
    setBanner(app, sysText(app, 57066 + a->scope), 1 << 20); // "Target: ..." while choosing
    menuSound(app, se::kChoose);
}

// _btlact_autoguard (10429-10483): a guarding fighter's slot-4 loop - a member's own guard, either member's in pair
// mode; a monster's only at size 1, or with the enemy pair formed either of fighters 2 / 3 (skill 153's, set at the
// round's start by btlord_enemy_rand 30668-30742) - true when it took the pose
bool autoguardPose(App& app, int k) {
    App::Battle& b = app.battle;
    const auto& f = b.rules.f;
    if (k < 0 || k > 4 || !f[size_t(k)].alive()) return false;
    bool on;
    if (k < 2) on = f[size_t(k)].guarding || (b.rules.pair && f[size_t(1 - k)].guarding);
    else if (b.rules.enemyPair && (k == 2 || k == 3)) on = f[2].guarding || f[3].guarding;
    else on = f[size_t(k)].guarding && monsterSize(app, k) == 1;
    App::Battle::Actor* a = on ? battleActor(app, k) : nullptr;
    if (!a) return false;
    if (a->slot != btlui::kSlotGuard) playSlot(app, *a, btlui::kSlotGuard);
    return true;
}

void battleStartRound(App& app) {
    App::Battle& b = app.battle;
    b.rules.beginRound(b.cmds, app.battleActions);
    app.sound.stopBattleLines(); // (__menub_mainPrc 0x270e, 11789: _btlvoice_stop_all - the last command's line cut)
    for (int k = 0; k < 2; ++k) // defending holds the guard pose through the round (one chosen just now: as its page has gone)
        if (b.rules.f[size_t(k)].guarding && !(b.guardDue & (1 << k)))
            if (App::Battle::Actor* a = battleActor(app, k)) playSlot(app, *a, btlui::kSlotGuard);
    for (int k = 2; k < 5; ++k) autoguardPose(app, k); // (skill 153 on a monster: btlord_enemy_rand's slot-4 loop)
    b.phase = App::Battle::Acting;
    b.phaseFrames = 0;
    b.turnOn = false;
    // btl_main 500 (decomp 6241-6262): the message queue's count (+0xadc) back to 0; the banner up stays -
    // 500 / 600 don't wait for it (only 799, between actions, does) and the first action's name replaces it
    b.notices.clear();
    b.roundFirst = true;
    b.roundWait = true; // (the menu goes first: __menub_mainPrc 0x270e, then btl_main 500 / 600)
}

// A command is set: the second member's turn (solo), else the round
void battleCommandDone(App& app) {
    App::Battle& b = app.battle;
    menuSound(app, se::kChoose);
    if (!b.rules.pair && b.member == 0 && b.rules.f[1].alive() && !b.rules.allyAuto) {
        b.member = 1;
        battleMenu(app, App::Battle::Commands);
        return;
    }
    battleStartRound(app);
}

// __menub_mainPrc 3: the pair's places for the round - in pair mode side by side (_btlinitpos'
// second row), solo back where they began (the first; the second member only standing)
void placePair(App& app, bool pair) {
    App::Battle& b = app.battle;
    for (int k = 0; k < 2; ++k)
        if (App::Battle::Actor* a = battleActor(app, k); a && (pair || k == 0 || b.rules.f[size_t(k)].alive())) {
            const short* place = cr::kBattlePosition[pair ? 1 : 0][k];
            a->pos = a->home = {float(place[0]), 0.0f, float(place[1])};
        }
}

// _mdl_set_act_motion(member, 0, 2): a standing member stands again (a Defend's guard undone)
void battleStand(App& app, int k) {
    if (app.battle.rules.f[size_t(k)].alive())
        if (App::Battle::Actor* a = battleActor(app, k)) playSlot(app, *a, btlui::kSlotIdle);
}

// 0x66 case 4 (12256-12290): Defend's guard loop (_mdl_set_act_motion_loop(.., 4, 2, loop start, end)) on
// the member (in pair mode both) once the commands page has slid out
void battleGuardDue(App& app) {
    App::Battle& b = app.battle;
    for (int k = 0; k < 2; ++k)
        if (b.guardDue & (1 << k))
            if (App::Battle::Actor* a = battleActor(app, k)) playSlot(app, *a, btlui::kSlotGuard);
    b.guardDue = 0;
}

void battleChooseTop(App& app, int i) {
    App::Battle& b = app.battle;
    b.topCursor = i; // (state 2: DAT_81120298 follows a tap or ○)
    b.cmds[0] = b.cmds[1] = cr::BattleCommand();
    b.pendingItem = b.pendingGene = 0;
    switch (i) {
    case 0: // Solo
        b.rules.pair = false;
        placePair(app, false);
        if (!b.rules.f[0].alive() && b.rules.allyAuto) { battleStartRound(app); break; } // only the guest stands
        b.member = b.rules.f[0].alive() ? 0 : 1;
        menuSound(app, se::kChoose);
        battleMenu(app, App::Battle::Commands);
        break;
    case 1: // Pair: both standing (not with a guest)
        if (!b.rules.f[0].alive() || !b.rules.f[1].alive() || b.rules.allyAuto) { menuSound(app, se::kBuzzer); break; }
        b.rules.pair = true;
        placePair(app, true);
        b.member = 0;
        menuSound(app, se::kChoose);
        battleMenu(app, App::Battle::Commands);
        break;
    case 2: // Escape: asked first (57015)
        if (b.rules.escapeBlocked) { menuSound(app, se::kBuzzer); break; }
        menuSound(app, se::kChoose);
        battleMenu(app, App::Battle::EscapeAsk);
        b.confirm = 0;
        break;
    default: // Options: state 3 slides the page out, then SetOptionMenu (12643) - stepMenuView opens it; the
        // karaok flag (+0x30) set as it is chosen sends the badge and the rows out until 0x3e9 sees it closed
        menuSound(app, se::kChoose);
        b.optionsDue = b.optionsOut = true;
        break;
    }
}

// The genes the member (in pair mode, either of the pair) can use, and the MP to pay with
std::vector<int> battleGeneList(const App& app) {
    const App::Battle& b = app.battle;
    std::vector<int> out = cr::usableAbilities(app.game, b.rules.f[size_t(b.rules.pair ? 0 : b.member)].character);
    if (b.rules.pair)
        for (int g : cr::usableAbilities(app.game, b.rules.f[1].character))
            if (std::find(out.begin(), out.end(), g) == out.end()) out.push_back(g);
    // (FUN_0001c0e4 13779-13800: in the order of the table at 0xc6db0, not by id)
    static const int kOrder[] = {108, 112, 110, 111, 102, 109, 92, 93, 94, 95, 96, 97, 89, 90, 91, 81, 83,
                                 87, 98, 99, 100, 101, 103, 86, 104, 85, 105, 106, 107, 82, 84, 88, 113};
    auto rank = [](int g) {
        const int* at = std::find(std::begin(kOrder), std::end(kOrder), g);
        return at == std::end(kOrder) ? 1000 + g : int(at - std::begin(kOrder));
    };
    std::stable_sort(out.begin(), out.end(), [&](int x, int y) { return rank(x) < rank(y); });
    return out;
}
int battleGeneMp(const App& app) { // __GetBtlGeneMp: the lower of the pair's
    const App::Battle& b = app.battle;
    return b.rules.pair ? std::min(b.rules.f[0].mp, b.rules.f[1].mp) : b.rules.f[size_t(b.member)].mp;
}
int geneMpCost(const App& app, int ability) { // skill 132 halves it
    const cr::BattleActionDef* a = app.battleActions.get(cr::geneAction(ability));
    return a ? app.battle.rules.geneCost(*a, app.battle.rules.pair ? 0 : app.battle.member) : 0;
}
bool battleGenesSilenced(const App& app) {
    const App::Battle& b = app.battle;
    if (b.rules.pair) return b.rules.f[0].status[cr::kStatusSilence] || b.rules.f[1].status[cr::kStatusSilence];
    return b.rules.f[size_t(b.member)].status[cr::kStatusSilence] > 0;
}

// A gene from the list (0xc9: _MuScrList_GetChoiceListNo): one the MP won't pay is -4 - SE 4 alone
// (__ScrListSelectSePlay), the list stays; else it is kept for the list's next opening (FUN_00055ce4(3)) and
// its targets page comes (0xca -> 900), whatever its scope
void battleChooseGene(App& app, int ability) {
    App::Battle& b = app.battle;
    const cr::BattleActionDef* a = app.battleActions.get(cr::geneAction(ability));
    if (!a) return;
    if (battleGeneMp(app) < geneMpCost(app, ability)) {
        menuSound(app, se::kBuzzer);
        return;
    }
    b.lastGene = ability;
    b.pendingGene = ability;
    cr::BattleCommand& c = b.cmds[b.rules.pair ? 0 : b.member];
    c = cr::BattleCommand();
    c.kind = cr::kCmdGene;
    c.action = a->id;
    battleOpenTargets(app, a->id);
}

// A list's page (0x66 case 2 / 3 -> 200 / 300: MuScrList_Start): its focus on the entry chosen from it last
// (FUN_00055d30: _MuScrList_SetListPosFromItemNo - the top when it isn't listed), settled there
void battleOpenList(App& app, App::Battle::Menu menu) {
    App::Battle& b = app.battle;
    b.menu = menu;
    ++b.page;
    const int last = menu == App::Battle::Genes ? b.lastGene : b.lastItem;
    const auto at = std::find(b.picks.begin(), b.picks.end(), last);
    b.pick = at == b.picks.end() ? 0 : int(at - b.picks.begin());
    b.listScroll.key = -1; // (settled there: scrlist::ready)
}

void battleChooseCommand(App& app, int i) {
    App::Battle& b = app.battle;
    b.cmdCursor[b.rules.pair ? 0 : std::clamp(b.member, 0, 1)] = i; // (0x65: DAT_8112029c + member follows a tap or ○)
    cr::BattleCommand& c = b.cmds[b.rules.pair ? 0 : b.member];
    c = cr::BattleCommand();
    b.pendingItem = 0;
    switch (i) {
    case 0: battleOpenTargets(app, b.rules.attackAction(b.member)); break;
    case 1: // Genes: what the worn plates hold that's known - refused (SE 4) only while the member (in pair mode
        // either) is sealed (+0x8f: 0x65 case 2, 12025-12031; mainPut dims the plate for it alone), an empty list opens too
        b.picks = battleGeneList(app);
        if (battleGenesSilenced(app)) { menuSound(app, se::kBuzzer); break; }
        menuSound(app, se::kChoose);
        battleOpenList(app, App::Battle::Genes);
        battletalk::tutorial(app, 0xfa8); // the first time: what genes cost
        break;
    case 2: // Items: what the bag holds of the battle items (21..46: FUN_0001c088) - opened with SE 2 even empty (12218)
        b.picks.clear();
        for (int n = 21; n <= 46; ++n)
            if (auto it = app.game.items.find(n); it != app.game.items.end() && it->second > 0 && app.battleActions.get(n + 79))
                b.picks.push_back(n);
        menuSound(app, se::kChoose);
        battleOpenList(app, App::Battle::Items);
        break;
    case 3: // Defend: the guard loop (slot 4, both of a pair's) starts as the page has slid out (0x66 case 4:
        // stepMenuView plays guardDue), then 20 frames (199, +0x48 0x14) before the next page or the round
        c.kind = cr::kCmdDefend;
        b.guardDue = b.rules.pair ? 3 : 1 << std::clamp(b.member, 0, 1);
        if (b.viewState == 1 || b.viewState == 2) b.slideHold = 20;
        else battleGuardDue(app); // (no page up to go: at once)
        battletalk::tutorial(app, 0xfa9); // the first time: what it does
        battleCommandDone(app);
        break;
    default: break;
    }
}

// An item from the list (0x12d): kept for the list's next opening (FUN_00055ce4(2)), then its targets page
// (0x12e -> 900) whatever its scope
void battleChooseItem(App& app, int item) {
    App::Battle& b = app.battle;
    const cr::BattleActionDef* a = app.battleActions.get(item + 79);
    if (!a) return;
    b.lastItem = item;
    b.pendingItem = item;
    cr::BattleCommand& c = b.cmds[b.rules.pair ? 0 : b.member];
    c = cr::BattleCommand();
    c.kind = cr::kCmdItem;
    c.item = item;
    battleOpenTargets(app, item + 79);
}

// 0x385 -> 0x386: the target confirmed (the entry's fighter into the que, +0x3d2); _MuScrList_BattleClrItem
// forgets both lists' last entries (12619)
void battleChooseTarget(App& app, int fighter) {
    App::Battle& b = app.battle;
    cr::BattleCommand& c = b.cmds[b.rules.pair ? 0 : b.member];
    if (b.pendingItem) {
        c.kind = cr::kCmdItem;
        c.item = b.pendingItem;
    } else if (b.pendingGene) {
        c.kind = cr::kCmdGene;
        c.action = cr::geneAction(b.pendingGene);
        c.cost = geneMpCost(app, b.pendingGene); // (+0x3dc: the menu's figure - a later break doesn't change it)
        b.pendingGene = 0;
    } else
        c.kind = cr::kCmdAttack;
    c.target = fighter;
    b.lastGene = b.lastItem = -1;
    b.pan = 0;
    setBanner(app, "");
    battleCommandDone(app);
}

void battleBack(App& app) {
    App::Battle& b = app.battle;
    switch (b.menu) {
    case App::Battle::Commands: // (0x66, 999: the member before, else the first page - 12124-12149)
        b.guardDue = 0;
        if (!b.rules.pair && b.member == 1 && b.rules.f[0].alive()) {
            b.member = 0;
            b.cursor = b.cmdCursor[0]; // (0x66 -> 100: the first member's page again, its own cursor)
            ++b.page;
            setBattleCamera(app, 28);
            battleStand(app, 0); // (12148)
        } else {
            battleMenu(app, App::Battle::Top); // (state 1: _btlord_init_all, the field's camera, both standing - 12129-12141)
            battleStand(app, 0), battleStand(app, 1);
        }
        break;
    case App::Battle::Targets: // (__menub_mainPrc 0x386: Back - +0x92 999 - goes to 100, the member's Commands page,
        // whether the targets came from an attack, a gene or an item; the Vita's the same)
        b.pendingItem = 0, b.pendingGene = 0;
        battleMenu(app, App::Battle::Commands);
        break;
    case App::Battle::Items: case App::Battle::Genes: battleMenu(app, App::Battle::Commands); break; // (0xca / 0x12e, 999: 100)
    case App::Battle::EscapeAsk: battleMenu(app, App::Battle::Top); break;
    default: return;
    }
    menuSound(app, se::kBack);
}

void battleEscapeAnswer(App& app, bool yes, bool cancelled) {
    App::Battle& b = app.battle;
    if (!yes) { // __menub_mainPrc 0x321's ComUty_YesNoChoiceProc(.., 1): SE 2 for No, the Vita's × 3; 0x322,
        // then the first page comes in again (state 1)
        menuSound(app, cancelled ? se::kBack : se::kChoose);
        battleMenu(app, App::Battle::Top);
        return;
    }
    b.rules.pair = false;
    b.cmds[0] = b.cmds[1] = cr::BattleCommand();
    b.cmds[0].kind = cr::kCmdEscape;
    menuSound(app, se::kChoose);
    setBanner(app, ""); // (0x321's answer: the banner's timer to 0)
    // the escape is the pair's one action this round (both members' commands become it)
    b.rules.pair = true;
    battleStartRound(app);
    b.rules.pair = false;
}

// ---- Playing the round (btlact_*) ----

// _btlact_attack_init's mdl_ang_y (2.2.0 0x15548: into +0xd7c, the wanted yaw only): the attacker's
// wanted yaw toward `target` - turned to at 15 degrees a frame by mdl_put, not snapped
void faceFighter(App& app, App::Battle::Actor& a, int target) {
    if (const App::Battle::Actor* t = battleActor(app, target))
        if (t != &a) a.wantYaw = std::atan2(t->pos.x - a.pos.x, t->pos.z - a.pos.z);
}

// _mdl_put (0x14a70, FUN_00013734 in battle mode): each model's shown yaw toward its wanted one, by
// +0x558 degrees a frame (_GetNewMdlDir2: the shorter way round), the step back to 15 once it's there
void turnActors(App& app) {
    constexpr float kTurn = 2.0f * 3.14159265f;
    for (App::Battle::Actor& a : app.battle.actors) {
        const float d = std::remainder(a.wantYaw - a.yaw, kTurn);
        const float step = a.turnStep / 360.0f * kTurn;
        if (std::fabs(d) <= step) {
            a.yaw = a.wantYaw;
            a.turnStep = 15;
        } else
            a.yaw = std::remainder(a.yaw + (d > 0 ? step : -step), kTurn);
    }
}

// A turn timed over `frames` (btlmove_prc, _btlact_attack's return and end: the gap x 360 / frames)
void turnOver(App::Battle::Actor& a, float want, float frames) {
    const float d = std::fabs(std::remainder(want - a.wantYaw, 2.0f * 3.14159265f));
    a.wantYaw = want;
    a.turnStep = d * 180.0f / 3.14159265f / std::max(1.0f, frames);
}

// ---- Screen quakes and flashes (Quake, SetFade_back) ----

// StartQuake(pixels, from %, to %, frames, hold): the offset's size runs from -> to over the
// frames; a held quake goes on at its end until EndQuake, and a passing one doesn't replace it
void startQuake(App::Battle::Quake& q, float amp, float from, float to, int frames, bool hold) {
    if (!hold && q.mode == 2) return;
    q.amp = std::fabs(amp);
    q.now = q.from = std::clamp(from, 0.0f, 100.0f);
    q.to = std::clamp(to, 0.0f, 100.0f);
    q.frame = 0;
    q.frames = std::max(1, frames);
    q.mode = hold ? 2 : 1;
}

void startQuake(App& app, float amp, float from, float to, int frames, bool hold) {
    startQuake(app.battle.quake, amp, from, to, frames, hold);
}

void endQuake(App::Battle::Quake& q, float amp, float from, float to, int frames) { // EndQuake: dies away from -> to
    startQuake(q, amp, from, to, frames, true);
    q.mode = 1;
}
void endQuake(App& app, float amp, float from, float to, int frames) { endQuake(app.battle.quake, amp, from, to, frames); }

// Quake::update, once a frame: each axis 75..100% of the size now, against its last direction
// (and turned again one time in 11)
void stepQuake(App::Battle::Quake& q) {
    if (!q.mode) {
        q.off[0] = q.off[1] = 0;
        return;
    }
    for (float& o : q.off) {
        q.rng = q.rng * 1103515245u + 12345u;
        const int r = int((q.rng >> 16) & 0x7fff);
        float v = float(r % 26 + 75) * 0.01f * q.amp * q.now * 0.01f;
        if (o * v >= 0) v = -v;
        if (r % 11 == 0) v = -v;
        o = v;
    }
    q.now = q.from + (q.to - q.from) * float(q.frame) / float(q.frames);
    if (++q.frame >= q.frames) { // (Quake::update 53566-53580: a held one ends once its target is near zero; the
        q.frame = q.frames;         // offsets cleared in the same call)
        if (q.mode == 1 || std::fabs(q.to) < 1e-4f) q.mode = 0, q.off[0] = q.off[1] = 0;
    }
}

void stepQuake(App& app) { stepQuake(app.battle.quake); }

// SetFade_back(colour, from, to, ms): white over the 3D, 50 a frame of the time (PutMask)
void setFlash(App& app, float from, float to, int ms) {
    App::Battle::Flash& f = app.battle.flash;
    f.on = true;
    f.from = from;
    f.to = to;
    f.at = 0;
    f.total = std::max(1, ms);
}

void stepFlash(App& app) {
    App::Battle::Flash& f = app.battle.flash;
    if (!f.on) return;
    f.alpha = f.from + (f.to - f.from) * float(f.at) / float(f.total);
    f.at += 50;
    if (f.at >= f.total) {
        f.at = f.total;
        if (f.alpha <= 0) f.on = false;
    }
}

// ---- The bosses' staged actions (btlact_430..436) ----
// Each runs its own timeline instead of the gene's: the user's motion, a run of cameras (the
// next set as the last one ends), effects at points or on the targets, sounds, quakes and
// flashes at fixed frames, the hit (btlcalc_prc) at the end of it, then a wait.
// (btlai_prc's jump table, 2.2.0 0x59644 - 1.0.1 the same: 430 kind 10, 432 11, 434..436 13..15; 433 is left its class's
// kind, a gene - btlact_433 (kind 0xc) is never reached, and 433 casts through btlact_gene: its sound 0xd4 at frame 36 and
// the formation's camera, + 0xc, 38331 / 38389)
bool isStagedAction(int action) { return action == 430 || action == 432 || (action >= 434 && action <= 436); }

bool cameraDone(const App& app) { return !app.battle.camLive; } // btlcamera_prc clears +0xa80 when its frames are over

std::vector<int> turnTargets(const cr::BattleTurn& t) { // the action's targets (+0x7a), each once
    std::vector<int> out; // (not the users' own losses - Risk Breaker's quarter, 0412's give-up)
    for (const cr::BattleHit& h : t.hits)
        if (!h.own && std::find(out.begin(), out.end(), h.target) == out.end()) out.push_back(h.target);
    return out;
}

// que +0x8e: the action's first target - _btlact_attack_init's camera, approach and facing key on it (2.2.0
// decomp 10588-10635), not on a user's own loss pushed first (Risk Breaker: the pair runs in at the monster)
int firstTarget(const cr::BattleTurn& t) {
    for (const cr::BattleHit& h : t.hits)
        if (!h.own) return h.target;
    return t.hits.empty() ? -1 : t.hits[0].target;
}

void startStaged(App& app, const cr::BattleActionDef* a) {
    App::Battle& b = app.battle;
    const cr::BattleTurn& t = b.turn;
    const int user = t.actors[0];
    App::Battle::Actor* u = battleActor(app, user);
    const int cls = a ? a->cls : 8;
    b.stageAction = t.action;
    b.stageCams = 0;
    b.stageWait = 40;
    if (u && !t.hits.empty()) faceFighter(app, *u, firstTarget(t));
    switch (t.action) {
    case 430: // Particle Cannon: the charge, the shot, two flashes
        if (u) playSlot(app, *u, cls, btlui::kSlotIdle);
        b.hitFrame = 140;
        { const size_t n = b.effects.size(); spawnEffectAt(app, 0x59, {500, -4, 500}); keepEffectAngles(app, n); }
        app.sound.play(0x7b);
        setBattleCamera(app, 0x207);
        break;
    case 432: { // the slot's loop, 45 frames past its start
        if (u) playSlot(app, *u, cls, -1);
        const cr::BattleAnim an = app.battleData.anim(u ? u->modelId : 0, cls);
        b.hitFrame = an.loopStart + 45;
        app.sound.play(0xbd);
        setBattleCamera(app, 0x1fe);
        break;
    }
    case 434:
        if (u) playSlot(app, *u, cls, btlui::kSlotIdle);
        b.hitFrame = 130;
        b.stageWait = 65;
        { const size_t n = b.effects.size(); spawnEffect(app, 0x1e, user); keepEffectAngles(app, n); }
        app.sound.play(0x62);
        setBattleCamera(app, 0x20c);
        break;
    case 435: // frames 103..113 looped
        if (u) playSlot(app, *u, cls, -1), u->loopFrom = 103, u->loopTo = 113;
        b.hitFrame = 163;
        app.sound.play(0xf0);
        app.sound.play(0xf1);
        setBattleCamera(app, 0x215);
        break;
    case 436:
        if (u) playSlot(app, *u, cls, btlui::kSlotIdle);
        b.hitFrame = 61;
        b.stageWait = 50;
        app.sound.play(0x83);
        app.sound.play(0xf0);
        setBattleCamera(app, 0x210);
        break;
    default: break;
    }
}

// One frame of it before the hit (b.turnFrame already counted)
void stepStaged(App& app) {
    App::Battle& b = app.battle;
    const cr::BattleTurn& t = b.turn;
    const int f = b.turnFrame, user = t.actors[0];
    auto nextCamera = [&](int most, int first) {
        if (b.stageCams < most && cameraDone(app)) setBattleCamera(app, first + ++b.stageCams);
    };
    auto onTargets = [&](int id) {
        for (int k : turnTargets(t)) spawnEffect(app, id, k);
    };
    switch (b.stageAction) {
    case 430:
        nextCamera(3, 0x207);
        if (f == 70) {
            { const size_t n = b.effects.size(); spawnEffectAt(app, 0x5a, {500, -2, 500}); keepEffectAngles(app, n); }
            app.sound.play(0x7c);
            startQuake(app, 3, 0, 100, 2, true);
        }
        if (f == 133) endQuake(app, 3, 100, 0, 2);
        if (f == 79) setFlash(app, 0, 255, 150);
        if (f == 82) setFlash(app, 255, 0, 150);
        if (f == 110) setFlash(app, 0, 255, 500);
        if (f == 130) setFlash(app, 255, 0, 500);
        break;
    case 432:
        if (f == 14) app.sound.play(0xc2);
        if (f == 36) {
            if (const App::Battle::Actor* u = battleActor(app, user)) spawnEffectAt(app, 0x19, actorPoint(app, *u, 1206));
            onTargets(0x5b);
            app.sound.play(0x7d);
        }
        break;
    case 434:
        nextCamera(2, 0x20c);
        if (f == 84) app.sound.play(0xd4);
        if (f == 86) setFlash(app, 0, 255, 150);
        if (f == 89) setFlash(app, 255, 0, 150);
        if (f == 100) {
            onTargets(0x22);
            app.sound.play(0x6d);
            startQuake(app, 5, 0, 100, 2, true);
        }
        if (f == 128) endQuake(app, 5, 100, 0, 2);
        break;
    case 435:
        if (f == 103) {
            { const size_t n = b.effects.size(); spawnEffectAt(app, 0x21, {500, 0, 523}); keepEffectAngles(app, n); }
            app.sound.play(0x65);
            setFlash(app, 0, 255, 150);
        }
        if (f == 106) setFlash(app, 255, 0, 150);
        if (f == 133) setFlash(app, 0, 255, 1500);
        if (f == 163) setFlash(app, 255, 0, 500);
        break;
    default: break;
    }
}

// Each frame of the whole action: the cameras that go on past the hit (432, 435, 436); 432's
// fifth looks at its target (0x203, 0x204) or the pair (0x205)
void stepStagedCameras(App& app) {
    App::Battle& b = app.battle;
    if (b.stageAction == 432 && b.stageCams < 5 && cameraDone(app)) {
        ++b.stageCams;
        const int target = b.turn.hits.empty() ? 0 : std::clamp(firstTarget(b.turn), 0, 1);
        setBattleCamera(app, b.stageCams < 5 ? 0x1fe + b.stageCams : b.rules.pair ? 0x205 : target + 0x203);
    }
    if (b.stageAction == 435 && b.stageCams < 5 && cameraDone(app)) setBattleCamera(app, 0x215 + ++b.stageCams);
    if (b.stageAction == 436 && b.stageCams < 4 && cameraDone(app)) setBattleCamera(app, 0x210 + ++b.stageCams);
}

// The hit's own extras, after showHits
void stagedHit(App& app) {
    App::Battle& b = app.battle;
    App::Battle::Actor* u = battleActor(app, b.turn.actors[0]);
    switch (b.stageAction) {
    case 432:
        for (int k : turnTargets(b.turn)) spawnEffect(app, 0x5c, k);
        app.sound.play(0x7e);
        if (u) u->then = btlui::kSlotIdle; // mdl_set_act_nextanm: the loop plays out, then stands
        break;
    case 435:
        if (u) u->then = btlui::kSlotIdle;
        break;
    case 436: startQuake(app, 10, 100, 0, 10, false); break;
    default: break;
    }
}

// ---- Battle voices (the voiced releases: 2.2.0's _btlvoice_*, its voicebtl.bin) ----
// A line is the clip table[speaker x 1000 + situation - 1] (sys.evt section +0x40), played with
// tag speaker x 1000: that speaker's previous line stops first. Each fighter cycles through three
// variants of a situation. Nothing here plays without the table (the iPad's 1.0.1 has none).
namespace btlvoice {

bool on(const App& app) { return !app.battleVoiceTable.empty() && app.sound.voiceClips(true) > 0; }

int rnd(App& app, int n) {
    App::Battle& b = app.battle;
    b.voiceRng = b.voiceRng * 1103515245u + 12345u;
    return n > 1 ? int((b.voiceRng >> 16) % uint32_t(n)) : 0;
}

// _btlvoice_speaker: from the fighter's name id (the party: its character x 10, +3 for
// character 7 under flag 0x997 or flag 0x996 on the fourth pair; monsters: id - 1, ids 71..73
// as id + 2 under the same flags): 0..7 the eight characters (x0..x3), 80 -> 11, 90..93 -> 8,
// 94..98 -> 9, 110..113 -> 10, 120..123 -> 12; battle models 7, 87, 88 are always speaker 7
int speaker(const App& app, int k) {
    const App::Battle& b = app.battle;
    if (k < 0 || k > 4) return -1;
    const cr::Fighter& f = b.rules.f[size_t(k)];
    if (!f.present) return -1;
    const bool alt = (app.game.flag(0x996) && app.playerChar / 2 == 3) || app.game.flag(0x997);
    int name, model = -1;
    if (k < 2) {
        name = f.character * 10;
        if (name >= 70 && name < 73 && alt) name += 3;
        for (const App::Battle::Actor& a : b.actors)
            if (a.fighter == k) model = a.modelId;
    } else {
        name = f.monster - 1;
        if (f.monster >= 0x47 && f.monster <= 0x49 && alt) name = f.monster + 2;
        model = f.def ? f.def->model : -1;
    }
    int sp = -1;
    static const int kSpan[8] = {4, 4, 4, 3, 4, 3, 4, 3}; // name ids per character (x0 .. x3)
    if (name >= 0 && name < 80) {
        if (name % 10 < kSpan[name / 10]) sp = name / 10;
    } else if (name >= 80) {
        const int u = name - 80;
        sp = u == 0 ? 11 : u >= 10 && u <= 13 ? 8 : u >= 14 && u <= 18 ? 9 : u >= 30 && u <= 33 ? 10 : u >= 40 && u <= 43 ? 12 : -1;
    }
    if (model == 7 || model == 87 || model == 88) sp = 7;
    return sp;
}

int clipFor(const App& app, int sp, int situation) {
    const size_t i = size_t(sp * 1000 + situation - 1);
    return sp >= 0 && situation > 0 && i < app.battleVoiceTable.size() ? app.battleVoiceTable[i] : 0;
}

// _btlvoice_play: fighter k says the next of its three variants (-1: nothing)
void play(App& app, int k, int a, int b2, int c) {
    if (!on(app)) return;
    const int sp = speaker(app, k);
    if (sp < 0) return;
    int& v = app.battle.voiceVariant[size_t(k)];
    const int s = v == 0 ? a : v == 1 ? b2 : c;
    v = (v + 1) % 3;
    if (s == -1) return;
    const int clip = clipFor(app, sp, s);
    if (clip > 0) app.sound.playBattleLine(clip, sp * 1000);
}

bool living(const App& app, int k) { return k >= 0 && k < 5 && app.battle.rules.f[size_t(k)].alive(); }

// One of two at random among the living (the first if neither)
int eitherOf(App& app, int x, int y) {
    const bool lx = living(app, x), ly = living(app, y);
    if (lx && ly) return rnd(app, 2) ? y : x;
    return ly ? y : x;
}

// _btlvoice_choose_speaker: 99 either of the party; a side acting as a pair, either of it
int chooseSpeaker(App& app, int k) {
    const cr::BattleRules& r = app.battle.rules;
    // (99: member 1's slot there, either member by arc4random()&1 - no alive test, 79551-79557: a defeat's line comes
    // from the fallen partner half the time; 98, the port's: side 0 with the pair flag set - btlact_escape_init 44998-
    // 45002 - either of the living)
    if (k == 99) return r.f[1].present && rnd(app, 2) ? 1 : 0;
    if (k == 98) return r.f[1].present ? eitherOf(app, 0, 1) : 0;
    if (k >= 2 && r.enemyPair && (k == 2 || k == 3)) return eitherOf(app, 2, 3);
    if (k < 2 && r.pair) return eitherOf(app, 0, 1);
    return k;
}

void playSide(App& app, int k, int a, int b2, int c) { play(app, chooseSpeaker(app, k), a, b2, c); }

// _btlvoice_pick_speakers, each round: who of each side speaks for it
void pickSpeakers(App& app) {
    App::Battle& b = app.battle;
    for (bool& s : b.voiceSpeaks) s = false;
    b.voiceSpeaks[size_t(eitherOf(app, 0, 1))] = true;
    std::vector<int> foes;
    for (int k = 2; k < 5; ++k)
        if (living(app, k)) foes.push_back(k);
    if (!foes.empty()) b.voiceSpeaks[size_t(foes[size_t(rnd(app, int(foes.size())))])] = true;
}

// _btlvoice_side_is_pair (79035-79057): a side acting as a pair - or any side under an action over a
// whole side (the action's scope 3 / 5) - reacts through its picked speaker only
bool mayReact(const App& app, int k) {
    const App::Battle& b = app.battle;
    const bool pairSide = k < 2 ? b.rules.pair : b.rules.enemyPair;
    const cr::BattleActionDef* act = app.battleActions.get(b.turn.action);
    const bool allOf = act && (act->scope == 3 || act->scope == 5);
    return (!pairSide && !allOf) || b.voiceSpeaks[size_t(k)];
}

// FUN_00026e5c: how many of fighter k's side are still on the field - _IsDead counts the left (+0x93)
// and those whose models are gone, not the HP, so the ones an action fells still count while it lands
int sideStanding(const App& app, int k) {
    const App::Battle& b = app.battle;
    int n = 0;
    for (const App::Battle::Actor& a : b.actors)
        if (a.fighter >= 0 && a.fighter < 5 && (a.fighter < 2) == (k < 2) && b.rules.f[size_t(a.fighter)].present && !a.fading) ++n;
    return n;
}
void markStanding(App& app) { // (taken before an action's blows start the fallen fading)
    app.battle.voiceStanding[0] = sideStanding(app, 0);
    app.battle.voiceStanding[1] = sideStanding(app, 2);
}

// _btlvoice_listed_battle: in these battles the last monster standing says 0x1f..0x21 as it falls
// (FUN_00026e5c(k) == 1: the side's last)
bool listedBattle(const App& app, int k) {
    static const int kList[] = {260, 261, 262, 280, 281, 282, 300, 374, 302, 320, 321, 322};
    return k >= 2 && app.battle.voiceStanding[1] == 1 &&
           std::find(std::begin(kList), std::end(kList), app.battle.start.group) != std::end(kList);
}

// _btlvoice_hp_change (79291-79364, from btlcalc_chk_dead): fighter k took a blow of `damage` (the
// damage, not the HP: 0 for a miss, a guard, the invincible): nothing taken 0x22..0x24, felled
// 0x1c..0x1e (0x1f..0x21 the listed battles' last foe), standing above a quarter of its HP 0x16..0x18,
// else 0x19..0x1b. Action 0x1b5 only while the HP left equals the damage
void hpChange(App& app, int k, int damage) {
    if (!on(app) || speaker(app, k) < 0 || !mayReact(app, k)) return;
    const cr::Fighter& f = app.battle.rules.f[size_t(k)];
    if (app.battle.turn.action == 0x1b5 && f.hp != damage) return;
    if (damage == 0) play(app, k, 0x22, 0x23, 0x24);
    else if (f.hp <= 0) {
        if (listedBattle(app, k)) play(app, k, 0x1f, 0x20, 0x21);
        else play(app, k, 0x1c, 0x1d, 0x1e);
    } else if (f.hp > f.hpMax / 4) play(app, k, 0x16, 0x17, 0x18);
    else play(app, k, 0x19, 0x1a, 0x1b);
}

void healed(App& app, int k) { // _btlvoice_healed: to full, or not
    if (!on(app) || speaker(app, k) < 0 || !mayReact(app, k)) return;
    const cr::Fighter& f = app.battle.rules.f[size_t(k)];
    if (f.hp >= f.hpMax) play(app, k, 0x28, 0x29, 0x2a);
    else play(app, k, 0x25, 0x26, 0x27);
}

// _btlvoice_attack (79620-79725): only when the action has no line of its own (the record's party slot
// +10 for a member, the monster slot +0x10 for a monster, is -1 - else _btlvoice_turn's line was it):
// how the targets fared - 0 struck, 1 a critical, 2 one fell, 3 nothing taken or fended off (type 6),
// 4 one fell that was the last of its side (FUN_00026e5c(target) == 1)
void attack(App& app, const cr::BattleTurn& t) {
    if (!on(app) || speaker(app, t.actors[0]) < 0) return;
    if (const cr::BattleActionDef* a = app.battleActions.get(t.action); a && a->voice[t.actors[0] < 2 ? 0 : 3] != -1) return;
    int how = 0;
    for (const cr::BattleHit& h : t.hits) {
        const cr::Fighter& f = app.battle.rules.f[size_t(std::clamp(h.target, 0, 4))];
        if (h.amount == 0 || h.type == cr::kHitGuard) how = std::max(how, 3);
        if (f.hp <= 0) how = std::max(how, sideStanding(app, h.target) == 1 ? 4 : 2);
        else if (h.type == cr::kHitCritical && how == 0) how = 1;
    }
    static const int kLine[5] = {0x2e, 0x31, 0x34, 0x37, 0x3a};
    playSide(app, t.actors[0], kLine[how], kLine[how] + 1, kLine[how] + 2);
}

int halfOrLess(const App& app, int k) {
    const cr::Fighter& f = app.battle.rules.f[size_t(k)];
    return f.hp <= f.hpMax / 2;
}

// _btlvoice_command_hurt: the pair's command, one of it at half HP or less (10..12) or not (7..9)
void commandHurt(App& app, int member) {
    const bool hurt = (living(app, 0) && halfOrLess(app, 0)) || (living(app, 1) && halfOrLess(app, 1));
    playSide(app, member, hurt ? 10 : 7, hurt ? 11 : 8, hurt ? 12 : 9);
}

// _btlvoice_command: a member's commands open (once a round): 1..3, at half HP or less 4..6,
// the partner down 13..15 / 16..18; battles 356..359 the pair's lines instead
void command(App& app, int member) {
    App::Battle& b = app.battle;
    if (!on(app) || member < 0 || member > 1 || b.commandSaid[size_t(member)]) return;
    b.commandSaid[size_t(member)] = true;
    if (b.rules.pair) {
        b.commandSaid[0] = b.commandSaid[1] = true;
        commandHurt(app, member);
        return;
    }
    const int partner = member ^ 1;
    const int idx = halfOrLess(app, member) | ((b.rules.f[size_t(partner)].present && !living(app, partner)) ? 2 : 0);
    if (idx < 2 && b.start.group >= 0x164 && b.start.group <= 0x167) { commandHurt(app, member); return; }
    static const int kLine[4] = {1, 4, 13, 16};
    playSide(app, member, kLine[idx], kLine[idx] + 1, kLine[idx] + 2);
}

// _btlvoice_turn (from btlque_make_que, an entry's first go): the actor's action lines (the record's
// +10.. for the party and the voiced characters, +16.. for the other monsters)
void turn(App& app, int k, int action) {
    if (!on(app)) return;
    const cr::BattleActionDef* a = app.battleActions.get(action);
    const int sp = speaker(app, k);
    if (!a || sp < 0) return;
    const bool own = sp < 8 || k < 2;
    const int who = own ? chooseSpeaker(app, k) : (app.battle.rules.enemyPair && (k == 2 || k == 3) ? eitherOf(app, 2, 3) : k);
    const int* v = own ? a->voice : a->voice + 3;
    play(app, who, v[0], v[1], v[2]);
}

// _btlvoice_victory (79844-79988): scripted battles' own lines (0xc93d0, by the pair), else said by
// the member who acted last (+0xaea; either of the pair in pair mode): 500..502, "hurt" (that member
// down or at a quarter of its HP or less - in pair mode either member) 503..505, +6 when a strong-
// growth monster was in the battle (+0xafb: 506..511)
void victory(App& app) {
    if (!on(app)) return;
    App::Battle& b = app.battle;
    static const short kScripted[4][13][2] = {
        {{260, 621}, {261, 622}, {340, 623}, {348, 624}, {344, 625}, {352, 626}, {356, 627}, {357, 627}, {358, 627}, {359, 627}, {368, 628}, {262, 629}, {-1, 0}},
        {{280, 621}, {281, 622}, {341, 623}, {283, 624}, {349, 625}, {345, 626}, {353, 627}, {356, 628}, {357, 628}, {358, 628}, {359, 628}, {368, 629}, {282, 630}},
        {{300, 621}, {374, 622}, {342, 623}, {346, 624}, {377, 625}, {354, 626}, {356, 627}, {357, 627}, {358, 627}, {359, 627}, {368, 628}, {302, 629}, {-1, 0}},
        {{320, 621}, {321, 622}, {343, 623}, {351, 624}, {347, 625}, {355, 626}, {356, 627}, {357, 627}, {358, 627}, {359, 627}, {368, 628}, {322, 629}, {-1, 0}}};
    const int route = std::clamp(app.playerChar / 2, 0, 3);
    int line = 0;
    for (const auto& e : kScripted[route])
        if (e[0] == b.start.group) line = e[1];
    const int leader = std::clamp(b.rules.soloMember(), 0, 1);
    const int who = chooseSpeaker(app, leader);
    const int sp = speaker(app, who);
    if (sp < 0) return;
    if (!line) {
        bool hurt = false, strong = false;
        for (int k = 0; k < 2; ++k)
            if (b.rules.f[size_t(k)].present && (b.rules.pair || k == leader))
                hurt |= !living(app, k) || b.rules.f[size_t(k)].hp <= b.rules.f[size_t(k)].hpMax / 4;
        for (int k = 2; k < 5; ++k)
            if (const cr::Fighter& f = b.rules.f[size_t(k)]; f.present && f.def && f.def->strongGrowth) strong = true;
        int& v = b.voiceVariant[size_t(who)];
        line = 500 + (strong ? 6 : 0) + (hurt ? 3 : 0) + v;
        v = (v + 1) % 3;
    }
    const int clip = clipFor(app, sp, line);
    if (clip > 0) app.sound.playBattleLine(clip, sp * 1000);
}

} // namespace btlvoice

// _btlact_attack_init (2.2.0 0x15548; 10669-10760, ARM 0x15964..0x15b48; 10833-10960): an attack's
// swing slot. A user over size 3 (its def +0x1a) swings 9 where it stands (state 0x76c); a member of
// model 7 (+0xa6) or with a class-10 action (+0x17), or an enemy of model 0x28..0x2a / 0x57 / 0x58,
// 10; model 6 in pair mode (+0xae8) or 0x55 / 0x56 in an enemy pair (+0xaec) 0xd; anyone else 8 -
// a monster's class-10 action and 302 / 303's class 9 aren't read. The pair's second (unit 1 / 3)
// swings 8 at its own spot, or with model 7 / 0x57 / 0x58 the joint 0xd beside the first's.
int attackSlot(const App& app, const cr::BattleTurn& t, int k, int model, int cls) {
    const App::Battle& b = app.battle;
    const int user = t.actors[0];
    if (k == 1) return (user < 2 ? model == 7 : model == 0x57 || model == 0x58) ? 0xd : 8;
    if (user >= 2 && monsterSize(app, user) > 3) return 9;
    if (user < 2 ? model == 7 || cls == 10 : (model >= 0x28 && model <= 0x2a) || model == 0x57 || model == 0x58) return 10;
    if ((model == 6 && b.rules.pair) || ((model == 0x55 || model == 0x56) && b.rules.enemyPair)) return 0xd;
    return 8;
}

// _btlact_attack_init's counts (2.2.0 0x15548) for _btlact_attack (0x164a8), which ends the attack by them, not by
// its clips: que +8 and the state it counts in -
//  - 0x76c, a monster over size 3 swinging 9 where it stands (10669-10687): slot 9's max frame
//    (_btlanm_get_max_frm), then 0x406 counts 10 (11515-11519) and 1999 10;
//  - 0x6a4, slot 10's shot (10703-10708 / 10944-10950): slot 10's hit frame (FUN_00041bd8) - 2, SE 0x51 at count 13
//    (11291-11296), then 0x6ae (11298-11310): SE 0x52 and effect 0x16 on the user, slot 10's max frame - the count
//    going on - the effect over two frames from the user's node 0x4b4 to the target's 0x44e and the hit on the
//    second (11145-11176); 0x708 (m210a..c, 10720-10731) the same with hit - 5, effect 0x17 from node 0x4ba over
//    five (11212-11268), no SE; then 0x406 one frame (11280-11283) and 1999 10;
//  - 1000, the rest (10739-10755): the blow's slot's max frame - the pair's when its second is model 1
//    (_btlanm_get_max_frm(1, 1, 8), 10883-10893; an enemy pair's 0x4b / 0x4c its slot 8's, 10945-10955) or the
//    joint's (partner model 7 / 0x57 / 0x58: its slot-0xd hit frame, que +0x14 set, 10838-10842 / 10914-10918);
//    the hit at que +0xb0, SE 0x51 at count 13 for the joint (11342-11347), then 0x406: the way back over the user's
//    slot 3 max frame (11366-11371) - the joint five frames more (11448) - and 1999 10 (11148-11162).
// (The port's own: a count that ends before the hit waits for it.) Each 1999 then 9999 (11106-11116).
void attackCounts(App& app, const cr::BattleTurn& t, int cls) {
    App::Battle& b = app.battle;
    const int user = t.actors[0];
    const App::Battle::Actor* u = user >= 0 ? battleActor(app, user) : nullptr;
    if (!u) return;
    const int slot = attackSlot(app, t, 0, u->modelId, cls);
    if (slot == 9) { // 0x76c
        b.attackEndAt = std::max(battleMaxFrame(app, user, 9), b.hitFrame) + 10 + 10;
        return;
    }
    if (slot == 10) { // 0x6a4 / 0x708 -> 0x6ae / 0x712
        const bool m210 = user >= 2 && u->modelId >= 0x28 && u->modelId <= 0x2a;
        b.shotFrames = m210 ? 5 : 2;
        b.shotAt = std::max(0, b.hitFrame - b.shotFrames);
        b.shotId = m210 ? 0x17 : 0x16;
        b.attackEndAt = std::max({battleMaxFrame(app, user, 10), b.shotAt + 1, b.hitFrame}) + 1 + 10;
        return;
    }
    int back = battleMaxFrame(app, user, slot); // 1000
    const App::Battle::Actor* v = t.actors[1] >= 0 ? battleActor(app, t.actors[1]) : nullptr;
    const int vm = v ? v->modelId : -1;
    if (v && (user < 2 ? b.rules.pair : b.rules.enemyPair)) {
        if (user < 2 ? vm == 7 : vm == 0x57 || vm == 0x58) back = app.battleData.anim(vm, 0xd).hit, b.attackJoint = true;
        else if (user < 2 ? vm == 1 : vm == 0x4b || vm == 0x4c) back = battleMaxFrame(app, t.actors[1], 8);
    }
    b.attackBackAt = std::max(back, b.hitFrame);
}

// _btlact_attack 0x6a4 -> 0x6ae / 0x708 -> 0x712 (2.2.0 11145-11300): slot 10's shot - at the count's que +8
// (shotAt) 0x6a4's SE 0x52 and effect 0x16 (0x708's 0x17) set on the user (eff3d_set_btl), then each frame (que +0xc
// 1..frames) moved from the user's node 0x4b4 (0x712: 0x4ba) toward the target's 0x44e by that share - there at the hit
void stepAttackShot(App& app) {
    App::Battle& b = app.battle;
    if (b.shotAt < 0 || b.turnFrame < b.shotAt || b.turnFrame > b.shotAt + b.shotFrames) return;
    const App::Battle::Actor* u = battleActor(app, b.turn.actors[0]);
    if (!u) return;
    if (b.turnFrame == b.shotAt) {
        if (b.shotId == 0x16) app.sound.play(0x52);
        const size_t n = b.effects.size();
        spawnEffect(app, b.shotId, b.turn.actors[0]);
        if (b.effects.size() > n) b.effects.back().handle = b.shotFx = ++app.effectHandles;
        return;
    }
    const App::Battle::Actor* tv = battleActor(app, firstTarget(b.turn));
    for (Effect& e : b.effects)
        if (b.shotFx && e.handle == b.shotFx && tv) {
            const cr::Vec3 from = actorPoint(app, *u, b.shotId == 0x16 ? 0x4b4 : 0x4ba), to = actorPoint(app, *tv, 0x44e);
            e.pos = from + (to - from) * (float(b.turnFrame - b.shotAt) / float(b.shotFrames));
        }
}

// _btlact_attack 1000 -> 0x406 (2.2.0 11364-11450): an attacker's way back - btlmove_setpos home over slot 3's move
// window (FUN_00041bb0 / FUN_00041b70) and nextanm 3 (then the idle); the wanted yaw the heading out again (que
// +0x18's saved DAT_000c6ce8), turned to over slot 3's move end (FUN_00041b90)
void startAttackReturn(App& app, App::Battle::Actor& a) {
    playSlot(app, a, btlui::kSlotReturn, btlui::kSlotIdle);
    const cr::BattleAnim ra = app.battleData.anim(a.modelId, btlui::kSlotReturn);
    a.from = a.pos;
    a.to = a.home;
    a.moveFrom = ra.moveEnd > ra.moveStart ? ra.moveStart : 0;
    a.moveTo = ra.moveEnd > ra.moveStart ? ra.moveEnd : std::max(1, int(actorDuration(app, a)));
    if (a.approached) turnOver(a, a.approachYaw, float(std::max(1, ra.moveEnd > ra.moveStart ? int(ra.moveEnd) : a.moveTo)));
    a.turnHome = false;
}

void startTurn(App& app) {
    App::Battle& b = app.battle;
    const cr::BattleTurn& t = b.turn;
    if (!t.cancelled) { // btlque_make_que (31461-31465), each action: an entry's first go (not a counter's)
        // says its action line, and the sides' speakers are picked afresh
        b.voiceRound = b.rules.round;
        if (!t.repeat && !t.counter) btlvoice::turn(app, t.actors[0], t.action);
        btlvoice::pickSpeakers(app);
    }
    // btlact_escape_init (44998-45002): the pair flag set for the call - either member says it
    if (t.kind == cr::kCmdEscape && t.escaped) btlvoice::playSide(app, 98, 0x13, 0x14, 0x15);
    else if (t.kind == cr::kCmdAttack) btlvoice::attack(app, t);                 // btlact_attack_init
    if (t.kind == cr::kCmdAttack) { // btlact_attack_init's __effgo: actions 302 / 303's own, each attacker's swing
        if (t.action == 0x12e) app.sound.play(0xbb);
        else if (t.action == 0x12f) app.sound.play(0xbd);
        for (int k : t.actors) {
            const App::Battle::Actor* u = k >= 0 ? battleActor(app, k) : nullptr;
            if (!u) continue;
            const int m = u->modelId; // (G+0xa2: kBattleModelFile's index; the pair's j001..j008 their +0xa6 too)
            if (k < 2) {
                if (m != 7) app.sound.play(0x4a + uint32_t(m));
            } else if ((m < 8 || m > 10) && m != 0x57 && m != 0x58) // (m101 .. m103 sound their own; m008a / b none)
                app.sound.play(uint32_t(m < 0xd ? m + 0x77 : m < 0x49 ? (m - 0xd) / 3 + 0x84 : (m - 0x49) / 2 + 0x4a));
        }
    }
    b.turnFrame = 0;
    b.nodeFx = -1;
    b.attackBackAt = b.attackEndAt = b.shotAt = -1;
    b.attackJoint = false, b.shotFx = 0;
    b.hitsShown = false;
    b.hitFrame = 20;
    b.bounceAt = -1;
    if (t.kind == cr::kCmdEscape) {
        setBanner(app, sysText(app, t.escaped ? 57000 : 57001));
        b.hitFrame = 0; // btlact_escape: away - 30 frames (2.2.0; 1.0.1 10, no line to wait for)
        return;          // then 40; stayed - 40
    }
    b.idleSince = -1;
    if (t.cancelled) { // btlact_none: its message for 40 frames in place of the action, sixty frames on the user's
        // camera (_btlact_none_init 0x6d504: +0xae0 = 25, the item's cast camera - 0x53 + member on it, the
        // pair's 0x55, a size-1 monster's its slot + 0x54 (an enemy pair's 0x58), a bigger one's size + 0x57)
        setBanner(app, sysText(app, b.turn.message), 40);
        b.hitFrame = 0;
        const int u = t.actors[0];
        b.camHold = 25;
        if (u >= 0) castCamera(app, cr::kCmdItem, u);
        return;
    }
    const cr::BattleActionDef* a = app.battleActions.get(t.action);
    // _btlque_make_que (0x342d8): a counter is announced as action 0xdc's name, "Counter", whatever blow it
    // is (font_set_utf16(11, 3, 0xdb, 40)); any other entry once, while its announced flag (+0x3e0) is
    // clear - a repeated go of the same entry (Asura Lotus's strikes) leaves the banner alone; btlai_prc's
    // re-choice clears the flag (named afresh)
    if (!t.repeat || t.counter) setBanner(app, sysText(app, 54000 + (t.counter ? 0xdb : t.action - 1)));
    for (int k : t.actors) // the gene's MP leaves as it's cast
        if (k >= 0) b.shownMp[k] = b.rules.f[size_t(k)].mp;
    b.stageAction = 0;
    if (t.kind == cr::kCmdIdle) { // btlai_prc's kind 7 (the do-nothing actions, class 0): _btlact_none_init (0x6d504) -
        // the user's camera (as a cancelled command's), no motion, no glow, no sound; sixty frames, no calc
        b.hitFrame = 0;
        b.camHold = 25;
        if (t.actors[0] >= 0) castCamera(app, cr::kCmdItem, t.actors[0]);
        return;
    }
    if (isStagedAction(t.action) && t.actors[0] >= 2) { // btlact_430_init.. instead of btlact_gene_init
        startStaged(app, a);
        return;
    }
    cameraForTurn(app, t);
    if (t.kind == cr::kCmdGene || t.kind == cr::kCmdItem) // btlact_gene_init / item_init: the casting glow
        for (int k : t.actors)
            if (k >= 0) spawnEffect(app, effects::kCast, k);
    if (t.kind == cr::kCmdGene) { // btlact_gene_init: __effgo 0x5b (m103's own 0xbb first)
        const App::Battle::Actor* u = battleActor(app, t.actors[0]);
        if (u && u->modelId == 10) app.sound.play(0xbb);
        app.sound.play(0x5b);
    } else if (t.kind == cr::kCmdItem) app.sound.play(0x5c); // btlact_item_init
    if (t.kind == cr::kCmdItem && t.item > 0) { // the bag gives one up
        auto it = app.game.items.find(t.item);
        if (it != app.game.items.end() && --it->second <= 0) app.game.items.erase(it);
    }
    const int target = !t.barriers.empty() ? t.barriers[0] : firstTarget(t); // (reflected: at the barrier)
    // (a monster over size 3 swings where it stands, unturned: _btlact_attack_init's 0x76c branch)
    const bool inPlace = t.kind == cr::kCmdAttack && t.actors[0] >= 2 && monsterSize(app, t.actors[0]) > 3;
    // (only _btlact_attack_init moves anyone - btlmove_setpos: gene_init / item_init cast where they stand, Steal Item too)
    const bool melee = t.kind == cr::kCmdAttack && a && a->motion == 1 && target >= 0 && (target < 2) != (t.actors[0] < 2) && !inPlace;
    for (int k = 0; k < 2; ++k) {
        App::Battle::Actor* u = t.actors[k] >= 0 ? battleActor(app, t.actors[k]) : nullptr;
        if (!u) continue;
        int slot = a && a->cls >= 8 && a->cls < cr::kBattleAnimSlots ? a->cls : 8;
        if (t.kind == cr::kCmdAttack) slot = attackSlot(app, t, k, u->modelId, a ? a->cls : -1);
        // (the joint 0xd's second stays at home, turned to the target: mdl_ang_y(it, target), no setpos)
        const bool joint = t.kind == cr::kCmdAttack && k == 1 && slot == 0xd;
        // (slot 10's shot is fired from home, turned to the target: _btlact_attack_init's 0x6a4 / 0x708 set no move)
        const bool moves = melee && !joint && !(t.kind == cr::kCmdAttack && slot == 10);
        if (target >= 0 && t.kind == cr::kCmdAttack && !moves && !inPlace) faceFighter(app, *u, target); // (gene_init / item_init turn no one)
        u->turnHome = false, u->approached = false;
        if ((t.kind == cr::kCmdGene || t.kind == cr::kCmdItem) && !melee) {
            // _btlact_gene_init / _btlact_item_init (0x3ef28 / 0x4033c): _mdl_set_act_motion_loop(slot, 2,
            // loop start, loop end) - played to the loop's end, then its loop over and over (the whole
            // slot when it has none) till another motion is set (the round's end, a blow)
            playSlot(app, *u, slot, -1);
            const cr::BattleAnim ca = app.battleData.anim(u->modelId, u->slot);
            if (ca.loopEnd > ca.loopStart) u->loopFrom = ca.loopStart, u->loopTo = ca.loopEnd;
        } else
            // (_btlact_attack_init 10725: m210a..c's slot-10 shot is _mdl_set_act_nextanm2(model, 10, 0) - a cut)
            playSlot(app, *u, slot, moves ? btlui::kSlotReturn : btlui::kSlotIdle,
                     t.kind == cr::kCmdAttack && slot == 10 && u->modelId >= 0x28 && u->modelId <= 0x2a);
        const cr::BattleAnim an = app.battleData.anim(u->modelId, slot);
        // (_btlact_gene_init / _btlact_item_init: the hit at the cast slot's loop start + 30 - the item's
        // slot 12, the gene's its class)
        const bool cast = (t.kind == cr::kCmdGene || t.kind == cr::kCmdItem) && !melee;
        if (k == 0)
            b.hitFrame = cast ? app.battleData.anim(u->modelId, t.kind == cr::kCmdItem ? 12 : slot).loopStart + 30
                         : an.hit > 0 ? an.hit
                         : t.kind == cr::kCmdAttack ? 18
                                                    : 30;
        u->moveFrom = u->moveTo = 0;
        if (moves) { // an attack: _btlact_attack_init's btlmove_setpos_angy to the formation table's spot (attackSpot)
            const App::Battle::Actor* tv = battleActor(app, target);
            cr::Vec3 spot;
            if (tv && t.kind == cr::kCmdAttack && attackSpot(app, t.actors[k], k, target, spot)) {
                u->from = u->pos;
                u->to = {spot.x, u->pos.y, spot.z};
                // (que +0x10 = FUN_00041b90: the slot's move end - the pair's second member's when it moves)
                if (an.moveEnd > 0) b.attackCam2At = an.moveEnd;
            } else if (tv) { // (the port's own for a melee gene: up to the target, a step short of it)
                const LoadedModel &lu = b.models[u->model], &lt = b.models[tv->model];
                cr::Vec3 d = u->home - tv->home;
                const float len = std::max(1.0f, std::sqrt(d.x * d.x + d.z * d.z));
                const float reach = 0.6f * (lu.radius * u->scale + lt.radius * tv->scale) + (k ? 18.0f : 0.0f);
                u->from = u->pos;
                u->to = tv->home + cr::Vec3{d.x / len * reach, 0, d.z / len * reach};
                if (k == 1) u->to = u->to + cr::Vec3{d.z / len * 18, 0, -d.x / len * 18}; // beside the first
            }
            if (tv) {
                u->moveFrom = an.moveEnd > an.moveStart ? an.moveStart : 0;
                u->moveTo = an.moveEnd > an.moveStart ? an.moveEnd : std::max(1, b.hitFrame - 4);
                // (_btlact_attack_init 0x15548: btlmove_setpos_angy, then mdl_ang_y(from, to) into both the
                // wanted and the shown yaw - kept for the way back - and btlmove_prc turns it home over the move)
                if (u->to.x != u->from.x || u->to.z != u->from.z) u->yaw = u->wantYaw = std::atan2(u->to.x - u->from.x, u->to.z - u->from.z);
                u->approachYaw = u->wantYaw, u->approached = true, u->turnHome = true;
            }
        }
    }
    // (_btlact_attack_init 10838-10900 / 10920-10958: the pair's blow lands - que +0xb0 - at the second's
    // hit frame when theirs is the joint 0xd or the second is model 1 (an enemy pair's 0x4b / 0x4c))
    if (t.kind == cr::kCmdAttack && t.actors[1] >= 0)
        if (const App::Battle::Actor* u2 = battleActor(app, t.actors[1])) {
            const int m = u2->modelId;
            const int slot2 = attackSlot(app, t, 1, m, a ? a->cls : -1);
            const bool second = slot2 == 0xd || (t.actors[0] < 2 ? m == 1 : m == 0x4b || m == 0x4c);
            if (const int h = app.battleData.anim(m, slot2).hit; second && h > 0) b.hitFrame = h;
        }
    if (t.kind == cr::kCmdAttack) attackCounts(app, t, a ? a->cls : -1);
    // (_btlact_attack_init 10755-10972: +0xb2 the slot's second hit frame (hit2); a joint (slot 0xd) +0xb2 / +0xb4
    // the first's 0xd hit / hit2; a pair whose second is model 1 (an enemy pair's 0x4b / 0x4c) +0xb2 the first's
    // hit; any other pair +0xb4 the second's slot-8 hit - state 1000 (11338-11360) shows each that isn't +0xb0)
    b.strikes[0] = b.strikes[1] = -1;
    if (t.kind == cr::kCmdAttack && !b.stageAction)
        if (const App::Battle::Actor* u0 = battleActor(app, t.actors[0])) {
            const int s0 = attackSlot(app, t, 0, u0->modelId, a ? a->cls : -1);
            const cr::BattleAnim a0 = app.battleData.anim(u0->modelId, s0);
            int b2 = a0.hit2, b4 = -1;
            if (const App::Battle::Actor* u1 = t.actors[1] >= 0 ? battleActor(app, t.actors[1]) : nullptr) {
                const int m = u1->modelId, s1 = attackSlot(app, t, 1, m, a ? a->cls : -1);
                if (s1 == 0xd) b2 = app.battleData.anim(u0->modelId, 0xd).hit, b4 = app.battleData.anim(u0->modelId, 0xd).hit2;
                else if (t.actors[0] < 2 ? m == 1 : m == 0x4b || m == 0x4c) b2 = a0.hit;
                else b4 = app.battleData.anim(m, 8).hit;
            }
            for (int k = 0; k < 2; ++k) {
                const int f = k ? b4 : b2;
                if (f > 0 && f != b.hitFrame) b.strikes[k] = f;
            }
        }
}

// ___btlcalc_0404_effect (23613-23650): an earlier strike on every target of the stored result - the flinch
// (slot 5) when it takes damage and isn't guarding; unless fended off (type 6): a critical's 0x19 + SE 0x56,
// the first actor's element's 0x25 + 3e + SE 0x74 + e, else 0x18 + SE 0x53..0x55 - no number, no quake
void showStrike(App& app) {
    App::Battle& b = app.battle;
    const int ue = b.turn.actors[0] >= 0 ? b.rules.f[size_t(b.turn.actors[0])].element : 0;
    for (const cr::BattleHit& h : b.turn.hits) {
        if (h.own || h.target < 0) continue;
        if (App::Battle::Actor* a = battleActor(app, h.target); a && h.amount > 0 && a->slot != btlui::kSlotGuard)
            playSlot(app, *a, btlui::kSlotHit, btlui::kSlotIdle, true);
        if (h.type == cr::kHitGuard) continue;
        if (h.type == cr::kHitCritical) spawnEffect(app, effects::kCritical, h.target), app.sound.play(0x56);
        else if (ue > 0) spawnEffect(app, 0x25 + 3 * ue, h.target), app.sound.play(0x74 + uint32_t(ue));
        else spawnEffect(app, effects::kHit, h.target), app.sound.play(0x53 + uint32_t(b.rules.random(3)));
    }
}

// The hits land: the numbers, the targets' reactions, the HP the HUD shows
// Analyze (action 0xe9; 2.2.0 _btlact_gene 38466-38650: after the calc, 0xc1c..0xc9e): for each target
// (+0x8e, then +0x90) its name, its HP (57031, var 0 = +0x58), the elements it is weak to (57032 with
// each name, 57040 + k) and those it resists (57033) - "No results" (57045) for an empty list - each
// held on the banner until a tap (_pad_chk_trg_up); 40 frames after the last the action ends (2000)
void startAnalyze(App& app) {
    App::Battle& b = app.battle;
    auto line = [&](int id, int value, const std::string& text) {
        std::vector<std::vector<std::string>> pages;
        if (!app.systemText.message(id, textLanguage(app), [&](int) { return value; }, pages, nullptr,
                                    [&](int) { return text; }) || pages.empty() || pages[0].empty())
            return std::string();
        std::string s = pages[0][0];
        for (size_t i = 1; i < pages[0].size(); ++i) s += " " + pages[0][i];
        return s;
    };
    App::Battle::Analyze& an = b.analyze;
    an = {};
    std::vector<int> targets;
    for (const cr::BattleHit& h : b.turn.hits)
        if (h.target >= 0 && targets.size() < 2 && std::find(targets.begin(), targets.end(), h.target) == targets.end())
            targets.push_back(h.target);
    for (int t : targets) {
        const cr::Fighter& f = b.rules.f[size_t(t)];
        const App::Battle::Actor* u = battleActor(app, t);
        an.pages.push_back(u ? u->name : std::string());
        an.pages.push_back(line(57031, f.hp, std::string()));
        for (const bool weak : {true, false}) {
            const std::vector<int> list = cr::analyzeElements(f, weak);
            if (list.empty()) an.pages.push_back(line(weak ? 57032 : 57033, 0, sysText(app, 57045)));
            for (int k : list) an.pages.push_back(line(weak ? 57032 : 57033, 0, sysText(app, 57040 + k)));
        }
    }
    if (an.pages.empty()) return;
    an.on = true;
    setBanner(app, an.pages[0], 1 << 20);
}

// A tap on Analyze's line: the next, or (after the last) the line stays its 40 frames and so does the action
void analyzeTap(App& app) {
    App::Battle& b = app.battle;
    App::Battle::Analyze& an = b.analyze;
    if (!an.on) return;
    if (++an.at < an.pages.size()) {
        setBanner(app, an.pages[an.at], 1 << 20);
        return;
    }
    an.on = false;
    an.endAt = b.turnFrame + 40;
    b.bannerFrames = std::min(b.bannerFrames, 40);
}

void releasePair(App::Battle& b) { // the calc's pair flags, as its hit comes (see pairHeld)
    if (b.pairHeld) b.rules.pair = b.pairAfterHit, b.rules.enemyPair = b.enemyPairAfterHit;
    b.pairHeld = false;
}

void showHits(App& app) {
    releasePair(app.battle); // (2.2.0 _btlcalc_chk_dead 24534 / 24613 at the hit: _btlact_attack calls _btlcalc_prc there)
    App::Battle& b = app.battle;
    b.hitsShown = true;
    if (b.turn.message > 0) { // stolen Oz, a monster running, Analyze, the barrier, the Apples
        std::string name = b.turn.message == 57032 ? sysText(app, b.turn.messageValue)
                           : b.turn.message == 57005 || b.turn.message == 57049 || b.turn.message == 57050
                               ? itemName(app, b.turn.messageValue)
                               : std::string();
        if (b.turn.message == 57000 || b.turn.message == 57001 || b.turn.message == 57003)
            if (App::Battle::Actor* u = battleActor(app, b.turn.actors[0])) name = u->name;
        std::vector<std::vector<std::string>> pages;
        const int value = b.turn.messageValue;
        if (app.systemText.message(b.turn.message, textLanguage(app), [&](int) { return value; }, pages, nullptr,
                                   [&](int) { return name; }) &&
            !pages.empty() && !pages[0].empty())
            setBanner(app, pages[0][0], btlui::kMessageFrames);
    }
    for (int k = 0; k < b.turn.chimes; ++k) app.sound.play(0x12);
    if (b.turn.lineBy >= 0) btlvoice::playSide(app, b.turn.lineBy, b.turn.line[0], b.turn.line[1], b.turn.line[2]); // (the calcs' lines) // (FUN_0002ae14: an ability or skill into the bag - video 02 485.4 s)
    if (b.turn.kind == cr::kCmdGene && b.turn.action == 0xe9) startAnalyze(app); // btlact_gene 2000: 0xe9 -> 0xc1c
    for (const cr::BattleNotice& n : b.turn.notices) // btl_add_msgque: one waiting per fighter
        if (std::none_of(b.notices.begin(), b.notices.end(), [&](const cr::BattleNotice& q) { return q.fighter == n.fighter; }) &&
            b.notices.size() < 5)
            b.notices.push_back(n);
    if (b.turn.gone) // the monster leaves
        if (App::Battle::Actor* u = battleActor(app, b.turn.actors[0])) u->fading = true;
    btlvoice::markStanding(app); // (FUN_00026e5c's count as the blows land)
    for (const cr::BattleHit& h : b.turn.hits) {
        App::Battle::Actor* a = battleActor(app, h.target);
        const cr::Fighter& f = b.rules.f[size_t(h.target)];
        if (h.revived) btlvoice::playSide(app, h.target, 0x2b, 0x2c, 0x2d); // btlcalc_0424
        else if (!h.mp && h.type != cr::kHitQuiet) {
            if (h.amount < 0) btlvoice::healed(app, h.target);           // btlcalc_dmg_hp
            else btlvoice::hpChange(app, h.target, h.amount);            // btlcalc_chk_dead (a miss's 0 too)
        }
        b.shownHp[h.target] = f.hp;
        b.shownMp[h.target] = f.mp;
        if (!a || h.type == cr::kHitQuiet) continue;
        for (App::Battle::Popup& p : b.popups) { // __dmg_set: the first free of five slots, else none
            if (p.on) continue;
            p = App::Battle::Popup();
            p.on = true;
            p.at = actorHead(app, *a);
            p.amount = h.amount;
            p.type = h.type;
            p.mp = h.mp;
            p.timer = btlui::kPopupTime;
            break;
        }
        // _btlcalc_chk_dead (24466-24560) / _btlcalc_0424 (23084): a revive gets up (7, then 0); a fall -
        // a member hit, then down looping (5, 6), a monster hit, then standing as it fades (5, 0), a
        // strong-growth one down (5, 6) when of size 1, else standing (5, 0); a blow on one standing -
        // 5 then 0, unless nothing was taken (a miss, fended off, the invincible's 0) or its model is
        // defending (slot 4 playing)
        // (each _mdl_set_act_nextanm2: a cut, the slot started over even when it plays)
        if (h.revived) playSlot(app, *a, btlui::kSlotRise, btlui::kSlotIdle, true);
        else if (h.fell) {
            const cr::MonsterDef* def = a->enemy ? f.def : nullptr;
            if (def && def->strongGrowth)
                playSlot(app, *a, btlui::kSlotHit, def->size == 1 ? btlui::kSlotDown : btlui::kSlotIdle, true);
            else {
                if (a->enemy) // monsters fade out over 20 frames (mdl_set_alpha(.., 0, 0x14)), this frame's mdl_put the first
                    a->fading = true, a->alpha = std::max(0.0f, a->alpha - 1.0f / 20.0f);
                playSlot(app, *a, btlui::kSlotHit, a->enemy ? btlui::kSlotIdle : btlui::kSlotDown, true);
            }
        } else if (h.amount > 0 && a->slot != btlui::kSlotGuard)
            playSlot(app, *a, btlui::kSlotHit, btlui::kSlotIdle, true);
    }
    // The calcs' sounds (__effgo in btlcalc_*, a target at a time; each call its own)
    // (_btlcalc_prc 21989-22000 calls the calc once a target and each call plays its own __effgo: an area action
    // starts as many copies as it has targets, stacking - the engine overlaps a repeated sound, 16 slots)
    std::vector<uint32_t> sounds;
    auto sound = [&](uint32_t id) { sounds.push_back(id); };
    auto healSound = [&](int healed) { sound(healed < 2000 ? 0x57 : healed < 5000 ? 0x58 : 0x59); }; // (by the HP healed)
    bool areaSounded = false;
    auto calcSound = [&](int calc, const cr::BattleHit& h, int user, int ue, bool area, int element) {
        const int t = h.target;
        switch (calc) {
        case 0: // 0404 (22104-22132): fended off (type 6) 0x5d; any other result - a miss, no damage, the
            // invincible's 0 too - a critical 0x56, the weapon's element 0x74 + it, else 0x53..0x55
            if (h.type == cr::kHitGuard) sound(0x5d);
            else sound(h.type == cr::kHitCritical ? 0x56 : ue > 0 ? 0x74 + uint32_t(ue) : 0x53 + uint32_t(b.rules.random(3)));
            break;
        case 1: // 0406 (22252-22273): whenever the damage is 0 or more - an element's gene 0x64 + 2e a target,
            // its burst over a side (scope 5) 0x65 + 2e once; actions 0x1b2 / 0x1b3 none
            if (element > 0 && h.amount >= 0 && b.turn.action != 0x1b2 && b.turn.action != 0x1b3) {
                if (!area) sound(0x64 + 2 * uint32_t(element));
                else if (!areaSounded) sound(0x65 + 2 * uint32_t(element)), areaSounded = true;
            }
            if (b.turn.action == 0x7a || b.turn.action == 0xe0) sound(0x6f); // (22200-22202: the poison's, every target)
            if (element > 0) // (FUN_00029ce8, 22211 / 23470-23492: each user's weapon takes the element - a sound a user a target)
                for (int k : b.turn.actors)
                    if (k >= 0) sound(0x71 + uint32_t(element));
            break;
        case 2: case 3: case 4: case 5: case 6: sound(0x60); break; // 0407 .. 0411
        case 7: if (t != user) sound(0x6d); break;                   // 0412
        case 8: // 0413: the one drained 0x6f, the drinker as healed
            if ((t < 2) != (user < 2)) sound(0x6f);
            else if (h.amount < 0) healSound(-h.amount);
            break;
        case 12: // 0417 (22803-22822): action 0xe8's area burst sounds 0x70 with the first target's heal alone (param_3 0,
            // a figure not 0), the rest as healed
            if (b.turn.action == 0xe8) { if (&h == &b.turn.hits.front() && h.amount != 0) sound(0x70); }
            else if (h.amount < 0) healSound(-h.amount);
            break;
        case 15: case 17: if (h.amount < 0) healSound(-h.amount); break; // 0420, 0422
        case 13: case 16: case 18: case 22: sound(0x6c); break;      // 0418, 0421, 0423, 042700
        case 14: sound(0x59); break;                                 // 0419
        case 19: sound(0x71); break;                                 // 0424
        case 23: sound(0x6c); break;                                 // 042701
        case 24: sound(0x79); break;                                 // 0428
        case 25: if (element > 0) sound(0x71 + uint32_t(element)); break; // zokusei_chr1 (23536-23538)
        case 26: sound(0x78); break;                                 // 030205
        case 27: case 28: case 29: case 30: case 32: case 33: case 34: case 35: case 36: sound(0x6e); break; // 030206 .. 0602
        case 31: sound(0x6f); break;                                 // 030210
        default: break;
        }
    };
    // The calcs' effects (eff3d_set_btl in btlcalc_*)
    const cr::BattleActionDef* calcAct = app.battleActions.get(b.turn.action);
    if (calcAct && calcAct->calc == 10) sound(0x53 + uint32_t(b.rules.random(3))); // 0415: once, after its effects
    if (const cr::BattleActionDef* act = calcAct) {
        const int user = b.turn.actors[0];
        const int ue = user >= 0 ? b.rules.f[size_t(user)].element : 0;
        bool area = false;
        for (const cr::BattleHit& h : b.turn.hits) {
            using namespace effects;
            const int t = h.target;
            int id = -1;
            switch (act->calc) {
            case 0: // btlcalc_0404 (22104-22132): the element's hit, or the plain / critical one - for every
                // result but the fended off (type 6: its sound only); a miss, no damage or the invincible's 0
                // still jolt and show it
                if (h.type == cr::kHitGuard) break;
                id = h.type == cr::kHitCritical ? kCritical : ue > 0 ? 0x25 + 3 * ue : kHit;
                startQuake(app, 3, 100, 0, 5, false); // and the screen jolts (StartQuake(3, 100, 0, 5))
                break;
            case 1: // 0406 (22252-22273): elemental genes - one burst over a whole side (scope 5), else on each
                // target; the jolt, the effect and the sound whenever the damage is 0 or more (0x1b2 / 0x1b3 the jolt only)
                if (h.amount < 0) break;
                startQuake(app, 3, 100, 0, 5, false);
                if (b.turn.action == 0x7a || b.turn.action == 0xe0) spawnEffect(app, kDrain, t); // (22200: the poison's 0x25)
                if (act->element <= 0 || b.turn.action == 0x1b2 || b.turn.action == 0x1b3) break;
                if (act->scope == 5) {
                    if (!area) spawnEffectAt(app, 0x24 + 3 * act->element, {500, 0, t < 2 ? 523.0f : 472.0f});
                    area = true;
                } else
                    id = kGene + 3 * act->element;
                break;
            case 2: case 3: case 4: case 5: case 6: id = kFixed; break;
            case 9: break;          // 0414 (22605-22626): no effect, no sound
            case 10: id = 0x18; break; // 0415 (22628-22681): 0x18 on each target, by its size
            case 7: id = t == user ? -1 : kSacrifice; break;
            case 8: id = (t < 2) == (user < 2) ? kHeal : kDrain; break;
            case 12: // 0417: action 0xe8 one burst 0x30 at the field's middle, on the user's side (once), else each healed
                if (b.turn.action == 0xe8) { // (the first target's heal not 0: 22806-22816)
                    if (!area && &h == &b.turn.hits.front() && h.amount != 0) spawnEffectAt(app, 0x30, {500, 0, user < 2 ? 523.0f : 472.0f});
                    area = true;
                } else
                    id = kHeal;
                break;
            case 13: case 14: case 15: case 16: case 17: case 18: case 22: case 23: case 35: case 36: id = kHeal; break;
            case 19: id = kRevive; break;
            case 24: id = kAnalyze; break;
            case 25: id = act->element > 0 ? 0x31 + act->element : -1; break;
            case 26: id = kBuff; break;
            case 27: case 28: case 29: case 30: case 32: case 33: case 34: id = kStatus; break;
            case 31: id = kDrain; break;
            default: break;
            }
            if (id >= 0) spawnEffect(app, id, t);
            calcSound(act->calc, h, user, ue, act->scope == 5, act->element);
            if (h.fell && t >= 2) { // btlcalc_chk_dead: monsters without strong growth burst
                const cr::Fighter& f = b.rules.f[size_t(t)];
                if (f.def && !f.def->strongGrowth) spawnEffect(app, kFall, t), app.sound.play(0x5e);
            }
        }
    }
    for (uint32_t id : sounds) app.sound.play(id);
    if (b.rules.breakStartSound) b.rules.breakStartSound = false, app.sound.play(0x7a); // (btlbreak_set's first event: __effgo 0x7a)
    if (b.rules.breakGauge != b.gaugeShown && b.rules.breakGauge != 0 && (b.gaugeShown == 0 || (b.gaugeShown > 0) != (b.rules.breakGauge > 0)))
        b.breakPop = 5.0f; // btlbreak_set: the label pops when a side takes the Break
}

// btlbreak_effect_init / _prc: two white stripes at 30 degrees (alpha up to 152), "Player" and
// "Enemy" sliding along them (window_hd (704, 328) / (864, 328), 160 x 104), "BREAK!!" (512, 432,
// 512 x 72) and "The battle situation changed" (512, 504, 512 x 32) sliding in from opposite
// sides on 480 sin(t): 5 frames in, 30 held (at 15 the other side takes the Break, sound 0x7a),
// 5 out (sound 0x48, or 0x49 when the enemies hold it). Sound 0x47 as it starts.
void startBreakFx(App& app) {
    App::Battle::BreakFx& fx = app.battle.breakFx;
    fx = App::Battle::BreakFx();
    fx.on = true;
    app.sound.play(0x47);
}
bool stepBreakFx(App& app) {
    App::Battle& b = app.battle;
    App::Battle::BreakFx& fx = b.breakFx;
    const float deg = 3.14159265f / 180.0f;
    if (fx.state == 0) {
        fx.t += 18;
        fx.slide = int(480.0f * std::sin(float(fx.t) * deg));
        fx.alpha = std::min(152, fx.alpha + 64);
        fx.pos += 96;
        if (fx.t >= fx.limit) fx.t = 0, fx.limit = 30, fx.state = 10;
    } else if (fx.state == 10) {
        ++fx.t;
        if (fx.t == fx.limit / 2) {
            b.rules.takeBreak();
            b.breakPop = 5.0f;
            app.sound.play(0x7a);
        }
        if (fx.t >= fx.limit) {
            fx.t = 0, fx.limit = 90, fx.state = 0x3e6;
            app.sound.play(b.rules.breakGauge < 1 ? 0x49 : 0x48);
        }
    } else if (fx.state == 0x3e6) {
        fx.t += 18;
        fx.slide = int(480.0f * std::sin(float(fx.t) * deg) + 480.0f);
        fx.alpha = std::max(0, fx.alpha - 64);
        fx.pos += 96;
        if (fx.t >= fx.limit) fx.state = 999;
    } else
        return true;
    return false;
}
void drawBreakFx(App& app, cr::MenuPainter& m) {
    const App::Battle::BreakFx& fx = app.battle.breakFx;
    if (!fx.on) return;
    const float a = float(fx.alpha) / 255.0f, white[4] = {1, 1, 1, a};
    if (app.renderer.phoneLayout()) { // 2.2.0 (the Retina path): the stripes into the iPhone screen's
        // corners ((0, 160)-(280, 0)-(0, 216)-(376, 0), (160, 320)-(480, 140)-(256, 320)-(480, 192)),
        // "Player" at (pos cos 30 + 130, 10 - pos sin 30), "Enemy" at (234 - pos cos 30, pos sin 30
        // + 208), "BREAK!!" (528, 432, 480 x 72) at (slide - 480, 120), the line (528, 504, 480 x 32)
        // at (480 - slide, 192). Android 1.1.1's btlbreak_effect_prc (0x3ccb0): the first stripe and "Player"
        // (- ex, - ey) into the phone's top left, the second and "Enemy" (+ ex, + ey) into its bottom right
        // (decomp 22999-23027; the labels' fsub / fadd at 0x3ce44 / 0x3ce90); "BREAK!!" and the line centred
        const float ex = androidEdgeX(app), ey = androidEdgeY(app);
        for (float x = 0; x < 480; x += 2) {
            const float top1 = 160 - 160 * x / 280, bot1 = 216 - 216 * x / 376;
            if (bot1 > top1 && bot1 > 0) m.quad(x + 16 - ex, std::max(top1, 0.0f) + 32 - ey, 2, bot1 - std::max(top1, 0.0f), white, white);
            if (x >= 160) {
                const float top2 = std::max(140.0f, 320 - 180 * (x - 160) / 320);
                const float bot2 = x < 256 ? 320 : std::max(192.0f, 320 - 128 * (x - 256) / 224);
                if (bot2 > top2) m.quad(x + 16 + ex, top2 + 32 + ey, 2, bot2 - top2, white, white);
            }
        }
        const float c = std::cos(30 * 3.14159265f / 180), s = std::sin(30 * 3.14159265f / 180), pos = float(fx.pos);
        m.piece(pos * c + 130 + 16 - ex, 10 - pos * s + 32 - ey, 704, 328, 160, 104);
        m.piece(234 - pos * c + 16 + ex, pos * s + 208 + 32 + ey, 864, 328, 160, 104);
        m.piece(float(fx.slide) - 480 + 16, 120 + 32, 528, 432, 480, 72);
        m.piece(480 - float(fx.slide) + 16, 192 + 32, 528, 504, 480, 32);
        return;
    }
    // tex2d -> menu units: + (16, 32). The stripes as 2-unit columns between their edges
    for (float x = -16; x < 496; x += 2) {
        const float top1 = 128 - 160 * (x + 16) / 280, bot1 = 184 - 216 * (x + 16) / 376;
        if (bot1 > top1 && bot1 > -32) m.quad(x + 16, std::max(top1, -32.0f) + 32, 2, bot1 - std::max(top1, -32.0f), white, white);
        if (x >= 176) {
            const float top2 = std::max(172.0f, 352 - 180 * (x - 176) / 320);
            const float bot2 = x < 272 ? 352 : std::max(224.0f, 352 - 128 * (x - 272) / 224);
            if (bot2 > top2) m.quad(x + 16, top2 + 32, 2, bot2 - top2, white, white);
        }
    }
    const float c = std::cos(30 * 3.14159265f / 180), s = std::sin(30 * 3.14159265f / 180), pos = float(fx.pos);
    m.piece(pos * c + 130 - 16 + 16, 10 - pos * s - 32 + 32, 704, 328, 160, 104);
    m.piece(234 - pos * c + 16 + 16, pos * s + 208 + 32 + 32, 864, 328, 160, 104);
    m.piece(float(fx.slide) - 496 + 16, 114 + 32, 512, 432, 512, 72);
    m.piece(464 - float(fx.slide) + 16, 186 + 32, 512, 504, 512, 32);
}

// The enemies are down (btl_main 1000): the victory pose and tune, then the results
// btl_main 1000 / 0x3e8: ten frames first, the battle's music fading out over them unless the
// victory tune (var 59) is the battle's own (var 58); then 0x3e9 - victoryShown
// _btlvoice_special_busy (79183): in the story fights 0x104..0x106, 0x118..0x11a, 300, 0x12e, 0x140, 0x142 and 0x176
// btl_main 799 holds the victory while a battle line plays (6185, then 1000 at 5961)
bool battleLineHolds(const App& app) {
    static constexpr int kGroups[] = {0x104, 0x105, 0x106, 0x118, 0x119, 0x11a, 300, 0x12e, 0x140, 0x142, 0x176};
    const int g = app.battle.start.group;
    return std::find(std::begin(kGroups), std::end(kGroups), g) != std::end(kGroups) && app.sound.battleLinePlaying();
}
void battleWon(App& app) {
    App::Battle& b = app.battle;
    b.phase = App::Battle::Won;
    b.phaseFrames = 0;
    b.wonTap = false;
    const auto v58 = app.game.vars.find(58), v59 = app.game.vars.find(59);
    const int battleTune = v58 != app.game.vars.end() ? v58->second : 999, tune = v59 != app.game.vars.end() ? v59->second : 10;
    if (battleTune != tune) playBgm(app, 1u << 26); // (__bgmgo(0x4000000): out over 10 frames)
}
void victoryShown(App& app) {
    App::Battle& b = app.battle;
    btlvoice::victory(app); // btl_main 0x3e9
    int& bank = app.game.walkExp[size_t(fieldRoute(app))]; // skill 174's walking EXP joins the battle's
    if (!b.settled) b.rules.expGained += bank, bank = 0;   // (before the Apples double it)
    settleBattle(app);
    { // var 59: the victory tune (10 for random encounters) - none when it's the battle's own (var 58), the battle's
        // music played on, or 998, nothing (btl_main 0x3e9; 0x3e8 faded the battle's out - battleWon - as for any other)
        const auto v58 = app.game.vars.find(58), v59 = app.game.vars.find(59);
        const int battleTune = v58 != app.game.vars.end() ? v58->second : 999, tune = v59 != app.game.vars.end() ? v59->second : 10;
        if (battleTune != tune && tune != 998) playBgm(app, uint32_t(tune >= 0 && tune < 29 ? tune : 10));
    }
    for (int k = 0; k < 2; ++k)
        if (App::Battle::Actor* a = battleActor(app, k); a && b.rules.f[size_t(k)].alive()) {
            a->yaw = a->wantYaw = a->homeYaw;
            a->hidden = false;
            playSlot(app, *a, btlui::kSlotWin);
        }
    setBattleCamera(app, b.rules.pair ? 0x47 : b.rules.soloMember() + 0x45); // (btl_main 0x3e9)
    setBanner(app, sysText(app, 57007), 60);                                    // font_set_utf16(11, 6, 7, 60)
}

// btl_main 8000 -> 1000: a battle with a strong-growth monster (G+0xa4b), won in any formation but
// 2, shows the boss's end first - the camera on it (the formation's 0x35th, m105a's 0x34th), the
// fallen monsters' down motion (btlanm_boss_dead_anim), the pair out of sight. m102 .. m105a
// (0x3e3 .. 0x3e6): a quake and white, the boss gone under it, the pair back; any other (0x3de):
// its down motion played, then it fades (effect 0x1b, sound 0x5f) and 40 frames pass (999). Then
// the victory (battleWon: the Won phase is 1000, its 10 frames)
void battleVictory(App& app) {
    App::Battle& b = app.battle;
    bool boss = false;
    for (int k = 2; k < 5; ++k)
        if (const cr::Fighter& f = b.rules.f[size_t(k)]; f.present && f.def && f.def->strongGrowth) boss = true;
    App::Battle::Actor* m2 = battleActor(app, 2);
    if (!boss || b.formation == 2 || !m2) return battleWon(app);
    b.phase = App::Battle::BossDown;
    b.phaseFrames = 0;
    b.bossModel = m2->modelId;
    // (btl_main 8000, 5970-5974: +0xae0 = btlanm_get_max_frm(2, its model, 6) + 20 before the camera - its
    // 10000 turns over the fall)
    const LoadedModel& lm2 = b.models[m2->model];
    const int fall = battleAction(lm2, realSlot(lm2, btlui::kSlotDown));
    b.camHold = (fall >= 0 ? int(lm2.actions[size_t(fall)].duration) - 1 : 0) + 20;
    setBattleCamera(app, b.formation + (b.bossModel == 12 ? 0x34 : 0x35));
    for (App::Battle::Actor& a : b.actors) {
        if (a.fighter >= 2 && !b.rules.f[size_t(a.fighter)].alive() && a.slot != btlui::kSlotDown) playSlot(app, a, btlui::kSlotDown, -3);
        if (a.fighter >= 0 && a.fighter < 2 && b.rules.f[size_t(a.fighter)].alive()) a.hidden = true;
    }
    b.bossWait = int(actorDuration(app, *m2)) - 1 + 20; // (btlanm_get_max_frm(2, .., 6) + 20)
}

void stepBossDown(App& app) {
    App::Battle& b = app.battle;
    const int f = b.phaseFrames, m = b.bossModel;
    App::Battle::Actor* boss = battleActor(app, 2);
    if (m < 9 || m > 12) { // 0x3de, then 999's 39 frames and 1000's 10
        if (b.bossWait > 0 && --b.bossWait < 2) {
            b.bossWait = -39; // (999 (6643-6648) counts +0xae0 40 down to 1: 39 frames; 1000's 10 are the Won phase's own)
            if (boss) boss->fading = true, spawnEffect(app, 0x1b, 2);
            app.sound.play(0x5f);
        } else if (b.bossWait < 0 && ++b.bossWait == 0) battleWon(app);
        return;
    }
    // m102, m103, m104, m105a: the white's frames in and out, when the boss goes, the end
    static const int kWhite[4] = {60, 66, 104, 60}, kWhiteMs[4] = {1000, 700, 1000, 3500}, kGone[4] = {90, 90, 130, 135},
                     kBack[4] = {100, 100, 140, 140}, kEnd[4] = {130, 130, 170, 170};
    const int k = m - 9;
    if (f == 1) {
        app.sound.play(0xbe);
        if (m != 12) app.sound.play(0x62);
        startQuake(app, 3, 0, 100, 2, true);
    }
    if (f == kWhite[k]) setFlash(app, 0, 255, kWhiteMs[k]);
    if (f == kGone[k]) {
        if (boss) boss->hidden = true;
        endQuake(app, 3, 100, 0, 2);
    }
    if (f == kBack[k]) {
        app.sound.play(0xeb);
        setFlash(app, 255, 0, 2000);
        setBattleCamera(app, b.rules.pair ? 0x47 : b.rules.soloMember() + 0x45, -100); // (btl_main 6503: actor -100, one step of its turn)
        for (App::Battle::Actor& a : b.actors)
            if (a.fighter >= 0 && a.fighter < 2 && b.rules.f[size_t(a.fighter)].alive()) a.hidden = false;
    }
    if (f == kEnd[k] + 1) battleWon(app); // (999's frame - +0xae0 1 - then 1000, whose 10 frames are the Won phase's)
}

void endRound(App& app) {
    App::Battle& b = app.battle;
    if (b.rules.outcome() == 1) { // _btlact_escape's 99: btl_main 700 goes to 9000 at once (2.2.0 decomp 6191-6223 ->
        b.phase = App::Battle::Fled; // 6037) - no round's end (statuses, poison), no wait before the black
        b.phaseFrames = 0;
        settleBattle(app);
        b.exit = 1;
        return;
    }
    // btl_main 799 (2.2.0 decomp 6161-6185): btlord_chk decides a win (2: chk_karaok_end, the victory) or a loss (3:
    // 0x4b0) before 800 - the round's end (btlcalc_status_prc in 899, roundStatuses) runs only for a battle still going
    for (int k = 0; k < 2; ++k) // the guard pose ends with the round: played to its end, then the idle (nextanm 0)
        if (App::Battle::Actor* a = battleActor(app, k); a && a->slot == btlui::kSlotGuard) endIntoIdle(*a);
    for (int i = 0; i < 5; ++i) b.shownHp[i] = b.rules.f[size_t(i)].hp, b.shownMp[i] = b.rules.f[size_t(i)].mp;
    switch (b.rules.outcome()) {
    case 2: // won: the victory pose and tune, then the results (btl_main 0x44b) - a story boss's last word first (8000)
        if (battletalk::end(app)) b.phase = App::Battle::WinTalk, b.phaseFrames = 0;
        else if (battleLineHolds(app)) b.phase = App::Battle::WinTalk, b.phaseFrames = 0, b.waitLine = true;
        else battleVictory(app);
        break;
    case 3: // lost (0x4b0): the battle's music out over 10 frames, then (0x4b1) the defeat tune and "... lost the battle"
        battleLost(app);
        break;
    case 1:
        b.phase = App::Battle::Fled;
        b.phaseFrames = 0;
        settleBattle(app);
        break;
    default: // btl_main 800 -> 899: thirty frames on the formation's camera (btlcamera_set(formation - 2)), then
        // the commands (400) and chk_karaok_between
        // (0x320, decomp 6131-6154: the pair standing - not getting up, slot 7 - and formation 2's first two
        // monsters back to their idles, mdl_set_act_nextanm 0: a cast's or guard's loop ends here - the clip
        // plays on to its end, then the idle)
        for (int k = 0; k < (b.formation == 2 ? 4 : 2); ++k)
            if (App::Battle::Actor* a = battleActor(app, k); a && b.rules.f[size_t(k)].alive() && a->slot != btlui::kSlotRise)
                endIntoIdle(*a);
        b.phase = App::Battle::RoundEnd;
        b.phaseFrames = 0;
        b.introStep = 899;
        b.member = 0;
        b.commandSaid[0] = b.commandSaid[1] = false; // +0xafc / +0xafd
        setBattleCamera(app, std::max(0, b.formation - 2));
        break;
    }
}

void battleLost(App& app) {
    App::Battle& b = app.battle;
    b.phase = App::Battle::Lost;
    b.phaseFrames = 0;
    b.lostTap = false;
    playBgm(app, 1u << 26); // (btl_main 0x4b0: __bgmgo(0x4000000); 0x4b1 plays 0x1a)
}

// btl_main 899 with +0xae0 at 28 (6115-6120), F+5: btlcalc_status_prc - poison, the falls to it, regeneration's chimes,
// the boss rules. A side down to it: status_prc sets 1000 / 0x4b0 (+0xae0 10) itself (24753-24760), from the next frame
void roundStatuses(App& app) {
    App::Battle& b = app.battle;
    battletalk::rules(app);  // (status_prc's boss rules as the round ends)
    b.rules.endRound();
    for (int i : b.rules.roundPoisoned) { (void)i; app.sound.play(0x5a); } // (btlcalc_status_prc 24690-24693: each poisoned one)
    for (int t : b.rules.roundFell) // (btlcalc_chk_dead 24541-24548 at 24748: a fall to poison as one to a blow)
        if (App::Battle::Actor* a = battleActor(app, t)) {
            const cr::Fighter& f = b.rules.f[size_t(t)];
            const cr::MonsterDef* def = a->enemy ? f.def : nullptr;
            if (def && def->strongGrowth) playSlot(app, *a, btlui::kSlotHit, def->size == 1 ? btlui::kSlotDown : btlui::kSlotIdle, true);
            else {
                if (a->enemy) a->fading = true, a->alpha = std::max(0.0f, a->alpha - 1.0f / 20.0f);
                playSlot(app, *a, btlui::kSlotHit, a->enemy ? btlui::kSlotIdle : btlui::kSlotDown, true);
            }
            if (t >= 2 && def && !def->strongGrowth) spawnEffect(app, effects::kFall, t), app.sound.play(0x5e);
        }
    for (int k = 0; k < b.rules.roundChimes; ++k) app.sound.play(0x12);
    for (int i = 0; i < 5; ++i) b.shownHp[i] = b.rules.f[size_t(i)].hp, b.shownMp[i] = b.rules.f[size_t(i)].mp;
    // (won only by the round's end - the poison took the last -: 1000 at once, past chk_karaok_end's last word and the
    // boss's fall (0x3de / 0x3e3); 1000's / 0x4b0's first frame the next - the phase's frame 0 there)
    const int o = b.rules.outcome();
    if (o == 2) battleWon(app), b.phaseFrames = -1;
    else if (o == 3) battleLost(app), b.phaseFrames = -1;
}

// How far a page slides: 320 in iOS 2.2.0 (__menub_mainPrc 0x17920: +0x38 by 0x50 to 0x140); Android
// 1.1.1's _menub_mainPrc takes 480 (a quarter a frame) on a Retina, iPad or 720 x 480 screen, 320 below -
// its iPhone screen is centred on a wider phone. The Android layout is a 720-tall phone's: 480, 120 a frame
int battleSlideDistance(const App& app) { return app.renderer.androidScreen() ? 480 : 320; }

// The left HUD goes out while a talk runs, as the results open and while Options is up (stepMenuView)
static bool battleHudOut(const App& app) {
    const App::Battle& b = app.battle;
    const bool optionsOut = b.optionsOut && (b.optionsDue || app.optionsOpen); // (stepMenuView clears it first)
    return battletalk::on(app) || b.phase == App::Battle::Results || optionsOut;
}

// The menus step at the battle's 20 frames a second; drawn between two, a slide is shown the part of its next
// step that has gone (the original's four steps kept, no 20 Hz stepping at 60 / 120 Hz; metastigma's fork, PR #12)
static float battleSubFrame(const App& app) { return std::clamp(app.battle.clock * float(kFramesPerSecond), 0.0f, 1.0f); }
static float battleMenuSlide(const App& app) {
    const App::Battle& b = app.battle;
    const float dist = float(battleSlideDistance(app)), step = dist / 4 * battleSubFrame(app);
    float slide = float(b.slide);
    if (b.viewState == 1) slide -= step;      // coming in
    else if (b.viewState == 3) slide += step; // going out
    return std::clamp(slide, 0.0f, dist);
}
static float battleHudSlide(const App& app) {
    const float step = 120 * battleSubFrame(app);
    return std::clamp(float(app.battle.hudSlide) + (battleHudOut(app) ? step : -step), 0.0f, 480.0f);
}

// __menub_mainPrc's slides: the page shown follows the logic's - it goes out (a quarter a frame), is held
// out a while (Defend's 20 frames), and the next comes in (state 1's sound 0x22 for the first page); with
// none to show (a talk, the round, Options) it stays out. The left HUD (+0x3c, 11767-11775) goes 480 to
// the left, 120 a frame, while a talk runs (__menub_karaok_on) and comes back the same way after
void stepMenuView(App& app) {
    App::Battle& b = app.battle;
    App::Battle::MenuView& v = b.view;
    // (and as the results open: btl_main 0x44b's _menub_main_set_result, 2.2.0 decomp 13180-13195, sends the two
    // windows from x 0 to -480 over 4 frames)
    // (Options: 0x3e9 clears the karaok flag once IsActiveOptionMenu is false - the first page comes in again)
    if (b.optionsOut && !b.optionsDue && !app.optionsOpen) b.optionsOut = false;
    const bool hudOut = battleHudOut(app);
    b.hudSlide = hudOut ? std::min(480, b.hudSlide + 120) : std::max(0, b.hudSlide - 120);
    // the lists' rows (MuScrList_Proc: scrlist:: - the ease, a flick; the focus row follows them, SE 1 as it changes)
    if ((b.menu == App::Battle::Genes || b.menu == App::Battle::Items) &&
        scrlist::frame(b.listScroll, b.page, b.pick, int(b.picks.size())))
        menuSound(app, se::kListFocus);
    const int dist = battleSlideDistance(app);
    const int want = b.phase == App::Battle::Command && !battletalk::on(app) && !app.optionsOpen && !b.optionsDue ? b.page : -1;
    auto live = [&]() { // the page as the logic has it
        v.menu = b.menu, v.cursor = b.cursor, v.member = b.member, v.pick = b.pick, v.listScroll = b.listScroll;
        v.confirm = b.confirm, v.targetAction = b.targetAction, v.pair = b.rules.pair, v.picks = b.picks;
        v.pickGroup = b.pickGroup;
    };
    if ((b.viewState == 1 || b.viewState == 2) && v.page != want) b.viewState = 3;
    switch (b.viewState) {
    case 1: // coming in
        live();
        b.slide = std::max(0, b.slide - dist / 4);
        if (b.slide == 0) {
            b.viewState = 2;
            if (v.menu == App::Battle::Top) app.sound.play(0x46); // (__menub_mainPrc 1 -> 2, 11914: __effgo(0x46) - the top menu in place)
        }
        return;
    case 2: live(); return;
    case 3: // going out
        b.slide = std::min(dist, b.slide + dist / 4);
        if (b.slide < dist) return;
        if (b.guardDue) battleGuardDue(app); // (0x66 case 4: Defend's guard as its page is out)
        b.viewState = b.slideHold > 0 ? 4 : 0;
        if (b.viewState == 4) return;
        break;
    case 4: // held out
        if (--b.slideHold > 0) return;
        b.viewState = 0;
        break;
    default:
        if (b.optionsDue) { // (state 3 -> SetOptionMenu, 0x3e9: the page out, Options up)
            b.optionsDue = false;
            v.page = -1;
            openOptions(app, 0);
            return;
        }
        if (v.page == want || want < 0) { // nothing new: out
            v.page = -1;
            ++b.menuGone;
            return;
        }
        break;
    }
    b.slide = dist; // out: the next page (or none)
    b.slideHold = 0;
    b.menuGone = 0;
    v.page = want;
    if (want < 0) return;
    live();
    b.viewState = 1;
    // the escape question (state 3 -> 800, 12652): 57015 in the top banner (slot 11), kept there while it is
    // asked (0x321 holds the timer at 0x14) - gone as it is answered
    if (v.menu == App::Battle::EscapeAsk) setBanner(app, sysText(app, 57015), 1 << 20);
}

// Taps and keys are taken once the page is in (and the logic's page is the one shown)
bool battleMenuReady(const App& app) {
    const App::Battle& b = app.battle;
    return b.viewState == 2 && b.view.page == b.page;
}

// A frame point in battleClick's units: rx from the right-hand group, cx from the centred screen, my
void battlePoint(const App& app, float px, float py, float& rx, float& cx, float& my) {
    float lx, ly;
    app.renderer.toLogical(px, py, lx, ly);
    const float uiX = app.renderer.uiX(), rightX = app.renderer.phoneLayout() ? uiX : 2 * uiX;
    rx = (lx - rightX) / 2, cx = (lx - uiX) / 2, my = ly / 2;
}

// The lists' touch in their units (the battle's MuScrList: tex2d, battleClick's less btlui::kListDx / kListDy) - a
// battle frame at a time (scrlist::)
double battleListClock(const App& app) { return app.battle.listScroll.lastT + 1.0 / 20; }

// The lists' focus moved (keys, a drag, the gauge): __effgo(1) as another row comes to the line
void battleListFocus(App& app, int to) {
    App::Battle& b = app.battle;
    const int n = int(b.picks.size()), before = b.pick;
    b.pick = std::clamp(to, 0, std::max(0, n - 1));
    if (b.pick != before) menuSound(app, se::kListFocus);
}

// 0x385's plates: plate i's box (0xd0, 0x118 - 48 (n - i), 0xfc, 0x28) and the column FUN_0001bff4 tests
// (0xd0, 0x118 - 48 n, 0xfc, 48 n + 0x20) - in battleClick's units
int battlePlateAt(const App& app, float rx, float my) {
    const int n = int(app.battle.picks.size());
    for (int i = 0; i < n; ++i) {
        const float y = btlui::kPlateBottom - 48.0f * float(n - i);
        if (rx >= btlui::kPlateX && rx <= btlui::kPlateX + 0xfc && my >= y && my <= y + 0x28) return i;
    }
    return -1;
}
bool battlePlateColumn(const App& app, float rx, float my) {
    const float n = float(app.battle.picks.size());
    return rx >= btlui::kPlateX && rx <= btlui::kPlateX + 0xfc && my >= btlui::kPlateBottom - 48 * n && my <= btlui::kPlateBottom + 0x20;
}

// A touch going down on a battle page (main.cpp's mouse-down): where it started
void battlePressDown(App& app, float px, float py) {
    App::Battle& b = app.battle;
    App::Battle::Touch& t = b.touch;
    t = App::Battle::Touch();
    t.down = true, t.page = b.page;
    float rx, cx, my;
    battlePoint(app, px, py, rx, cx, my);
    t.sx = rx, t.cx = cx, t.sy = my;
    const float lx = rx - btlui::kListDx, ly = my - btlui::kListDy;
    if (b.menu == App::Battle::Genes || b.menu == App::Battle::Items) { // (MuScrList_Proc: the gauge, else the drag area)
        const int n = int(b.picks.size());
        scrlist::ready(b.listScroll, b.page, b.pick);
        scrlist::press(b.listScroll, lx, ly, n, battleListClock(app));
        if (scrlist::follow(b.listScroll, b.pick, n)) menuSound(app, se::kListFocus);
    }
    if (b.menu == App::Battle::Targets) t.mode = battlePlateColumn(app, rx, my) ? 1 : 2; // (FUN_0001bff4)
}

// The held touch, a battle frame at a time (__menub_mainPrc: MuScrList_Proc for the lists; 0x385's
// FUN_0001bff4 / pad_chk_box0 / FUN_00017668 for the targets)
void battleTouchStep(App& app) {
    App::Battle& b = app.battle;
    App::Battle::Touch& t = b.touch;
    const bool held = t.down && app.press.down && app.press.screen == kPressBattle && t.page == b.page &&
                      b.phase == App::Battle::Command && battleMenuReady(app);
    if (!held) { // (FUN_00017668 finds no touch: +0xf0 back on the screen's centre)
        b.pan = 0;
        return;
    }
    float rx, cx, my;
    battlePoint(app, app.press.px, app.press.py, rx, cx, my);
    if (std::fabs(rx - t.sx) > 6 || std::fabs(my - t.sy) > 6) t.dragged = true;
    switch (b.menu) {
    case App::Battle::Genes: case App::Battle::Items: {
        // (MuScrList_Proc case 3: the rows with the finger, pixel for pixel; ComUty_PadChkMove: the gauge held)
        const int n = int(b.picks.size());
        scrlist::move(b.listScroll, rx - btlui::kListDx, my - btlui::kListDy, n, battleListClock(app));
        if (scrlist::follow(b.listScroll, b.pick, n)) menuSound(app, se::kListFocus);
        break;
    }
    case App::Battle::Targets:
        if (battlePlateColumn(app, rx, my)) t.mode = 1; // (FUN_0001bff4: a finger over the plates' column)
        if (t.mode == 1) { // a plate held: the cursor on it, the camera eased there (pad_chk_box0, 12483-12495)
            if (const int i = battlePlateAt(app, rx, my); i >= 0 && i != b.pick) {
                b.pick = i;
                battleTargetCamera(app, true);
            }
            b.pan = 0;
        } else // (FUN_00017668: +0xf0 = the centre + the finger's way from its start, 48 at most either side)
            b.pan = std::clamp(rx - t.sx, -48.0f, 48.0f);
        break;
    default: break;
    }
}

// One 20 Hz battle frame: the actors' motions and moves, the round, the HUD's counters

// FUN_00031820 / FUN_000318f4 (29228-29330, from __menub_mainPut every frame): the party's shown HP / MP
// step toward the value by a fifth of the gap, or by 1 within 4
void rollPartyNumbers(App::Battle& b) {
    auto roll = [](int& shown, int want) {
        const int d = want - shown;
        if (d == 0) return;
        shown += std::abs(d) <= 4 ? (d > 0 ? 1 : -1) : d / 5;
    };
    for (int k = 0; k < 2; ++k) roll(b.rollHp[k], b.shownHp[k]), roll(b.rollMp[k], b.shownMp[k]);
}

void stepBattle(App& app) {
    rollPartyNumbers(app.battle);
    App::Battle& b = app.battle;
    if (SDL_getenv("CR_BATTLE_BANNERLOG")) { // the top banner's changes, by battle frame (the last frame's state)
        static std::string shown;
        static int shownPhase = -1;
        if (b.banner != shown || int(b.phase) != shownPhase)
            std::printf("battle frame %d: phase %d, banner '%s' (%d left), camera %d\n", b.frames, int(b.phase), b.banner.c_str(), b.bannerFrames, b.cam);
        shown = b.banner, shownPhase = int(b.phase);
    }
    b.bannerShown = b.bannerFrames > 0 ? b.banner : std::string(); // (what the last frame set shows from this one)
    ++b.frames;
    ++b.phaseFrames;
    ++app.mdlFrame; // (gac+0x3c6a8)
    stepEffects(app);
    stepSceneEffects(app);
    for (App::Battle::Actor& a : b.actors) {
        const float dur = actorDuration(app, a);
        const cr::BattleAnim an = app.battleData.anim(a.modelId, a.slot);
        // (a new slot: its first frame held through the cross-fade - the model's frame lags the change
        // by it, the move along its window doesn't: btlmove_prc counts on its own)
        if (!a.blend.step(a.action, a.time, 1.0f, b.models[a.model].actions)) a.time += 1.0f;
        if (a.then == -2) { // held on its last frame (a fallen monster)
            a.time = std::max(dur - 1, 0.0f);
        } else if (a.then == -3) { // played once, then held (mdl_set_act_motion_loop mode 2: a boss's end)
            a.time = std::min(a.time, std::max(dur - 1, 0.0f));
        } else if (a.then >= 0) {
            if (a.time >= std::max(dur, 1.0f)) {
                const int next = a.then;
                const bool back = next == btlui::kSlotReturn;
                if (back && b.turnOn && b.attackBackAt > b.turnFrame) { // (this frame's count is yet to come)
                    // the swing's nextanm 0: it stands at its spot till _btlact_attack's count sends it back
                    playSlot(app, a, btlui::kSlotIdle, -1);
                    a.moveFrom = a.moveTo = 0;
                } else if (back) startAttackReturn(app, a); // (a melee gene's: back as its clip ends)
                else playSlot(app, a, next, -1);
                // (the follower already playing - an idle's idle -: mdl_actctl_prc kept the last frame, and
                // _loop only cleared the follower; it shows that frame once more, then starts over)
                if (a.time >= std::max(dur, 1.0f)) a.time = std::max(dur - 1, 0.0f);
                if (!back && next == btlui::kSlotIdle) { // (the yaw is left: the attack's end turns it home)
                    a.pos = a.home;
                    a.moveFrom = a.moveTo = 0;
                }
            }
        } else if (a.loopTo > a.loopFrom && a.time >= float(a.loopTo))
            a.time = float(a.loopFrom) + (a.time - float(a.loopTo));
        else if (a.loopTo <= a.loopFrom && an.loopEnd > an.loopStart && a.time >= float(an.loopEnd))
            a.time = float(an.loopStart) + (a.time - float(an.loopEnd));
        else if (dur > 0 && a.time >= dur)
            a.time = std::fmod(a.time, dur);
        if (a.moveTo > a.moveFrom) {
            const float t = std::clamp((a.time + a.blend.lag() - float(a.moveFrom)) / float(a.moveTo - a.moveFrom), 0.0f, 1.0f);
            a.pos = a.from + (a.to - a.from) * t;
            // btlmove_prc (0x3544c): a setpos_angy move, its wait over, turns the wanted yaw home over the move
            if (a.turnHome && a.time + a.blend.lag() >= float(a.moveFrom)) {
                turnOver(a, a.homeYaw, float(a.moveTo - a.moveFrom));
                a.turnHome = false;
            }
        }
        if (a.fading) a.alpha = std::max(0.0f, a.alpha - 1.0f / 20.0f);
    }
    // The badge's gauge follows the rules' a step every other frame (__menub_mainPut 0x19728, decomp
    // 12797-12805: only while CRView::prc's frame count +0x3c6a8 is even), the pop shrinks
    if (b.gaugeShown != b.rules.breakGauge && (b.steps & 1) == 0) b.gaugeShown += b.gaugeShown < b.rules.breakGauge ? 1 : -1;
    ++b.steps;
    if (b.breakPop >= 1.0f) b.breakPop -= 4.0f / 7.0f;
    if (b.bannerFrames > 0) --b.bannerFrames;
    if (b.bannerFrames == 0 && !b.notices.empty()) { // menub_mainPut: the next queued message
        const cr::BattleNotice n = b.notices.front();
        b.notices.erase(b.notices.begin());
        std::string name; // var 9 the item (Steal Item), else var 0 the fighter
        if (n.fighter < 0) name = itemName(app, -n.fighter);
        else if (const App::Battle::Actor* u = battleActor(app, n.fighter)) name = u->name;
        setBanner(app, sysText(app, 57000 + n.entry, name), btlui::kMessageFrames);
    }
    for (App::Battle::Popup& p : b.popups) // (__dmg_prc: 16 off a frame, the slot freed below 0)
        if (p.on && (p.timer -= 16) < 0) p.on = false;

    battletalk::rules(app);
    if (app.game.flag(battletalk::kFlag)) { // a talk: the script runs (its fades with it), the battle waits
        battletalk::step(app);
        stepMenuView(app);
        turnActors(app);
        stepBattleCamera(app);
        stepQuake(app);
        stepFlash(app);
        return;
    }
    if (app.fadeT < app.fadeFrames) ++app.fadeT; // the screen's fade (stepEvents' while a talk runs)
    // (btl_main 400, 6422-6427: with 0xfff clear, a set 0xffe - the talk's script ending the fight, e.g. j001_d04
    // 0x5535 after 371's third round, 378 / 350's in j005_d05 - is cleared and the battle leaves through 9000:
    // mask, music out, the field; no victory, results or EXP. Video 05 ~955-958 s)
    if (app.game.flag(0xffe) && b.phase != App::Battle::Fled) {
        app.game.setFlag(0xffe, false);
        b.phase = App::Battle::Fled, b.phaseFrames = 30; // (the escape's way out, held still: 9000)
    }
    switch (b.phase) {
    case App::Battle::Intro: // btl_main 10 / 100 / 199 under the encounter's white, then 200, 300 and 400
        if (b.phaseFrames == 1) { // (btl_main 0: see startBattle)
            app.sound.play(b.openSound);
            app.soundLog.push_back(b.openSound);
            playBgm(app, uint32_t(b.openTrack));
        }
        if (b.phaseFrames == kIntroWhite) {
            // 200 (2.2.0 btl_main 0xd34c, decomp 6372-6389): the fade in over 20 frames, the formation's
            // camera held still (actor -1), the 300 counter (+0xae0: 30, formation 2's 60), a strike's or
            // ambush's announcement - var 0 the lead's name (+0xaa), sys 0x36 / 0x37 for 60 frames
            app.fadeGrey = 1, app.fadeFrom = 1, app.fadeTo = 0, app.fadeFrames = 20, app.fadeT = 0;
            setBattleCamera(app, std::max(0, b.formation - 2), -1);
            if (b.start.strike == 1 || b.start.strike == 2) {
                const App::Battle::Actor* lead = battleActor(app, 0);
                setBanner(app, sysText(app, 57053 + b.start.strike, lead ? lead->name : std::string()), 60);
            }
        }
        // 300's first frame (6393-6405): the counter at 29 sets the formation's camera again with actor 0;
        // formation 2's at 59 camera 0x21b instead
        if (b.phaseFrames == kIntroWhite + 1) setBattleCamera(app, b.formation == 2 ? 0x21b : std::max(0, b.formation - 2), 0);
        if (b.introStep == 300 && b.phaseFrames >= kIntroWhite + (b.formation == 2 ? 60 : 30)) {
            // the counter below 1 (and the fade done): 400 next, _chk_karaok_frist - a story battle's talk
            // (flag 0xfff) or the first battle's tutorial holds 400 till it ends
            b.introStep = 400;
            battletalk::first(app);
        } else if (b.introStep == 400) {
            // 400 (6422-6459): ambushed (+0x35874 2) - 500, the enemies' round, no menu and no camera of its
            // own; else +0x2c0 |= 0x200 and 499
            // (6436-6441: 500 runs the frame after 400 sets it, 600 - the first action's init - the frame after that)
            b.introStep = b.start.strike == 2 ? 500 : 499;
        } else if (b.introStep == 500) {
            battleStartRound(app);
            b.roundFirst = true;
        } else if (b.introStep == 499) {
            // __menub_mainPrc 0 the frame after: the top menu and its camera (formation + 0xc)
            b.phase = App::Battle::Command;
            b.phaseFrames = 0;
            battleMenu(app, App::Battle::Top);
        }
        break;
    case App::Battle::WinTalk: // btl_main 8000: the last word said, the victory (or 799 held by the line)
        // (no cap in 2.2.0; 20 s here so an audio device that never drains its stream can't hold the battle for good)
        if (b.waitLine && battleLineHolds(app) && b.phaseFrames < 400) break;
        b.waitLine = false;
        battleVictory(app);
        break;
    case App::Battle::BossDown: stepBossDown(app); break;
    case App::Battle::Acting:
        if (b.breakFx.on) { // the battle waits for it; then the Break's tutorial (0xff2)
            if (stepBreakFx(app)) b.breakFx.on = false, battletalk::tutorial(app, 0xff2);
            break;
        }
        if (!b.turnOn) {
            // btl_main after an action's end (btlact_main's 1): 700 goes to 799 that frame, 799's checks run
            // the next (btlord_chk) and 600 starts the next action on the third (2.2.0 decomp 6190-6240) -
            // two frames more between one action and the next
            if (b.handover > 0) {
                // (btl_main 700, 6189-6230: btlact_main returns 1 the call after the action's 9999 - the
                // tutorial opens on the hand-over's first frame, not the action's last)
                if (b.handover == 2 && b.tutorialDue) battletalk::tutorial(app, b.tutorialDue);
                if (b.handover == 2) b.tutorialDue = 0;
                --b.handover;
                break;
            }
            // btl_main 799: no next action while a message is up or waiting (the round's first comes from
            // 500 / 600 straight)
            if (!b.roundFirst && (!b.notices.empty() || (b.bannerFrames > 0 && b.bannerFrames <= btlui::kMessageFrames))) break;
            // btlord_chk in 799: a side lost the Break - its effect (0x5dc: init in 799, its frames from the next)
            if (b.breakDue) {
                b.breakDue = false;
                startBreakFx(app);
                if (stepBreakFx(app)) b.breakFx.on = false, battletalk::tutorial(app, 0xff2);
                break;
            }
            if (b.roundWait && (b.viewState != 0 || b.menuGone < 2)) break; // the menu goes first
            b.roundWait = false;
            b.roundFirst = false;
            const bool pairWas = b.rules.pair, enemyPairWas = b.rules.enemyPair;
            if (b.rules.nextTurn(app.battleActions, b.turn)) {
                // (the calc ran ahead of the scene: what its chk_dead ended stays until the hit - showHits)
                b.pairHeld = true, b.pairAfterHit = b.rules.pair, b.enemyPairAfterHit = b.rules.enemyPair;
                b.rules.pair = pairWas, b.rules.enemyPair = enemyPairWas;
                b.turnOn = true;
                startTurn(app);
                if (SDL_getenv("CR_BATTLE_TURNLOG")) { // debugging: each action's start and end, by battle frame
                    const App::Battle::Actor *u0 = battleActor(app, b.turn.actors[0]), *u1 = b.turn.actors[1] >= 0 ? battleActor(app, b.turn.actors[1]) : nullptr;
                    std::printf("turn start: battle frame %d, kind %d action %d, actors %d (%s slot %d) %d (%s slot %d), hit %d (strikes %d %d), pair %d/%d, motion %d\n", b.frames,
                                b.turn.kind, b.turn.action, b.turn.actors[0], u0 ? u0->model.c_str() : "-", u0 ? u0->slot : -1, b.turn.actors[1],
                                u1 ? u1->model.c_str() : "-", u1 ? u1->slot : -1, b.hitFrame, b.strikes[0], b.strikes[1], int(b.rules.pair), int(b.rules.enemyPair),
                                app.battleActions.get(b.turn.action) ? app.battleActions.get(b.turn.action)->motion : -1);
                }
            } else // (799 holds only on 0xfff, the message flag and the queue's count - the numbers still up don't: 6157-6160)
                endRound(app);
            break;
        }
        ++b.turnFrame;
        if (b.stageAction) {
            stepStagedCameras(app);
            if (!b.hitsShown) stepStaged(app);
        } else if (b.turn.kind == cr::kCmdAttack && b.turn.actors[0] >= 2) { // btlact_attack 0x76c: m101 .. m103's blows
            const App::Battle::Actor* u = battleActor(app, b.turn.actors[0]);
            const int m = u ? u->modelId : -1, f = b.turnFrame;
            if ((m == 8 && f == 22) || (m == 9 && f == 7) || (m == 10 && f == 30)) app.sound.play(m == 8 ? 0x7f : m == 9 ? 0x80 : 0xcc);
            // (2.2.0 _btlact_attack 0x76c, 11476-11505: m103's frame 0x12 sets effect 0x3f at its node 1204
            // - eff3d_set_with_pos(.., 50%), its own angles (+0x56f 0) - and keeps it on that node while it lasts)
            if (u && m == 10 && f == 18) {
                const size_t n = b.effects.size();
                startEffect(app, b.effects, 0x3f, actorPoint(app, *u, 1204), false, 0.5f, 0.0f);
                keepEffectAngles(app, n);
                b.nodeFx = n < b.effects.size() ? int(n) : -1;
            } else if (u && m == 10 && f > 18 && b.nodeFx >= 0 && b.nodeFx < int(b.effects.size()) && b.effects[size_t(b.nodeFx)].id == 0x3f)
                b.effects[size_t(b.nodeFx)].pos = actorPoint(app, *u, 1204);
        } else if (b.turn.kind == cr::kCmdGene && !b.hitsShown) { // btlact_gene 1000: the bosses' casting sounds
            const App::Battle::Actor* u = battleActor(app, b.turn.actors[0]);
            const int m = u ? u->modelId : -1, f = b.turnFrame; // (m102 .. m105a)
            if ((m == 9 && f == 18) || (m == 10 && f == 30) || (m == 11 && f == (b.turn.action == 433 ? 36 : 44)) || (m == 12 && f == 28))
                app.sound.play(m == 9 ? 0xbd : m == 10 ? 0xdd : m == 11 ? 0xd4 : 0xf1);
        }
        // _btlact_attack 1000 (11318-11338): a member's blow whose init drew variant 2 cuts, as the approach
        // ends (count == que +0x10), to the target's fourth camera - slot x 4 + 0x7b / 0xe3 (the pair's 0x14b)
        if (!b.stageAction && b.turn.kind == cr::kCmdAttack && b.turn.actors[0] >= 0 && b.turn.actors[0] < 2 && b.attackVariant == 2 &&
            b.attackCam2At > 0 && b.turnFrame == b.attackCam2At && !b.turn.hits.empty()) {
            const int slot = enemyCameraSlot(app, firstTarget(b.turn));
            setBattleCamera(app, slot * 4 + (b.rules.pair ? 0x14b : b.turn.actors[0] == 0 ? 0x7b : 0xe3), 0);
        }
        if (!b.hitsShown)
            for (int k = 0; k < 2; ++k)
                if (b.strikes[k] > 0 && b.turnFrame == b.strikes[k]) showStrike(app);
        if (!b.hitsShown && b.turnFrame >= b.hitFrame) {
            if (!b.turn.barriers.empty() && b.bounceAt < 0) {
                // btlact_gene / btlact_item 0x1004: the barriers light up, the users stop; 40 frames
                // on (0x100e) the barrier's side sends it back, and it lands on them
                for (int k : b.turn.barriers) spawnEffect(app, effects::kBuff, k);
                app.sound.play(0x78);
                if (b.turn.kind == cr::kCmdGene) btlvoice::playSide(app, b.turn.barriers[0], 0xa5, 0xa5, 0xa5); // (_btlact_gene 38455: the barrier's side; items none)
                for (int k : b.turn.actors) // (_mdl_set_act(user, 0), 38459 / 39182: a cut to the idle)
                    if (App::Battle::Actor* u = k >= 0 ? battleActor(app, k) : nullptr) playSlot(app, *u, btlui::kSlotIdle, btlui::kSlotIdle, true);
                b.bounceAt = b.turnFrame + 40;
                b.hitFrame = b.bounceAt + 1; // (0x1004 counts 40 and swaps the targets; 0x100e the next frame sets the camera
                                             // and calculates - no glow, no wait: 2.2.0 _btlact_gene decomp 38655-38778)
                hitCamera(app, b.turn, b.turn.barriers[0], false); // (state 1000's camera, on the target, before the barrier check)
            } else {
                if ((b.turn.kind == cr::kCmdGene || b.turn.kind == cr::kCmdItem) && !b.stageAction && !b.turn.cancelled) {
                    // state 1000's camera at the hit (0x100e's on the users, now the targets, after a barrier)
                    const std::vector<int> ts = turnTargets(b.turn);
                    hitCamera(app, b.turn, b.turn.barriers.empty() ? (ts.empty() ? -1 : ts[0]) : b.turn.actors[0], !b.turn.barriers.empty());
                }
                showHits(app);
                if (b.stageAction) stagedHit(app);
            }
        }
        if (!b.stageAction && b.turn.kind == cr::kCmdAttack) {
            // SE 0x51 at count 13: the joint attack's state 1000 (que +0x14; 2.2.0 11342-11347) and slot 10's 0x6a4
            // (11291-11296), while those states last
            if (b.turnFrame == 13 && ((b.attackJoint && 13 <= b.attackBackAt) || (b.shotId == 0x16 && 13 <= b.shotAt))) app.sound.play(0x51);
            stepAttackShot(app);
            // 1000 -> 0x406 as the count reaches que +8: the user back (and the pair's / an enemy pair's second, unless
            // it stood in place for the joint, que +0x14), then slot 3's max frame (+5 for the joint) and 1999's ten
            if (b.attackBackAt >= 0 && b.attackEndAt < 0 && b.turnFrame >= b.attackBackAt && b.hitsShown) {
                const int user = b.turn.actors[0];
                const bool paired = user < 2 ? b.rules.pair : b.rules.enemyPair; // (+0xae8 / +0xaec as the hit's chk_dead left them)
                for (int k = 0; k < (paired && !b.attackJoint ? 2 : 1); ++k)
                    if (App::Battle::Actor* u = b.turn.actors[k] >= 0 ? battleActor(app, b.turn.actors[k]) : nullptr; u && u->approached)
                        startAttackReturn(app, *u);
                b.attackEndAt = b.turnFrame + battleMaxFrame(app, user, btlui::kSlotReturn) + (paired && b.attackJoint ? 5 : 0) + 10;
            }
        }
        // _btlact_gene / _btlact_item 2000's first frame (2.2.0 decomp 38480-38497): each user (que +0x98, the
        // users' copy), alive and not guarding (_btlact_autoguard), gets _mdl_set_act_nextanm(0) - its cast
        // loop let go: the clip plays on to its end, then the idle
        if (b.hitsShown && (b.turn.kind == cr::kCmdGene || b.turn.kind == cr::kCmdItem) && !b.stageAction && !b.turn.cancelled &&
            b.turnFrame == b.hitFrame + 1)
            for (int k = 0; k < 2; ++k) {
                const int who = b.turn.actors[k];
                App::Battle::Actor* u = who >= 0 ? battleActor(app, who) : nullptr;
                if (!u || u->then >= 0 || u->slot == btlui::kSlotIdle) continue; // (a mover's own way)
                const cr::Fighter& fw = b.rules.f[size_t(std::clamp(who, 0, 4))];
                if (b.turn.kind == cr::kCmdGene && !fw.alive()) continue; // (the gene's _IsDead; the item's none)
                if (autoguardPose(app, who)) continue; // (_btlact_autoguard: a guarding user back in its guard, 38489)
                u->then = btlui::kSlotIdle, u->castRest = true;
                u->loopFrom = u->loopTo = -1;
            }
        if (b.hitsShown) {
            bool busy = false;
            for (int k = 0; k < 2; ++k)
                if (const App::Battle::Actor* u = b.turn.actors[k] >= 0 ? battleActor(app, b.turn.actors[k]) : nullptr)
                    busy |= u->then >= 0 && u->slot != btlui::kSlotHit && !u->castRest;
            // (the tail after the action: an attack's ten frames once its actors are back (btlact_attack 1999,
            // count 10), a gene's or item's forty after its hit (btlact_gene / item 2000, count 0x28), a
            // cancelled command's sixty on its user's camera (btlact_none_init: count 0x3c))
            if (!busy && b.turnFrame >= b.hitFrame && b.idleSince < 0) b.idleSince = b.turnFrame;
            // (_btlact_attack 1999's start, 11160-11168: each user's _btlact_autoguard - back in its guard after the attack)
            if (b.turn.kind == cr::kCmdAttack && b.attackEndAt >= 0 && b.turnFrame == b.attackEndAt - 10)
                for (int k : b.turn.actors) autoguardPose(app, k);
            const bool over = b.analyze.on ? false // (Analyze's lines: 40 frames after the last one's tap)
                              : b.analyze.endAt >= 0 ? b.turnFrame >= b.analyze.endAt
                              : b.turn.kind == cr::kCmdEscape ? b.turnFrame >= (b.turn.escaped ? 30 + 40 : 40)
                              : b.stageAction ? b.turnFrame >= b.hitFrame + b.stageWait // the staged ones' wait
                              : b.turn.cancelled || b.turn.kind == cr::kCmdIdle ? b.turnFrame >= 60
                              : b.turn.kind == cr::kCmdAttack && (b.attackBackAt >= 0 || b.attackEndAt >= 0)
                                  ? (b.attackEndAt >= 0 && b.turnFrame >= b.attackEndAt) || b.turnFrame > 400 // (_btlact_attack's counts)
                              : b.turn.kind == cr::kCmdAttack ? (b.idleSince >= 0 && b.turnFrame >= b.idleSince + 10) || b.turnFrame > 400
                                                              : (!busy && b.turnFrame >= b.hitFrame + 40) || b.turnFrame > 400;
            if (over) {
                if (SDL_getenv("CR_BATTLE_TURNLOG"))
                    std::printf("turn over: battle frame %d, turn frame %d (hit %d, back %d, end %d, joint %d, shot %d, fx %d)\n", b.frames, b.turnFrame,
                                b.hitFrame, b.attackBackAt, b.attackEndAt, int(b.attackJoint), b.shotAt, b.shotFx);
                b.analyze = {};
                b.stageAction = 0;
                b.turnOn = false;
                releasePair(b); // (a turn without a hit shown)
                b.handover = b.turn.kind == cr::kCmdEscape && b.turn.escaped ? 0 : 2; // (an escape's 99 goes to 9000 from 700)
                // btlord_chk: a side lost the Break - its effect first (btl_main 0x5dc), from 799; but btlord_chk
                // (30370-30381) returns 3 / 2 for a side down before it looks at +0x18 bit 0x400 - a last blow that
                // also turned the Break ends the battle with no "BREAK!!" and no 0xff2 tutorial
                b.breakDue = b.rules.breakChanging() && b.rules.outcome() == 0;
                if (b.breakDue) b.rules.breakChangeSeen();
                // btl_main 700 (the next frame, as it sees btlact's 1): the action's tutorials - an element
                // taken, a status, a gene learned - from the hand-over above (an escape's 99 has none)
                // (6198-6217: a trigger whose tutorial was seen falls through to the next - the element's, the status's,
                // the gene learned's)
                {
                    const auto due = [&](bool on, int f) { return on && !app.game.flag(f); };
                    b.tutorialDue = b.handover == 0                       ? 0
                                    : due(b.rules.elementTaken, 0xff3) ? 0xff3
                                    : due(b.rules.statusTaken, 0xff4)  ? 0xff4
                                    : due(b.rules.learnedNew, 0xff5)   ? 0xff5
                                                                       : 0;
                }
                // (_btlact_attack's end, 2.2.0 _btlact_attack 0x164a8: each attacker's wanted yaw home, turned over 3
                // frames - a size-3 monster's 7; the other actions don't turn their actors)
                for (int k = 0; k < 2; ++k)
                    if (App::Battle::Actor* u = b.turn.actors[k] >= 0 ? battleActor(app, b.turn.actors[k]) : nullptr) {
                        u->pos = u->home;
                        u->moveFrom = u->moveTo = 0;
                        u->turnHome = false, u->approached = false;
                        if (u->slot != btlui::kSlotGuard)
                            turnOver(*u, u->homeYaw, b.turn.kind == cr::kCmdAttack && b.turn.actors[k] >= 2 && monsterSize(app, b.turn.actors[k]) == 3 ? 7.0f : 3.0f);
                    }
            }
        }
        break;
    case App::Battle::RoundEnd: // (800 on F+3 (endRound); 899 counts +0xae0 30 down - the statuses at 28, F+5 -, at 0 on
        // F+33 sets 400 and _chk_karaok_between; 400 on F+34 sets +0x2c0 |= 0x200 and 499, __menub_mainPrc 0 sees it on F+35)
        if (b.introStep == 899) {
            if (b.phaseFrames == 2) roundStatuses(app);
            if (b.phase == App::Battle::RoundEnd && b.phaseFrames >= 30) {
                b.introStep = 400;
                battletalk::between(app); // btl_main 899 -> 400
            }
        } else if (b.introStep == 400) { // (held while a talk runs: 0xfff - stepBattle's talk returns first)
            // (btl_main 400, 6447-6456: a guest battle (+0xaef) with member 0 fallen goes straight to 500 - no
            // menu; the guest acts alone, as Solo with only the guest standing does)
            if (b.rules.allyAuto && !b.rules.f[0].alive() && !app.runner.running()) {
                b.phase = App::Battle::Command;
                b.phaseFrames = 0;
                battleMenu(app, App::Battle::Top);
                const int keep = b.topCursor;
                battleChooseTop(app, 0);
                b.topCursor = keep;
            } else
                b.introStep = 499;
        } else if (b.introStep == 499) {
            b.phase = App::Battle::Command;
            b.phaseFrames = 0;
            battleMenu(app, App::Battle::Top);
        }
        break;
    case App::Battle::Won: // 0x3e8's ten frames, then 0x3e9 (the poses, tune and banner) and 1099's 140 or a tap
        if (b.phaseFrames == 10) victoryShown(app);
        // (a tap in the fade counts for nothing - nor on 1001's frame, F+13: 1099 reads it from F+14, 6699)
        if (b.phaseFrames <= 10) { b.wonTap = false; break; }
        if (b.phaseFrames >= 150 || b.wonTap) {
            b.wonTap = false;
            b.phase = App::Battle::Results;
            b.phaseFrames = 0;
            b.result.stage = 0, b.result.frames = 0, b.result.lineAt = -1, b.result.message = 57007;
            b.result.prc = 3, b.result.prcAt = b.result.offAt = -1;
        }
        break;
    case App::Battle::Results: stepResults(app); break;
    case App::Battle::Lost: // 0x4b0 ten frames, 0x4b1 the defeat tune, 0x513 a tap, then (9000) btl_lose: a story
        // battle starts over from the title, any other goes back to the pair's Ark (drawFrame does either,
        // between frames). An event battle's: gameover.mct read at 0x4b0, fading in over 20 frames from
        // 0x4b1, the tap taken after 40; any other's tap at once (the port goes on by itself after 120)
        // 0x4b0 -> 0x4b1 (2.2.0 decomp 6044-6074): the defeat voice on 0x4b0's last frame (+0xae0 below 1, F+12), only for a
        // battle a script started (+0xaee, as for a pair: +0xae8 set round it)
        if (b.phaseFrames == 9 && b.eventBattle) btlvoice::playSide(app, 99, 0x1f, 0x20, 0x21);
        if (b.phaseFrames == 10) { // 0x4b1: the tune, "... lost the battle" for 60 frames (font_set_utf16(0xb, 6, 0x10, 0x3c))
            // then the camera 0x48 and the monsters still standing out of sight (+0x55c)
            setBattleCamera(app, 0x48);
            for (App::Battle::Actor& a : b.actors)
                if (a.fighter >= 2 && b.rules.f[size_t(a.fighter)].alive()) a.hidden = true;
            playBgm(app, 0x1a);
            // (6060: SetFlag(0xffd) - btl_lose's test, and the Ark's area script 0 (j00x_t01 0x51e6): the defeat's
            // tune 19 and a remark (6704..6706 / 6732..6736), then it clears it; btl_main 0 clears it too, 6272)
            app.game.setFlag(0xffd, true);
            const App::Battle::Actor* lead = battleActor(app, 0);
            setBanner(app, sysText(app, 57016, lead ? lead->name : std::string()), 60);
            if (b.eventBattle && !b.gameOver.id) {
                cr::Image img;
                if (loadImage(app, "gameover.mct", img)) b.gameOver = app.renderer.upload(img);
            }
        }
        // 0x513: a tap (pad_chk_trg_up) once +0xa46 reads 40 - at once for any battle but an event's, whose count
        // starts at 0 with the picture; nothing else ends it
        // (the Vita's 0x513, 15391-15398: only the touch waits for the count to pass 0x27 - its buttons end it at once)
        // (0x513 from F+14, the frame after 0x4b1: 6080)
        if (b.phaseFrames >= 11 && (b.lostButton || (b.phaseFrames >= (b.eventBattle ? 50 : 11) && b.lostTap))) b.exit = b.eventBattle ? 2 : 3;
        b.lostTap = b.lostButton = false;
        break;
    case App::Battle::Fled:
        if (b.phaseFrames >= 30) b.exit = 1;
        break;
    default: break;
    }
    // btl_main 9000: every way out (the results done, a flight, a defeat) first masks the screen to
    // black over 10 frames (_SetMask(0): 500 ms) with the music fading out, and 0x238b leaves 12 frames
    // later - the field then comes back out of the black (FieldScene::onLoading's SetMask2(1), endBattle)
    // (5951-5954: 9000 runs the frame after it is set - the mask and the music from then -, 0x238b's +0xae0 = 12 brings
    // the field back on the 13th frame after it was set; a way out set again meanwhile counts for nothing)
    if (b.ending) {
        b.exit = 0;
        if (++b.endFrames == 0) {
            app.fadeGrey = 0, app.fadeFrom = screenFadeAlpha(app), app.fadeTo = 1, app.fadeFrames = 10, app.fadeT = 0;
            playBgm(app, 1u << 26);
        } else if (b.endFrames >= 12) {
            b.exit = b.pendingExit;
            b.ending = false, b.endFrames = b.pendingExit = 0;
        }
    } else if (b.exit) {
        b.pendingExit = b.exit, b.exit = 0;
        b.ending = true, b.endFrames = -1;
    }
    battleTouchStep(app); // (__menub_mainPrc: the held touch, a frame at a time)
    // the pages after the frame's logic: a page set this frame starts at its distance with its camera's cut
    // (video 02 1634.70-1634.90 s: the plates partly in 3 frames after the cut, settled at 4)
    stepMenuView(app);
    turnActors(app); // (btl_prc's mdl_put)
    stepBattleCamera(app); // (btl_main's end: btlcamera_prc; btl_prc: the eye, the easing)
    stepQuake(app); // gameapp_prc: UpdateQuake and PutMask after the battle's frame
    stepFlash(app);
}

// _btl_shadow (2.2.0 0xbb80, after mdl_put in btl_prc) with _mdl_shadow (0x138ac): a 32-triangle black
// ellipse fan under each fighter standing (_IsDead clear), into tex2d slot 0x4e - centred on the x / z of
// the model's node 1102 (btlcamera_getpos2) at its y + 0.1, radii its row's +0x42 (x) and +0x44 (z)
// turned by its shown yaw (+0x554), alpha 0x50 = 80% of 255 for all (Omega fades a monster's with it);
// a monster's none when +0x42 is 0, none while a model is hidden (+0x55c clear). The pair's row is the
// character's (btl_prty_init: +0x24 = rows + c x 0x7f8, monster row c x 10 + 1)
void addBattleShadow(App& app, const App::Battle::Actor& a) {
    App::Battle& b = app.battle;
    if (a.fighter < 0 || a.fighter > 4 || a.hidden || !b.rules.f[size_t(a.fighter)].alive()) return;
    const cr::Fighter& f = b.rules.f[size_t(a.fighter)];
    const cr::MonsterDef* row = a.fighter < 2 ? app.battleData.monster(f.character * 10 + 1) : f.def;
    if (!row) return;
    const int rx = int16_t(row->raw[0x42] | row->raw[0x43] << 8), rz = int16_t(row->raw[0x44] | row->raw[0x45] << 8);
    if (a.fighter >= 2 && rx == 0) return;
    App::Battle::Shadow sh;
    sh.fighter = a.fighter;
    sh.alpha = float(80 * 255 / 100) / 255.0f; // (|0x50| x 255 / 100: 204)
    const cr::Vec3 c = actorPoint(app, a, 1102);
    sh.at = {c.x, a.pos.y + 0.1f, c.z};
    sh.rx = float(rx), sh.rz = float(rz);
    // the fan's triangles: (centre, point i, point i + 1), i / 31 turns round, the last back to 0
    const float cy = std::cos(a.yaw), sy = std::sin(a.yaw);
    auto point = [&](int i) {
        const float t = float(i == 32 ? 0 : i) / 31.0f * 2.0f * 3.14159265f;
        const float x = sh.rx * std::sin(t), z = sh.rz * std::cos(t);
        return cr::Vec3{sh.at.x + x * cy + z * sy, sh.at.y, sh.at.z + z * cy - sy * x};
    };
    for (int i = 0; i < 32; ++i) {
        const cr::Vec3 p0 = point(i), p1 = point(i + 1);
        b.shadowTris.insert(b.shadowTris.end(), {sh.at.x, sh.at.y, sh.at.z, p0.x, p0.y, p0.z, p1.x, p1.y, p1.z});
    }
    b.shadows.push_back(sh);
}

void drawBattleShadows(App& app, const cr::Mat4& vp) {
    App::Battle& b = app.battle;
    constexpr size_t kVerts = 5 * 32 * 3;
    if (b.shadows.empty()) return;
    if (!app.battleShadows.vao) {
        cr::Mesh mesh;
        mesh.positions.assign(kVerts * 3, 0.0f);
        mesh.uvs.assign(kVerts * 2, 0.0f);
        mesh.colors.assign(kVerts * 4, 0);
        for (uint32_t i = 0; i < kVerts; ++i) mesh.indices.push_back(i);
        app.battleShadows = app.renderer.upload(mesh);
    }
    std::vector<float> pos = b.shadowTris, uv(kVerts * 2, 0.0f);
    pos.resize(kVerts * 3, 0.0f);
    std::vector<uint8_t> col(kVerts * 4, 0);
    // (mdl_shadow's tex2d_add_tri colours: the centre's alpha << 24, the rim's 0 - 0x13a90..0x13afc)
    for (size_t v = 0; v < b.shadows.size() * 32 * 3 && v < kVerts; v += 3) col[v * 4 + 3] = uint8_t(std::lround(b.shadows[v / 96].alpha * 255.0f));
    app.renderer.updatePositions(app.battleShadows, pos, uv, col);
    cr::Material m; // untextured, double-sided, depth tested, not written
    m.culling = 2; // (none)
    m.properties = 8;
    m.blendSrc = 4, m.blendDst = 5;
    app.renderer.drawMesh(app.battleShadows, nullptr, vp, m);
}

// btl_prc: the whole screen through the formation's camera (btl_main: camera formation - 2;
// perspective 0.0792 turns = 28.5 degrees vertical, 4:3, near 9, far 2000 - 2.2.0's btl_prc 0xf7f8
// passes 0x41100000 / 0x44fa0000: Omega's 1 / 3500 are its own)
void drawBattle(App& app, float dt) {
    App::Battle& b = app.battle;
    auto& r = app.renderer;
    const float W = r.screenW(), H = cr::Renderer::kLogicalH; // 3D across the whole screen
    auto record = [&](int side) { // (the step's start or end: Battle::Between)
        b.between.actors[side] = b.actors;
        b.between.eye[side] = {488, 12, 555}, b.between.target[side] = {500, 4, 498};
        battleCameraView(app, b.between.eye[side], b.between.target[side], &b.between.roll[side]);
        b.between.cam[side] = b.cam;
        b.between.valid = side == 1;
    };
    // (no step past one that leaves the way out set: drawFrame takes it before the next - another would start the ending over)
    for (b.clock += dt; b.clock >= 1.0f / kFramesPerSecond && b.active && !b.exit; b.clock -= 1.0f / kFramesPerSecond) {
        record(0);
        stepBattle(app);
        record(1);
    }
    b.between.alpha = std::clamp(b.clock * kFramesPerSecond, 0.0f, 1.0f);
    if (!b.active) return;
    const App::Battle::Between& bt = b.between;
    const float bk = bt.valid ? bt.alpha : 1.0f;
    r.fillRect(0, 0, W, H, 0, 0, 0, 1);
    drawSpaceBackdrop(app, true); // ScnEffectProc runs in battles too: the Space backdrop at the back
    r.setOrigin(0);
    cr::Vec3 eye{488, 12, 555}, target{500, 4, 498};
    float roll = 0;
    battleCameraView(app, eye, target, &roll);
    // (between steps: where the camera is by then, unless the step cut to another)
    const bool camBetween = bt.valid && bt.cam[0] == bt.cam[1] && bt.cam[1] == b.cam && same(eye, bt.eye[1]) && same(target, bt.target[1]);
    if (camBetween) {
        eye = lerp(bt.eye[0], bt.eye[1], bk);
        target = lerp(bt.target[0], bt.target[1], bk);
        roll = bt.roll[0] + (bt.roll[1] - bt.roll[0]) * bk;
    }
    if (SDL_getenv("CR_BETWEEN_DEBUG"))
        std::printf("battle frame: valid %d alpha %.2f camera %s (cam %d %d now %d)\n", int(bt.valid), bt.alpha, camBetween ? "between" : "as is",
                    bt.cam[0], bt.cam[1], b.cam);
    cr::Mat4 proj = cr::Mat4::perspective(28.5f * 3.14159265f / 180.0f, W / H, 9.0f, 2000.0f);
    // btl_prc: the quake shifts the frustum by its offset in the 1024 x 768 screen's pixels; the targets page's
    // drag (+0xf0 off the screen's centre: FUN_00017668, 12558-12568) the other way, two pixels a tex2d unit
    proj.m[8] -= 2.0f * (b.quake.off[0] - 2.0f * b.pan) / W;
    proj.m[9] -= 2.0f * b.quake.off[1] / H;
    // (btl_prc sets flag 0x100: _gluLookAt turns the camera's frame +0xf8 degrees about its own z -
    // the world the other way in the view)
    cr::Mat4 view = cr::Mat4::lookAt(eye, target, {0, 1, 0});
    if (roll != 0) {
        const float ang = -roll * 3.14159265f / 180.0f;
        cr::Mat4 rz;
        rz.m[0] = std::cos(ang), rz.m[1] = std::sin(ang), rz.m[4] = -std::sin(ang), rz.m[5] = std::cos(ang);
        view = rz * view;
    }
    const cr::Mat4 vp = proj * view;
    b.vp = vp;
    r.setCamera(9.0f, 2000.0f, 28.5f * 3.14159265f / 180.0f);
    r.begin3DRect(0, 0, W, H);
    scrollModelUvs(app, b.stage, app.mdlFrame - 1.0 + bk); // (_mdl_uv: as a frame between steps shows it)
    drawLoaded(app, b.stage, vp);
    b.shadows.clear(), b.shadowTris.clear();
    for (size_t ai = 0; ai < b.actors.size(); ++ai) {
        // the actor as a frame between steps shows it: moved, turned, faded and its animation
        // played on by then (an animation that looped, changed or jumped is shown as it is)
        App::Battle::Actor a = b.actors[ai];
        if (bt.valid && ai < bt.actors[0].size() && ai < bt.actors[1].size()) {
            const App::Battle::Actor& p0 = bt.actors[0][ai], &p1 = bt.actors[1][ai];
            if (p0.model == a.model && p1.model == a.model && same(a.pos, p1.pos) && a.yaw == p1.yaw && a.time == p1.time &&
                a.action == p1.action) {
                const cr::Vec3 d = p1.pos - p0.pos;
                // (a fast approach or return can go further than 40 in a step: within one move window - its ends
                // fixed - or as one starts or ends there, it's interpolated, not taken for a jump)
                const bool sameMove = p0.moveFrom == p1.moveFrom && p0.moveTo == p1.moveTo && p1.moveTo > p1.moveFrom &&
                                      same(p0.from, p1.from) && same(p0.to, p1.to);
                const bool moveStarts = p0.moveTo <= p0.moveFrom && p1.moveTo > p1.moveFrom && same(p1.from, p0.pos);
                const bool moveEnds = p0.moveTo > p0.moveFrom && p1.moveTo <= p1.moveFrom && same(p0.to, p1.pos);
                if (sameMove || moveStarts || moveEnds || cr::dot(d, d) < 40.0f * 40.0f)
                    a.pos = lerp(p0.pos, p1.pos, bk), a.yaw = lerpAngle(p0.yaw, p1.yaw, bk);
                if (a.alpha == p1.alpha) a.alpha = p0.alpha + (p1.alpha - p0.alpha) * bk;
                if (p0.action == p1.action) {
                    const float dt1 = p1.time - p0.time;
                    if (dt1 >= 0.0f && dt1 <= 1.0f) a.time = p0.time + dt1 * bk;
                    else if (dt1 < 0.0f && p1.then == -1) { // (a loop's wrap: across it, not a snap to its first frame)
                        float loopStart, loopEnd;
                        actorLoopRange(app, p1, loopStart, loopEnd);
                        const float wrapped = (loopEnd - p0.time) + (p1.time - loopStart);
                        if (loopEnd > loopStart && wrapped >= 0.0f && wrapped <= 1.0f) {
                            float t = p0.time + wrapped * bk;
                            if (t >= loopEnd) t = loopStart + (t - loopEnd);
                            a.time = t;
                        }
                    }
                    // (the two-frame cross-fade steps at 20 Hz too: its weight and the old motion's frame between)
                    if (p0.blend.from >= 0 && p0.blend.from == p1.blend.from && p0.blend.lastAction == p1.blend.lastAction &&
                        p0.blend.length == p1.blend.length && p1.blend.since > p0.blend.since && p1.blend.since - p0.blend.since <= 1.0f) {
                        a.blend = p1.blend;
                        a.blend.since = p0.blend.since + (p1.blend.since - p0.blend.since) * bk;
                        a.blend.fromTime = p0.blend.fromTime + (p1.blend.fromTime - p0.blend.fromTime) * bk;
                    }
                } else if (p1.action >= 0 && p1.blend.from == p0.action && p1.blend.lastAction == p1.action &&
                           p1.blend.since <= 1e-4f && p1.blend.length > 0) {
                    // (the slot changed in this step: from the old pose (weight 0) to the half and half at the step)
                    a.blend = p1.blend;
                    a.blend.since = -1.0f + bk;
                    const float fromDelta = p1.blend.fromTime - p0.time;
                    if (fromDelta >= 0.0f && fromDelta <= 1.0f) a.blend.fromTime = p0.time + fromDelta * bk;
                }
            }
        }
        if (a.alpha <= 0.001f || a.hidden) continue;
        LoadedModel& lm = b.models[a.model];
        const cr::Model& m = lm.cpu;
        if (!m.skeleton.nodes.empty() && lm.meshes.size() == m.meshes.size()) { // skin this instance
            const cr::Action* act = a.action >= 0 && a.action < int(lm.actions.size()) ? &lm.actions[size_t(a.action)] : nullptr;
            float loopStart, loopEnd;
            actorLoopRange(app, a, loopStart, loopEnd);
            poseWorld(m.skeleton, lm.actions, act, a.time, a.blend, lm.world, loopStart, loopEnd);
            for (size_t i = 0; i < m.meshes.size(); ++i) {
                cr::skinMesh(m, m.meshes[i], lm.world, lm.skinned);
                const bool spins = spinsTexture(m, i);
                if (spins) lm.uvScratch = m.meshes[i].uvs, spinUvs(lm.uvScratch, app.texSpin);
                r.updatePositions(lm.meshes[i], lm.skinned, spins ? lm.uvScratch : m.meshes[i].uvs, m.meshes[i].colors);
            }
        }
        modelDrawn(app);
        cr::Mat4 world;
        const float c = std::cos(a.yaw), sn = std::sin(a.yaw);
        world.m[0] = c * a.scale; world.m[2] = -sn * a.scale; world.m[5] = a.scale;
        world.m[8] = sn * a.scale; world.m[10] = c * a.scale;
        world.m[12] = a.pos.x; world.m[13] = a.pos.y; world.m[14] = a.pos.z;
        drawLoaded(app, lm, vp * world, nullptr, a.alpha);
    }
    for (const App::Battle::Actor& a : b.actors) addBattleShadow(app, a); // (as the step left them)
    drawBattleShadows(app, vp); // (_btl_shadow after mdl_put)
    drawEffects(app, vp, eye, target);
    r.end3D();
    drawSceneEffects(app, true); // the field's weather goes on over the battle
    r.setOrigin(0);
    if (b.flash.on && b.flash.alpha > 0) r.fillRect(0, 0, W, H, 1, 1, 1, b.flash.alpha / 255.0f); // PutMask
}

// ---- The HUD (menub_mainPut, __dmg_prc, MbResultPut) ----

// __dmg_prc's label (51790): the piece type - 1 for types 1..3 (Blowout! Critical! Weak!), the type
// itself from 4 - 5 Guard!, 6 Miss!, 7 Block! (the fended off is 6, the neutralized 7)
int hitLabel(int type) { return type < 4 ? type - 1 : type; }

// __dmg_prc's place for slot `slot` (x, y in the 480 x 320 screen's units; `wide` the widescreen margin
// beyond the 1024 layout, which the screen's clamps move out by): y 72..272, x 64 and over; slots 1 and 3
// 48 lower (28 for a heal) while slot 0 is up; x at most 460 - 20 a digit past the first; y kept as put
// (+0x99c); slot 2's heal within 20 of slot 0's kept y drawn 30 higher
void placePopup(App::Battle& b, int slot, float& x, float& y, float wide) {
    App::Battle::Popup& p = b.popups[slot];
    y = std::clamp(y, 72.0f, 272.0f);
    x = std::max(x, 64.0f - wide);
    if ((slot == 1 || slot == 3) && b.popups[0].on) y += p.amount < 0 ? 28 : 48;
    int right = 460;
    for (int v = std::abs(p.amount); v > 9; v /= 10) right -= 20;
    x = std::min(x, float(right) + wide);
    p.y = y;
    if (slot == 2 && p.amount < 0 && y - 20 <= b.popups[0].y && b.popups[0].y <= y + 20) y -= 30;
}

// cmd_number: `digits` places 10 apart, right-aligned; the HP's red under a quarter, the
// level's orange style (width 3)
void drawBattleNumber(cr::MenuPainter& m, int value, float x, float y, int digits, bool low, float a, bool level = false) {
    const std::string t = std::to_string(std::max(0, value));
    const int n = int(t.size());
    for (int k = 0; k < n; ++k) {
        const int d = t[size_t(k)] - '0';
        const float u = level ? 588 + 14.0f * d : 14.0f * d + (low ? 140 : 0);
        m.piece(x + 10.0f * float(digits - n + k), y, u, 0, 14, 14, a);
    }
}

// The command pages' cursor plate lit: for keys and pads; not after a touch or click. 2.2.0 is
// touch-only: __menub_mainPut (0x19728) lights a plate while a finger is in its box (pad_chk_box0)
// and __menub_mainPrc (0x17920) state 2 sets +0x92 to -1 every frame - no cursor. The Vita's
// __menub_mainPut (0x81043646) keeps one (DAT_81120298 the top page's, DAT_8112029c[member] the
// commands'; a touch moves it): the Vita copy as the game keeps it lit after a tap too. Touch play lights
// the plate a finger holds instead (battlePressIn), dark from the moment it lifts - as the page leaves
bool battleCursorLit(const App& app) { return !app.pointerLast || vitaLayout(app); }
// A touch held inside a battle box (battleClick's units: rx from the right-hand group, my) - __menub_mainPut's
// pad_chk_box0, the finger on it now
bool battlePressIn(const App& app, float x, float y, float w, float h) {
    if (!app.press.down || app.press.screen != kPressBattle) return false;
    float lx, ly;
    app.renderer.toLogical(app.press.px, app.press.py, lx, ly);
    const float uiX = app.renderer.uiX(), rightX = app.renderer.phoneLayout() ? uiX : 2 * uiX;
    const float rx = (lx - rightX) / 2, my = ly / 2;
    return rx >= x && rx < x + w && my >= y && my < y + h;
}

// cmd_bottom: a battle button (`x` and `y` its corner): base, face (lit when selected), icon, word
void drawBattleButton(cr::MenuPainter& m, float x, float y, int icon, int word, bool selected, bool dimmed, float a) {
    const float c = dimmed ? 0.25f : 1.0f;
    m.piece(x, y, 0, 184, 24, 40, a, c, c, c);
    m.pieceTo(x + 24, y, 84, 40, 28, 184, 4, 40, a, c, c, c);
    m.piece(x + 108, y, 28, 184, 24, 40, a, c, c, c);
    const float face = selected && !dimmed ? 96 : 52;
    m.piece(x + 28, y, face, 184, 24, 40, a, c, c, c);
    m.pieceTo(x + 52, y, 68, 40, face + 24, 184, 4, 40, a, c, c, c);
    m.piece(x + 120, y, face + 28, 184, 16, 40, a, c, c, c);
    m.piece(x + 8, y + 4, float(icon % 16 * 32), float(icon / 16 * 32 + 376), 32, 32, a, c, c, c);
    m.piece(x + 40, y + 8, float(word % 5 * 88), float(word / 5 * 24 + 512), 88, 24, a, c, c, c);
}

// The red -> orange HP bar of the plates and rows (FUN_0001b840 / FUN_0001b6c4, 13472-13560: tex2d_add4
// on slot 45), `w` long when full: a parallelogram 3 high leaning right by 3 - the top (x + 3, y)..(x + 3 +
// fill), the bottom (x, y + 3)..(x + fill) - fill = w x value / most (at least 1, none at 0), its right
// end coloured that far to the full colour; under it the black one (value 1 of 1) 1 right and 1 down
void drawBattleHpBar(cr::MenuPainter& m, float x, float y, float w, int value, int most, bool mp, float a) {
    const float black[4] = {0, 0, 0, a};
    m.slant(x + 1, y + 1, w, 3, 3, black, black);
    if (value <= 0 || most <= 0) return;
    const float f = std::clamp(float(value) / float(most), 0.0f, 1.0f);
    const float fill = float(std::max(1, int(w) * std::min(value, most) / most));
    const float left[4] = {mp ? 0x07 / 255.f : 0xdd / 255.f, mp ? 0xaf / 255.f : 0x02 / 255.f, mp ? 0x73 / 255.f : 0, a};
    const float right[4] = {left[0] + (1 - left[0]) * f, left[1] + (0xc3 / 255.f - left[1]) * f,
                            left[2] + (0x73 / 255.f - left[2]) * f, a};
    m.slant(x, y, fill, 3, 3, left, right);
}

// menub_param_put: the element, then each status on, 20 apart
void drawBattleStatus(cr::MenuPainter& m, const cr::Fighter& f, float x, float y, float a) {
    m.piece(x, y, float(f.element * 20), 924, 20, 20, a);
    float at = x + 20;
    for (int k = 0; k < cr::kStatusCount; ++k)
        if (f.status[k] > 0 && k != cr::kStatusUnused92) {
            m.piece(at, y, float(140 + 20 * k), 924, 20, 20, a);
            at += 20;
        }
}

// cmd_bottom_teki: a target's plate at (x, y): its level, name and HP bar
void drawBattlePlate(App& app, cr::MenuPainter& m, float x, float y, int fighter, bool selected, float a) {
    const App::Battle& b = app.battle;
    const cr::Fighter& f = b.rules.f[size_t(fighter)];
    m.piece(x, y, 0, 184, 24, 40, a);
    m.pieceTo(x + 24, y, 200, 40, 28, 184, 4, 40, a);
    m.piece(x + 224, y, 28, 184, 24, 40, a);
    const float face = selected ? 96 : 52;
    m.piece(x + 36, y, face, 184, 24, 40, a);
    m.pieceTo(x + 60, y, 180, 40, face + 24, 184, 4, 40, a);
    m.piece(x + 240, y, face + 28, 184, 16, 40, a);
    m.piece(x + 6, y + 25, 116, 14, 38, 10, a); // "Lv"
    drawBattleNumber(m, f.level, x + 6, y + 12, 3, false, a, true);
    drawBattleHpBar(m, x + 96, y + 25, 96, b.shownHp[fighter], f.hpMax, false, a); // (_cmd_bottom_teki 13718-13720: 0x60 wide)
    std::string name;
    for (const App::Battle::Actor& ac : b.actors)
        if (ac.fighter == fighter) name = ac.name;
    // (_btlord_make_select 30243: registered at 16 pt; __menub_mainPut 13113 drawfont_center - white edged black, lit or not;
    // video 02 679.5 s "Hanuman")
    m.textCentred(name, x + 146 - m.textWidth(name, 16) / 2, y + 15, false, a, 16);
    drawBattleStatus(m, f, x + 56, y - 8, a);
}

// A member's row: portrait, HP and MP numbers and bars, statuses (actor 1 at the bottom, actor
// 0 40 to the right and 24 up)
void drawBattleRow(App& app, cr::MenuPainter& m, int k, bool dimmed, float a) {
    const App::Battle& b = app.battle;
    const cr::Fighter& f = b.rules.f[size_t(k)];
    if (!f.present) return;
    const bool phone = app.renderer.phoneLayout(); // 2.2.0: (+16, -32), into the iPhone's corner
    // (Android 1.1.1's _menub_mainPut: - ex, + ey - the phone's bottom left)
    const float ex = androidEdgeX(app), ey = androidEdgeY(app);
    const float dx = (k == 0 ? 40 : 0) + (phone ? 16 - ex : 0), dy = (k == 0 ? -24 : 0) + (phone ? -32 + ey : 0);
    const float c = dimmed ? 0.25f : 1.0f;
    m.piece((k == 0 ? 52 : 0) + (phone ? 16 - ex : 0), 328 + dy, float(f.character * 48), 440, 48, 48, a, c, c, c);
    m.piece(2 + dx, 370 + dy, 0, 14, 22, 10, a); // "HP"
    m.piece(86 + dx, 370 + dy, 22, 14, 22, 10, a); // "MP"
    // the numbers and bars as they roll (+0x60 / +0x68); cmd_number(hp, max, 5) red at a quarter or less,
    // cmd_number(mp, mp, 4) red at 0
    drawBattleNumber(m, b.rollHp[k], 24 + dx, 364 + dy, 5, b.rollHp[k] <= f.hpMax / 4, a);
    drawBattleNumber(m, b.rollMp[k], 108 + dx, 364 + dy, 4, b.rollMp[k] <= 0, a);
    drawBattleHpBar(m, 20 + dx, 376 + dy, 59, b.rollHp[k], f.hpMax, false, a);
    drawBattleHpBar(m, 100 + dx, 376 + dy, 49, b.rollMp[k], f.mpMax, true, a);
    drawBattleStatus(m, f, 152 + dx, 364 + dy, a);
}

// The results (__menuu_MbResultSet / Prc / Put). Prc 3: for (most levels + 1) x 60 frames the
// boards' EXP climbs (each member's gain over its own (levels + 1) x 60, the chime 0xa2 at a level)
// and HP fills over 60 frames, EXP Gained, OZ Earned and the purse count up a sixtieth a frame,
// a tick (0xa4) every second frame while anything came; a tap (0x93) puts everything at its end.
// Then a tap at a time: each member's level-up line (0xa2: 57008, or 57034 for several), each
// item's (0xa0: 57010, or 57035 with how many), and 0x93 as the windows go (4 frames)
// MbResultPrc 5 / 7 (58757-58847): the next level-up's or item's line on the board - only the line changes, the
// windows stay where they are; 6 / 8 take the next tap from the frame after (video 02 814.6-815.4 s)
void resultsLine(App& app, bool up) {
    App::Battle::Result& rs = app.battle.result;
    rs.lineAt = rs.frames;
    if (up && rs.upNext < rs.ups.size()) {
        const auto [k, n] = rs.ups[rs.upNext++];
        rs.stage = 1, rs.message = n == 1 ? 57008 : 57034, rs.value = n;
        const App::Battle::Actor* u = battleActor(app, k);
        rs.name = u ? u->name : std::string();
        rs.level[k] = rs.levelTo[k], rs.exp[k] = rs.expTo[k]; // (pcparam_change_lv)
    } else if (!up && rs.itemNext < rs.items.size()) {
        const auto [item, n] = rs.items[rs.itemNext++];
        rs.stage = 2, rs.message = n == 1 ? 57010 : 57035, rs.value = n, rs.name = itemName(app, item);
    }
}

void resultsSettle(App::Battle::Result& rs) { // __RestoreParam
    for (int k = 0; k < 2; ++k) rs.level[k] = rs.levelTo[k], rs.exp[k] = rs.expTo[k];
    rs.shownExp = float(rs.expTotal), rs.shownOz = float(rs.ozTotal), rs.shownPurse = float(rs.purseTo);
    rs.count = 0;
}

// A tap, read on the step after it (T): MbResultPrc 3 / 6 / 8 set the next state, which runs from T+1
void resultsTap(App& app) {
    App::Battle::Result& rs = app.battle.result;
    if (rs.frames < 4 || rs.stage == 3) return; // (the windows coming in, or going)
    if (rs.prc != 3 && rs.prc != 6 && rs.prc != 8) return; // (4, 5, 7, 10..: no tap read)
    if (rs.prc == 3 && rs.count > 0) { // (3, 58736-58741: the count cut short - SE 2, __RestoreParam)
        menuSound(app, se::kChoose);
        resultsSettle(rs);
        return;
    }
    rs.prcAt = rs.frames + 1;
    if (rs.prc == 6 && rs.upNext < rs.ups.size()) menuSound(app, se::kMenuBase + 0x11), rs.prc = 5; // (6: 58812-58825)
    else if (rs.prc == 8 && rs.itemNext < rs.items.size()) menuSound(app, se::kMenuBase + 0xf), rs.prc = 7; // (8: 58849-58862)
    else rs.prc = 4; // (3: the count done; 6 / 8: the last of theirs)
}

void stepResults(App& app) {
    App::Battle& b = app.battle;
    App::Battle::Result& rs = b.result;
    ++rs.frames;
    switch (rs.frames == rs.prcAt ? -1 : rs.prc) { // (a tap's state from the frame after it)
    case 4: // (58743-58756: a level-up line next - SE 0x11 -, else an item's - SE 0xf -, else SE 2 and away)
        rs.prcAt = -1;
        if (rs.upNext == 0 && !rs.ups.empty()) menuSound(app, se::kMenuBase + 0x11), rs.prc = 5;
        else if (rs.itemNext == 0 && !rs.items.empty()) menuSound(app, se::kMenuBase + 0xf), rs.prc = 7;
        else menuSound(app, se::kChoose), rs.prc = 10;
        return;
    case 5: case 7: resultsLine(app, rs.prc == 5); rs.prc += 1; return;
    case 10: // (58870-58880: the five windows off, MuCom_MenuClrMask, the count 4)
        rs.stage = 3, rs.count = 4, rs.offAt = rs.frames;
        rs.prc = 11;
        return;
    case 11: if (rs.count-- < 0) rs.prc = 12; return; // (0xb: 4 .. -1, 0xc on T+8)
    case 12: b.exit = 4, rs.prc = 13; return;        // (0xc: SetMenuStat(5, 4) on T+9 - btl_main 1199 sets 9000)
    default: break;
    }
    if (rs.prc != 3 || rs.stage != 0 || rs.frames < 4 || rs.count <= 0) return;
    for (int k = 0; k < 2; ++k) {
        if (rs.character[k] < 0 || rs.exp[k] >= rs.expTo[k]) continue;
        rs.exp[k] = std::min(rs.expTo[k], rs.exp[k] + rs.expStep[k]);
        if (rs.level[k] < rs.levelTo[k] && rs.exp[k] > float(cr::expForLevel(rs.level[k] + 1))) // (MbResultPrc: next < exp)
            ++rs.level[k], menuSound(app, se::kMenuBase + 0x11);
    }
    auto climb = [](float& v, float to, float step) { if (v < to) v = std::min(to, v + step); };
    climb(rs.shownExp, float(rs.expTotal), float(rs.expTotal / 60));
    climb(rs.shownOz, float(rs.ozTotal), float(rs.ozTotal / 60));
    // the purse climbs by the earned OZ / 60 only while it is below the OZ earned (__menuu_MbResultPrc
    // compares DAT_000d2db8 with DAT_000d2d2c, not the new purse): a fuller purse holds until the settle
    if (rs.shownPurse < float(rs.ozTotal)) rs.shownPurse = std::min(9999999.0f, rs.shownPurse + float(rs.ozTotal / 60));
    --rs.count;
    if (rs.count % 3 == 0 && rs.tick) app.sound.play(se::kMenuBase + 0x13); // (__effgo 0x13 every third)
    if (rs.count < 1) resultsSettle(rs);
}

int pictAnimFrame(int draws, int ticks, int frames); // (menus.cpp)

// MbResultPut: "Results", the pair's boards (ComUty_FaceBoardDraw, 88 apart), EXP Gained and OZ
// Earned (ComUty_ExpAndOzDraw at (288, 76)), the play time and the purse, the message board at
// (0, 220) with its one line; windows 1 / 2 come from the left / right, 3 / 4 up from below
void drawBattleResults(App& app, cr::MenuPainter& m, float a) {
    App::Battle& b = app.battle;
    const App::Battle::Result& rs = b.result;
    const PhoneMenu phoneMenu(app, m); // MbResultPut: the iPhone screen's menu coordinates
    cr::Renderer& r = app.renderer;
    // (leaving, MbResultPrc 10's WinDispOff: whole that frame and the next, then out linearly over 4 fading - 1 to the
    // left, 2 to the right, 3 / 4 down: TypeY)
    const CampWin off = campWinOff(rs.frames, rs.offAt, 1);
    if (rs.stage == 3) a *= off.a;
    const float in = rs.stage == 3 ? 1.0f : std::min(1.0f, float(rs.frames) / 4);
    const float away = rs.stage == 3 ? off.dx : 1 - in;
    r.setOrigin(wideLeft(app)); // (widescreen: the heading and boards left, the takings right)
    m.picture(19, 8, 4, a * in); // "Results"
    for (int k = 0; k < 2; ++k) {
        const cr::Fighter& f = b.rules.f[size_t(k)];
        if (!f.present) continue;
        const float y = 24 + 88.0f * float(k);
        // the board as it counts: its level and EXP, HP filling over 60 frames
        cr::PartyMember& pm = app.game.party[size_t(f.character)];
        const int keepLevel = pm.level, keepExp = pm.exp;
        if (rs.character[k] >= 0) pm.level = rs.level[k], pm.exp = int(rs.exp[k]);
        const float fill = rs.stage == 0 && rs.count > 0 ? std::min(1.0f, float(rs.frames) / 60) : 1;
        const int hp = rs.character[k] >= 0 ? rs.hp0[k] + int(float(f.hpMax - rs.hp0[k]) * fill) : f.hp;
        drawFaceBoard(app, m, -320 * away, y, f.character, hp, f.hpMax, f.mp, f.mpMax, a);
        pm.level = keepLevel, pm.exp = keepExp;
    }
    r.setOrigin(wideRight(app));
    const float rx = 320 * away;
    m.picture(67, 304 + rx, 48, a);
    m.picture(68, 288 + rx, 76, a); // EXP Gained
    m.picture(70, 340 + rx, 96, a);
    drawShopNumber(m, rs.expTotal, 358 + rx, 98, 6, 12, a); // (__menuu_MbResultPut: the totals, DAT_000d2d28 / 2d2c - not the counters)
    m.picture(69, 288 + rx, 132, a); // OZ Earned
    m.picture(70, 340 + rx, 152, a);
    drawShopNumber(m, rs.ozTotal, 358 + rx, 154, 6, 12, a);
    const int keepOz = app.game.oz;
    app.game.oz = int(rs.shownPurse); // (ComUty_BattryAndRealTimeAndOzDraw: the purse as it counts)
    drawClockAndOz(app, m, a * in);
    app.game.oz = keepOz;
    r.setOrigin(r.uiX());
    const float by = 160 * away;
    // ComUty_MsgBoardDraw(.., 3, .., 0, 0xdc) (2.2.0 0x4d23c, decomp 47977-48045): picture 12, the mark (picture 13
    // out and back) at (458, y + 78), the line only while the window stands still (!MuComIsWinCtlMoveCt)
    m.picture(12, 0, 220 + by, a);
    const short* mk = cr::kMenuPicture[13];
    m.piece(458, 298 + by, float(mk[0] + 20 * pictAnimFrame(rs.frames, 1, 4)), mk[1], mk[2], mk[3], a);
    std::vector<std::vector<std::string>> pages;
    const int value = rs.value;
    if (away <= 0.0f && app.systemText.message(rs.message, textLanguage(app), [&](int) { return value; }, pages, nullptr,
                               [&](int) { return rs.name; }) &&
        !pages.empty())
        for (size_t i = 0; i < pages[0].size() && i < 4; ++i) m.text(pages[0][i], 24, 235 + by + 16.0f * float(i), false, a, menuFontSize(app)); // (MbResultSet 58536: 13 / 14)
    r.setOrigin(wideLeft(app));
    if (keyHints(app)) // (our key hints)
        m.text("Enter: continue", 20, 372, false, a * 0.8f * in, 9);
    r.setOrigin(r.uiX());
}

void drawBattleHud(App& app, float W, float H) {
    (void)W;
    (void)H;
    using namespace btlui;
    App::Battle& b = app.battle;
    cr::Renderer& r = app.renderer;
    cr::MenuPainter& m = app.menu;
    // a talk: the portraits and the message box instead - the left HUD sliding out first (+0x3c); the
    // damage numbers go on (__dmg_prc runs in btl_prc whatever the menu does)
    const bool talk = battletalk::on(app);
    m.begin(r, app.windowTex, &app.font, app.cleanTextOutline);
    const bool results = b.phase == App::Battle::Results && !talk;
    const float hudSlide = battleHudSlide(app);
    if (results) {
        drawBattleResults(app, m, std::min(1.0f, float(b.phaseFrames + 1) / 8.0f));
        r.setOrigin(r.uiX());
        if (hudSlide >= 480) return; // (the badge and the rows still on their way out)
    }
    if (b.phase == App::Battle::Lost && b.eventBattle && b.gameOver.id && b.phaseFrames >= 10 && !talk) {
        // btl_main's put: tex2d_add(1, 112, 32, -10, 0, 0, 256, 256) - the screen's (256, 128), 512 x 512 -
        // at (frames x 255 / 20) alpha, full from the 20th
        r.setOrigin(r.uiX());
        const float ga = std::min(1.0f, float(b.phaseFrames - 10) / 20.0f);
        const float gw = float(b.gameOver.width), gh = float(b.gameOver.height);
        r.drawQuadUV(b.gameOver, 2.0f * 112 + 32, 2.0f * 32 + 64, 512, 512, 0, 0, gw, gh, 1, 1, 1, ga);
        return;
    }
    const float a = std::min(1.0f, float(b.frames) / 10.0f);
    // The iPhone layout (2.2.0's __menub_mainPut): the badge and the rows into its screen's
    // corners - (+16, +32) / (+16, -32) - the banner 32 lower, the menus where they are
    const bool phone = r.phoneLayout();
    const float edge = wideLeft(app); // the left-hand pieces' origin (the screen's edge inside the safe area)
    // Android 1.1.1's _menub_mainPut puts them on the phone's edges: the badge (- ex, - ey) (top left), the
    // rows (- ex, + ey) (bottom left), the banner - ey (top); the menus stay centred
    const float ex = androidEdgeX(app), ey = androidEdgeY(app);

    // Damage numbers (__dmg_prc 51605-51870): over their targets, projected from the 3D across the screen
    // and put in the 480 x 320 screen's units (tex2d's: the 1024 layout's (32, 64) + 2x) - y kept to
    // 72..272, x to 64 and over and at most 460 less 20 a digit past the first (widescreen: the margins
    // beyond the 1024 layout added); slots 1 and 3 48 lower (a heal 28) while slot 0 shows, slot 2's heal
    // within 20 of slot 0's put 30 higher. Drawn opaque (tex2d_add's own colour, not the HUD's fade)
    r.setOrigin(0);
    // (on their targets in the 3D: the picture's - a cutout's interface shrink would move them off)
    const bool pictureWas = r.pictureLayer();
    r.setPictureLayer(true);
    for (int slot = 0; slot < 5; ++slot) {
        App::Battle::Popup& p = b.popups[slot];
        if (!p.on) continue;
        const float* v = b.vp.m;
        const float cx = v[0] * p.at.x + v[4] * p.at.y + v[8] * p.at.z + v[12];
        const float cy = v[1] * p.at.x + v[5] * p.at.y + v[9] * p.at.z + v[13];
        float cw = v[3] * p.at.x + v[7] * p.at.y + v[11] * p.at.z + v[15];
        if (std::fabs(cw) < 0.01f) cw = 0.01f;
        const std::string t = std::to_string(std::abs(p.amount));
        float px = (cx / cw * 0.5f + 0.5f) * r.screenW(), py = (1 - (cy / cw * 0.5f + 0.5f)) * cr::Renderer::kLogicalH;
        r.screenToLayout(px, py); // (the iPhone layout draws 2D scaled; the projection is the screen's)
        float tx = (px - r.uiX() - 32) / 2, ty = (py - 64) / 2;
        placePopup(b, slot, tx, ty, r.uiX() / 2);
        const float x = tx + 16 + r.uiX() / 2, y = ty + 32, a = 1;
        const int step = (kPopupTime - p.timer) >> 4;
        if (p.type >= 1 && p.type <= 7) { // the label: Blowout! Critical! Weak! / Guard! Miss! Block!
            float lx = x - 72, ly = y - 24, la = 1;
            const int idx = hitLabel(p.type);
            if (p.type < 4) { // __dmg_prc: Blowout / Critical / Weak slide in from the right (x + 18k while the timer is
                // over 0x140) and out to the left (x - 18k under 0x40); the hop table is the others'
                if (p.timer >= 320) { const int k = 4 - (step); lx += 18.0f * float(std::max(0, k)); la = 1 - 0.25f * float(std::max(0, k)); }
                else if (p.timer < 64) { const int k = 4 - (p.timer >> 4); lx -= 18.0f * float(k); la = 1 - 0.25f * float(k); }
            } else if (step < 8)
                ly -= float(kLabelHop[step]);
            m.piece(lx, ly, float(idx % 4 * 144), float(idx / 4 * 24 + 72), 144, 24, a * la);
        }
        const bool number = p.type == cr::kHitNormal || p.type == cr::kHitCritical || p.type == cr::kHitWeak ||
                            p.type == cr::kHitResist;
        if (!number) continue;
        const int style = p.amount < 0 ? 3 : p.type == cr::kHitResist ? 2 : p.type == cr::kHitWeak ? 1 : 0;
        float dx = x - 10.0f * float(t.size());
        const float dy = y - (p.amount < 0 ? 24 : 40);
        for (size_t i = 0; i < t.size(); ++i, dx += 19) {
            const int s = step - int(i);
            const float hop = s >= 0 && s < 8 ? float(kDigitHop[s]) : 0;
            m.piece(dx, dy - hop, float((t[i] - '0') * 24 + style % 2 * 240), float(style / 2 * 24 + 24), 24, 24, a);
        }
    }
    r.setPictureLayer(pictureWas);

    // Top left: the Break badge - the ring, a piece per point, the holder's name (at x - +0x3c: a talk's slide)
    const int g = b.gaugeShown;
    const float hud = -hudSlide;
    if ((talk || results) && hudSlide >= 480) {
        r.setOrigin(r.uiX());
        return;
    }
    r.setOrigin(edge);
    m.setOffset((phone ? 16.0f - ex : 0.0f) + hud, phone ? 32.0f - ey : 0.0f);
    m.piece(0, 0, 0, 120, 64, 64, a);
    for (int i = 0; i < std::min(8, std::abs(g)); ++i) {
        const short* t = kBreakTick[i];
        if (g > 0) m.piece(t[0], t[1], t[2], t[3], 32, 32, a, 0x38 / 255.f, 1, 0xe3 / 255.f);
        else m.piece(t[0], t[1], t[2], t[3], 32, 32, a, 1, 0x14 / 255.f, 0x23 / 255.f);
    }
    if (g != 0 && b.breakPop > 1.0f) { // the label pops in large (12840-12902: tex2d_add_sca at the badge +
        // (32 (s - 1), 10 (s - 1)), x s about its centre, opaque) - the label's own piece, (192 / 256, 120, 64, 64) in menu
        // units (12884 / 12862). The Retina branch's (384 / 512, 240, 128, 128) (12892 / 12854) are the 2048 sheet's pixels;
        // read as menu units they took the item icons at (768 / 1024, 480): three eggs on Even -> Player (#25)
        const float s = b.breakPop, sz = 64 * s, cx = 32 + (s - 1) * 32, cy = 32 + (s - 1) * 10;
        m.pieceTo(cx - sz / 2, cy - sz / 2, sz, sz, g < 0 ? 256 : 192, 120, 64, 64, a);
    } else
        m.piece(0, 0, g == 0 ? 320 : g < 0 ? 256 : 192, 120, 64, 64, a);
    m.setOffset(0, 0);

    r.setOrigin(r.uiX());
    if (!talk && !results) drawBreakFx(app, m); // btl_main 0x5dc
    r.setOrigin(edge);
    // Bottom left: the pair's rows (the one not choosing dimmed)
    const bool choosing = b.phase == App::Battle::Command && b.menu != App::Battle::Top && b.menu != App::Battle::EscapeAsk;
    m.setOffset(hud, 0);
    for (int k = 1; k >= 0; --k)
        drawBattleRow(app, m, k, choosing && !b.rules.pair && b.member != k, a);
    m.setOffset(0, 0);
    if (talk || results) { // (the banner and the menus are the talk's to cover; the results' own)
        r.setOrigin(r.uiX());
        return;
    }

    // The banner: the action's name, the target prompt, the messages
    r.setOrigin(r.uiX());
    if (!b.bannerShown.empty()) { // (font_set_utf16 fills slot 11, drawfont_btl draws it a frame on)
        const float clear[4] = {0, 0, 0, 0}, dark[4] = {0, 0, 0, 0x98 / 255.f};
        const float by = phone ? 32.0f - ey : 0.0f;
        m.quad(88, 4 + by, 24, 24, clear, dark);
        m.quad(112, 4 + by, 351, 24, dark, dark);
        m.quad(463, 4 + by, 24, 24, dark, clear);
        m.setOutline(false); // (the banner's text plain: __menub_mainPut's 0x3783c, drawfont_btl's twin, has no edge)
        // (FUN_0003783c: centred on tex2d x 0x110 - the menus' 272 + 16)
        m.textCentred(b.bannerShown, 288 - m.textWidth(b.bannerShown, 14) / 2, 16 + by, false, 1, 14);
        m.setOutline(true);
    }

    // Right: the menus
    r.setOrigin(wideRight(app));
    // the page as shown (b.view), slid right by b.slide (__menub_mainPut: x + +0x38) - the logic's state swapped
    // for the view's while it draws
    const App::Battle::MenuView& v = b.view;
    struct Keep {
        App::Battle::Menu menu;
        int cursor, member, pick;
        ScrList listScroll;
        int confirm, targetAction;
        bool pair;
        std::vector<int> picks, pickGroup;
    };
    const Keep keep{b.menu, b.cursor, b.member, b.pick, b.listScroll, b.confirm, b.targetAction, b.rules.pair, b.picks, b.pickGroup};
    const float slide = battleMenuSlide(app);
    const bool shown = v.page >= 0 && slide < float(battleSlideDistance(app));
    if (shown) {
        b.menu = v.menu, b.cursor = v.cursor, b.member = v.member, b.pick = v.pick, b.listScroll = v.listScroll;
        b.confirm = v.confirm, b.targetAction = v.targetAction, b.rules.pair = v.pair, b.picks = v.picks, b.pickGroup = v.pickGroup;
        m.setOffset(slide, 0);
    }
    if (shown && !app.optionsOpen) { // (Options covers them while it's up)
        // the HELP board across the top (ComUty_HelpWindowDraw): the item's or gene's target and effect
        auto helpBoard = [&](int item) { drawHelpWindow(app, m, item, a); };
        // (a held control lights only on the page the logic is on - not on one sliding out)
        const bool live = keep.menu == v.menu;
        // (the lists' BackButtonProc type 1 takes (0xc0, 0x11e, 0x100, 0x22), 45901; the command pages' cmd_back (0xc0, 0x120, 0xe8, 0x18))
        const bool lists = b.menu == App::Battle::Genes || b.menu == App::Battle::Items;
        const bool backHeld = live && (lists ? battlePressIn(app, kBackX, kBackY - 2, 256, 34) : battlePressIn(app, kBackX, kBackY, 232, 24));
        switch (b.menu) {
        case App::Battle::Top:
            for (int i = 0; i < 4; ++i) {
                const bool dim = (i == 1 && (!(b.rules.f[0].alive() && b.rules.f[1].alive()) || b.rules.allyAuto)) ||
                                 (i == 2 && b.rules.escapeBlocked);
                // (__menub_mainPut: a plate held lights - never a dimmed one, cmd_bottom's colour not -1)
                const bool held = !dim && live && battlePressIn(app, kButtonX, kButtonY + kButtonStep * float(i), 136, 40);
                drawBattleButton(m, kButtonX, kButtonY + kButtonStep * float(i), kTopIcon[i], kTopWord[i], (b.cursor == i && battleCursorLit(app)) || held, dim, a);
            }
            break;
        case App::Battle::Commands:
            for (int i = 0; i < 4; ++i) {
                const bool dim = i == 1 && battleGenesSilenced(app); // (mainPut: 0xff404040 for +0x8f alone, 13087-13099)
                const bool held = !dim && live && battlePressIn(app, kButtonX, kButtonY + kButtonStep * float(i), 136, 40);
                drawBattleButton(m, kButtonX, kButtonY + kButtonStep * float(i), kCmdIcon[i], kCmdWord[i], (b.cursor == i && battleCursorLit(app)) || held, dim, a);
            }
            m.backBar(kBackX, kBackY, backHeld, a); // (_cmd_back: lit while held - pad_chk_box0(0xc0, 0x120, 0xe8, 0x18))
            break;
        case App::Battle::Targets: { // (mainPut 900..902: _cmd_bottom_teki lit for the cursor's group, 13101-13117)
            const int n = int(b.picks.size());
            const int group = b.pick >= 0 && b.pick < int(b.pickGroup.size()) ? b.pickGroup[size_t(b.pick)] : -1;
            for (int i = 0; i < n; ++i) {
                const bool lit = i < int(b.pickGroup.size()) ? b.pickGroup[size_t(i)] == group : b.pick == i;
                drawBattlePlate(app, m, kPlateX, kPlateBottom - 48.0f * float(n - i), b.picks[size_t(i)], lit, a);
            }
            m.backBar(kBackX, kBackY, backHeld, a);
            break;
        }
        case App::Battle::Items: case App::Battle::Genes: { // MuScrList_Draw, mode 0 (0xbc1e0), in tex2d units
            using namespace campui;
            const bool genes = b.menu == App::Battle::Genes;
            const int n = int(b.picks.size()), have = battleGeneMp(app);
            const bool settled = b.listScroll.key == -1; // (not stepped yet: on its focus)
            const float scroll = settled ? kRowH * float(b.pick) : float(b.listScroll.shown());
            const int focus = settled ? b.pick : scrlist::focusOf(b.listScroll, n); // (__MuScrList_GetFocusPos: lit, its HELP)
            m.setOffset(slide + kListDx, kListDy);
            // row k at (192, 150 + 48 k - offset), the focus row's plate lit (9), cut to y 76..280 (the masks)
            m.setClip(kListTop, kListBottom);
            for (int index = 0; index < n; ++index) {
                const float y = kFocusY + kRowH * float(index) - scroll;
                if (y + kRowH <= kListTop || y >= kListBottom) continue;
                const int it = b.picks[size_t(index)];
                if (genes) { // ComUty_ComPlate_Gene: the plate, icon, name, "MP/" (picture 27 at (188, 34)) and the
                    // cost (three digits to (218, 30)), dim when the MP won't pay
                    const int cost = geneMpCost(app, it);
                    // (0x5a730: MP short of the cost - the name grey (ComPlate_Base's style 2), the digits red (PictNumDraw
                    // style 3); else white digits (0); the plate, icon and "MP/" as ever)
                    const bool short_ = have < cost;
                    drawCampRow(app, m, kRowX, y, it, 0, index == focus, a, short_ ? 2 : 0);
                    m.picture(27, kRowX + 188, y + 34, a);
                    drawShopNumber(m, cost, kRowX + 218, y + 30, 3, 10, a, short_ ? 3 : 0); // (PictNumDraw's field from 0xda, right-aligned)
                } else { // FUN_0005a848: the plate (8 / 9), icon, name, how many at (222, 30)
                    const auto held = app.game.items.find(it);
                    drawCampRow(app, m, kRowX, y, it, held == app.game.items.end() ? 0 : held->second, index == focus, a);
                }
            }
            if (n > 2) { // the jump pills (0x8c over the first rows, 0x8d under the last, at x 0x118: 55945-55970)
                if (focus < 2) m.picture(0x8c, 280, 112 - scroll, a);
                if (focus >= n - 2) m.picture(0x8d, 280, 208 + kRowH * float(n - 1) - scroll, a);
            }
            m.clearClip();
            drawCampScrollBar(m, scroll, n, a); // (ComUty_GuageBarDraw at (456, 72), 208 long)
            // the HELP board (ComUty_HelpWindowDraw on the list's window 5: in and out with it) - the row on the line's
            if (focus >= 0 && focus < n) helpBoard(b.picks[size_t(focus)]);
            m.setOffset(slide, 0);
            m.backBar(btlui::kBackX, btlui::kBackY, backHeld, a); // (MuScrList's BackButtonProc: held)
            break;
        }
        case App::Battle::EscapeAsk: { // _ComUty_YesNoChoiceDraw(.., 6, held): Yes / No plates at (336, 104) / (336, 160)
            // on window 6 (in and out with the page); one lit while a finger holds it (+0x34) - for keys the cursor's
            m.setOffset(slide + kListDx, kListDy);
            const bool hy = live && battlePressIn(app, 336 + kListDx, 104 + kListDy, 136, 40);
            const bool hn = live && battlePressIn(app, 336 + kListDx, 160 + kListDy, 136, 40);
            const bool keys = battleCursorLit(app);
            m.plate(336, 104, 0, 0, hy || (!hn && keys && b.confirm == 0), a, false);
            m.plate(336, 160, 1, 1, hn || (!hy && keys && b.confirm == 1), a, false);
            m.setOffset(slide, 0);
            break;
        }
        }
    }
    if (shown) {
        m.setOffset(0, 0);
        b.menu = keep.menu, b.cursor = keep.cursor, b.member = keep.member, b.pick = keep.pick, b.listScroll = keep.listScroll;
        b.confirm = keep.confirm, b.targetAction = keep.targetAction, b.rules.pair = keep.pair, b.picks = keep.picks;
        b.pickGroup = keep.pickGroup;
    }
    r.setOrigin(r.uiX());
    const char* help = b.phase != App::Battle::Command ? ""
                       : b.menu == App::Battle::Top ? "Up/Down  Enter"
                       : b.menu == App::Battle::EscapeAsk ? "Left/Right  Enter  Esc: no"
                                                          : "Up/Down  Enter  Esc: back";
    if (app.showHud) m.text(help, 300, 368, false, a * 0.6f, 9); // (our key hints)
}

// ---- Battle input ----

void battleKey(App& app, SDL_Keycode key) {
    App::Battle& b = app.battle;
    const bool back = key == SDLK_ESCAPE || key == SDLK_BACKSPACE || key == SDLK_AC_BACK;
    const bool enter = key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE || key == SDLK_E;
    if (battletalk::on(app)) { // a talk: the pages turn as on the field
        if (enter) {
            if (!app.dialogue.empty()) tapDialogue(app);
            else app.tapPending = true;
        }
        return;
    }
    const bool up = key == SDLK_UP || key == SDLK_W, down = key == SDLK_DOWN || key == SDLK_S;
    const bool left = key == SDLK_LEFT || key == SDLK_A, right = key == SDLK_RIGHT || key == SDLK_D;
    // (the Vita: ○ alone goes on - _btl_main 1099, __menuu_MbResultPrc 3 / 6 / 8 (FUN_8100874c's 1);
    // × does nothing there. A defeat (0x513) ends on any of □ × ○ △ START: padButton)
    if (b.phase == App::Battle::Results) {
        if (enter) resultsTap(app);
        return;
    }
    if (b.phase == App::Battle::Won) {
        if (enter) b.wonTap = true;
        return;
    }
    if (b.phase == App::Battle::Lost) {
        if (enter || back) b.lostButton = true; // (keys as the Vita's buttons)
        return;
    }
    if (b.analyze.on) { // Analyze's lines: the next
        if (enter) analyzeTap(app);
        return;
    }
    if (b.phase != App::Battle::Command || !battleMenuReady(app)) return;
    switch (b.menu) {
    case App::Battle::Top:
    case App::Battle::Commands:
        if (up || down) { // (__ScrListSelectSePlay(.., 4, 0, 0): round the four - no mask, a barred one refused as chosen)
            b.cursor = (b.cursor + (up ? 3 : 1)) % 4;
            menuSound(app, se::kCursor);
        } else if (enter) { if (b.menu == App::Battle::Top) battleChooseTop(app, b.cursor); else battleChooseCommand(app, b.cursor); }
        else if (back && b.menu == App::Battle::Commands) battleBack(app);
        break;
    case App::Battle::Targets: { // the cursor from group to group, round the table (as 0x385's swipe)
        const int n = int(b.picks.size());
        if ((up || down || left || right) && n > 0) {
            const int before = b.pick;
            battleTargetStep(app, (up || left) ? -1 : 1);
            if (b.pick != before) menuSound(app, se::kCursor);
        } else if (enter && n > 0) battleChooseTarget(app, b.picks[size_t(b.pick)]);
        else if (back) battleBack(app);
        break;
    }
    case App::Battle::Items:
    case App::Battle::Genes: { // MuScrList: the focus row up or down; ○ the row on the line
        const int n = int(b.picks.size());
        // (the Vita's FUN_8105880a, 64836-64870: a fresh press on the first row up goes to the last, on the last down to
        // the first; the pad's held repeat stops at the ends - padStep; ○ taken only with the rows at rest, 65420-65426)
        if (up || down) battleListFocus(app, n > 0 ? (b.pick + (up ? n - 1 : 1)) % n : 0);
        else if (enter && !scrlist::rests(b.listScroll, b.page)) {
        } else if (enter) {
            if (b.pick < 0 || b.pick >= n) menuSound(app, se::kBuzzer); // (an empty list: GetChoiceListNo's -4)
            else if (b.menu == App::Battle::Genes) battleChooseGene(app, b.picks[size_t(b.pick)]);
            else battleChooseItem(app, b.picks[size_t(b.pick)]);
        } else if (back)
            battleBack(app);
        break;
    }
    case App::Battle::EscapeAsk:
        if (up || down || left || right) { b.confirm ^= 1; menuSound(app, se::kCursor); }
        else if (enter) battleEscapeAnswer(app, b.confirm == 0);
        else if (back) battleEscapeAnswer(app, false, true);
        break;
    }
}

void battleClick(App& app, float px, float py) {
    using namespace btlui;
    App::Battle& b = app.battle;
    float lx, ly;
    app.renderer.toLogical(px, py, lx, ly);
    const float uiX = app.renderer.uiX(), rightX = app.renderer.phoneLayout() ? uiX : 2 * uiX;
    const float cx = (lx - uiX) / 2, rx = (lx - rightX) / 2, my = ly / 2;
    if (battletalk::on(app)) { // a talk: the skip corner, else the next page
        if (skipCorner(app, lx, ly)) holdSkip(app, kSkipPointer, true);
        else if (!app.dialogue.empty()) tapDialogue(app);
        else app.tapArmed = true; // (the script's tap, Call 2001's _pad_chk_trg_up: set as the touch lifts)
        return;
    }
    // (the one-tap phases: the touch lifting anywhere - pressRelease)
    if (b.phase == App::Battle::Results) { // __MbResult_IsTouchChack: _pad_chk_trg_up_box0(0, 0, 480, 320)
        resultsTap(app);
        return;
    }
    if (b.phase == App::Battle::Lost) { // (anywhere: the defeat goes on with a tap)
        b.lostTap = true;
        return;
    }
    if (b.analyze.on) { // _pad_chk_trg_up: anywhere turns Analyze's line
        analyzeTap(app);
        return;
    }
    if (b.phase == App::Battle::Won) { // (anywhere ends the victory's hold)
        b.wonTap = true;
        return;
    }
    if (b.phase != App::Battle::Command || !battleMenuReady(app)) { b.touch = App::Battle::Touch(); return; }
    // the touch lifting: where it went down (battlePressDown) - a click with none, there and then
    if (!b.touch.down || b.touch.page != b.page) battlePressDown(app, px, py);
    App::Battle::Touch t = b.touch;
    b.touch = App::Battle::Touch();
    b.pan = 0;
    if (std::fabs(rx - t.sx) > 6 || std::fabs(my - t.sy) > 6) t.dragged = true;
    const bool lists = b.menu == App::Battle::Genes || b.menu == App::Battle::Items; // (BackButtonProc type 1: 256 x 34 from y 286)
    const bool onBack = lists ? my >= kBackY - 2 && my < kBackY + 32 && rx >= kBackX && rx < kBackX + 256
                              : my >= kBackY && my < kBackY + 24 && rx >= kBackX && rx < kBackX + 232;
    auto buttonAt = [&]() {
        for (int i = 0; i < 4; ++i)
            if (rx >= kButtonX && rx < kButtonX + 136 && my >= kButtonY + kButtonStep * i && my < kButtonY + kButtonStep * i + 40) return i;
        return -1;
    };
    switch (b.menu) {
    case App::Battle::Top:
        if (const int i = buttonAt(); i >= 0) { b.cursor = b.view.cursor = i; battleChooseTop(app, i); } // (the cursor follows the tap: the Vita copy's lit one)
        break;
    case App::Battle::Commands:
        if (const int i = buttonAt(); i >= 0) { b.cursor = b.view.cursor = i; battleChooseCommand(app, i); }
        else if (onBack) battleBack(app);
        break;
    case App::Battle::Targets: {
        // 0x385 (12460-12620) as the touch lifts: one that went down on (or came over) the plates' column takes
        // the plate it lifts on, or Back; one from elsewhere steps a group when it swiped more than 48 sideways
        // (_pad_chk_box: the lift, |x - start x| > 0x30 - right to the group before, left to the next); a tap (not
        // moved more than 7: _pad_chk_ntap1_box0(0x5c, 0, 0xa4, 0x140)) at x 92..256 confirms the cursor's
        const int mode = battlePlateColumn(app, rx, my) ? 1 : t.mode;
        if (mode == 1) {
            if (const int i = battlePlateAt(app, rx, my); i >= 0) {
                b.pick = i;
                battleChooseTarget(app, b.picks[size_t(i)]);
                return;
            }
            if (onBack) { battleBack(app); return; }
        } else if (std::fabs(rx - t.sx) > 0x30) {
            battleTargetStep(app, rx - t.sx > 0 ? -1 : 1);
            return;
        }
        if (std::fabs(rx - t.sx) < 8 && std::fabs(my - t.sy) < 8 && cx >= 0x5c + kListDx && cx <= 0x5c + 0xa4 + kListDx &&
            my >= kListDy && my <= 0x140 + kListDy && !b.picks.empty())
            battleChooseTarget(app, b.picks[size_t(std::clamp(b.pick, 0, int(b.picks.size()) - 1))]);
        break;
    }
    case App::Battle::Items:
    case App::Battle::Genes: {
        // MuScrList_Proc as the touch lifts (scrlist::): a drag's or the gauge's lift moves only the rows; a tap over /
        // under the line a row on, the pills' boxes to the other end, the line's row chosen once the rows rest (+0x50 ==
        // +0x58, no flick) - an empty one -4 (SE 4); Back (BackButtonProc)
        const int n = int(b.picks.size());
        ScrList& sl = b.listScroll;
        scrlist::ready(sl, b.page, b.pick);
        const float lx = rx - kListDx, ly = my - kListDy;
        const bool tap = scrlist::lift(sl, lx, ly, n, battleListClock(app));
        if (scrlist::follow(sl, b.pick, n)) menuSound(app, se::kListFocus);
        if (!tap || t.dragged) break;
        if (const int r = scrlist::tap(sl, lx, ly, n); r == 2) {
            if (n == 0) menuSound(app, se::kBuzzer);
            else if (b.menu == App::Battle::Genes) battleChooseGene(app, b.picks[size_t(b.pick)]);
            else battleChooseItem(app, b.picks[size_t(b.pick)]);
        } else if (r == 1) {
            if (scrlist::follow(sl, b.pick, n)) menuSound(app, se::kListFocus);
        } else if (!r && onBack)
            battleBack(app);
        break;
    }
    case App::Battle::EscapeAsk: // (__ComUty_YesNoChoiceProc: the plates at (336, 104) / (336, 160), 136 x 40, on the lift)
        if (rx >= 336 + kListDx && rx < 472 + kListDx && my >= 104 + kListDy && my < 144 + kListDy) battleEscapeAnswer(app, true);
        else if (rx >= 336 + kListDx && rx < 472 + kListDx && my >= 160 + kListDy && my < 200 + kListDy) battleEscapeAnswer(app, false);
        break;
    }
}


} // namespace crapp
