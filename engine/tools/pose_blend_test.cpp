// The motion cross-fade (mdl_set_act_motion / mdl_actctl_prc / __mceActionSegment_calcBlendTransform)
// and actions with empty segments past the last node (c111's warp crystal)
#include "scene/pose.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
bool near(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }

// One node; a constant translation x and a Z turn (Euler XYZ, turns) keyed at frames 0 and 10
cr::Action action(float tx, float turn, size_t segments = 1) {
    cr::Action a;
    a.duration = 10;
    a.segments.resize(segments);
    cr::Track t, r;
    t.type = 1, t.comps = 3, r.type = 5, r.comps = 3;
    for (float f : {0.0f, 10.0f}) {
        cr::Key k;
        k.time = f, k.mode = 1, k.n = 1;
        k.v[0] = tx;
        t.keys.push_back(k);
        k.v[0] = 0, k.v[2] = turn;
        r.keys.push_back(k);
    }
    a.segments[0] = {t, r};
    return a;
}

float zTurn(const cr::NodePose& p) { return std::atan2(p.cols[0][1], p.cols[0][0]) / 6.28318530718f; }
} // namespace

int main() {
    int bad = 0;
    cr::Skeleton sk;
    sk.nodes.resize(1);
    const std::vector<cr::Action> acts = {action(2, 0), action(6, 0.25f)};
    std::vector<cr::NodePose> p;
    // half and half: translations summed by weight, rotations slerped
    cr::computeBlendedLocalPoses(sk, &acts[0], 0, &acts[1], 0, 0.5f, p);
    bad += !near(p[0].t[0], 4) || !near(zTurn(p[0]), 0.125f) || !near(p[0].s[0], 1);
    // the step sequence: change -> one frame blended (time held at 0), one frame of the new at 0, then on
    cr::MotionBlend mb;
    float time = 3;
    bad += mb.step(0, time, 1, acts) || mb.under(acts) || mb.lag() != 0; // the first action: no blend
    time = 4;
    bad += mb.step(0, time, 1, acts);                   // runs
    time = 0;                                           // (a change: the caller resets the time)
    bad += !mb.step(1, time, 1, acts) || mb.under(acts) != &acts[0] || !near(mb.fromTime, 5) || !near(mb.weight(), 0.5f); // (the old at its next frame)
    bad += !mb.step(1, time, 1, acts) || mb.under(acts) || time != 0; // the new alone, still at its first frame
    bad += mb.step(1, time, 1, acts) || !near(mb.lag(), 1);          // then it runs (the caller advances it), a frame behind
    // a change made in the frame (change): blended at once with the old at its next frame, then the new
    // alone at 0, then on; a cut shows the new at 0 at once
    cr::MotionBlend now;
    time = 5;
    now.step(0, time, 1, acts);
    now.change(1, 6, false, acts);
    time = 0;
    bad += now.under(acts) != &acts[0] || !near(now.fromTime, 6) || !near(now.weight(), 0.5f) || now.lag() != 0;
    bad += !now.step(1, time, 1, acts) || now.under(acts) || time != 0 || now.lag() != 1;
    bad += now.step(1, time, 1, acts) || now.lag() != 1;
    now.change(0, 1, true, acts);
    time = 0;
    bad += now.under(acts) || now.step(0, time, 1, acts) || now.lag() != 0;
    // Anim2 on the action playing: a cut to its start
    now.restart(0, 3, 2, acts);
    bad += now.under(acts) != nullptr;
    // sub-frame updates: blended for the first frame's length only
    cr::MotionBlend fine;
    time = 0;
    fine.step(0, time, 0.25f, acts);
    fine.step(1, time, 0.25f, acts);
    int blended = 0, heldUpdates = 0;
    for (int i = 0; i < 12; ++i) {
        if (fine.under(acts)) ++blended;
        if (fine.step(1, time, 0.25f, acts)) ++heldUpdates;
    }
    bad += blended != 4 || heldUpdates != 7;
    // c111: 13 segments for 12 nodes, the last empty - segment i on node i
    cr::Skeleton s12;
    s12.nodes.resize(12);
    cr::Action spin = action(0, 0.5f, 13);
    spin.segments[3] = spin.segments[0], spin.segments[0].clear();
    bad += !cr::emptyTail(s12, spin);
    cr::computeLocalPoses(s12, &spin, 5, p);
    bad += !near(std::fabs(zTurn(p[3])), 0.5f) || !near(zTurn(p[0]), 0); // node 3 turned, node 0 at rest
    cr::Action keyedTail = spin;
    keyedTail.segments[12] = keyedTail.segments[3];
    bad += cr::emptyTail(s12, keyedTail);

    // A looping track's last partial frame interpolates back toward loopStart,
    // never into the action's non-looping tail (the battle wing / weapon snap).
    cr::Action loop;
    loop.duration = 5;
    loop.segments.resize(1);
    cr::Track move;
    move.type = 1, move.comps = 3;
    for (float f : {0.0f, 5.0f}) {
        cr::Key k;
        k.time = f, k.mode = 1, k.n = 1;
        k.v[0] = f;
        move.keys.push_back(k);
    }
    loop.segments[0].push_back(move);
    float sample[4] = {};
    bad += !cr::evaluateTrackLooped(move, 3.5f, 1.0f, 4.0f, sample) || !near(sample[0], 2.0f);
    bad += !cr::evaluateTrackLooped(move, 4.0f, 1.0f, 4.0f, sample) || !near(sample[0], 1.0f);
    bad += !cr::evaluateTrackLooped(move, 4.5f, 1.0f, 4.0f, sample) || !near(sample[0], 1.5f);
    cr::computeLocalPoses(sk, &loop, 3.5f, p, 1.0f, 4.0f);
    bad += !near(p[0].t[0], 2.0f);
    cr::computeLocalPoses(sk, &loop, 4.5f, p, 1.0f, 4.0f);
    bad += !near(p[0].t[0], 1.5f);
    // During a change, the incoming action's loop range is applied independently of the old pose.
    cr::computeBlendedLocalPoses(sk, &loop, 3.5f, &loop, 4.5f, 0.5f, p, -1.0f, -1.0f, 1.0f, 4.0f);
    bad += !near(p[0].t[0], 2.5f);

    // A turn keyed as its other Euler triple from one frame to the next ((x, y, z) and (x + 1/2, 1/2 - y, z + 1/2) turns:
    // one rotation, j001's head in its motion 3): drawn between the two frames - alone, and under a blend -, still that
    // turn, not the angles' halfway point (CR1-U #24: 169 degrees off for a moment)
    {
        cr::Action flip;
        flip.duration = 2;
        flip.segments.resize(1);
        cr::Track r;
        r.type = 5, r.comps = 3;
        const float triples[2][3] = {{0.1f, 0.2f, 0.3f}, {0.6f, 0.3f, 0.8f}};
        for (int f = 0; f < 2; ++f) {
            cr::Key k;
            k.time = float(f), k.mode = 1, k.n = 1;
            for (int c = 0; c < 3; ++c) k.v[c] = triples[f][c];
            r.keys.push_back(k);
        }
        flip.segments[0].push_back(r);
        std::vector<cr::NodePose> a, b, mid;
        cr::computeLocalPoses(sk, &flip, 0, a);
        cr::computeLocalPoses(sk, &flip, 1, b);
        const auto apart = [](const cr::NodePose& x, const cr::NodePose& y) {
            float d = 0;
            for (int c = 0; c < 3; ++c)
                for (int k = 0; k < 3; ++k) d = std::max(d, std::fabs(x.cols[c][k] - y.cols[c][k]));
            return d;
        };
        bad += apart(a[0], b[0]) > 1e-4f; // (the two triples: one turn)
        for (float t : {1.0f / 3, 0.5f, 2.0f / 3}) {
            cr::computeLocalPoses(sk, &flip, t, mid);
            bad += apart(mid[0], a[0]) > 1e-3f;
            cr::computeBlendedLocalPoses(sk, &flip, t, &flip, t, 0.5f, mid);
            bad += apart(mid[0], a[0]) > 1e-3f;
        }
        // (and a real turn between two frames: slerped - a Z turn of 0.1 keyed over one frame, a third of it a third in)
        r.keys[0].v[0] = r.keys[0].v[1] = r.keys[0].v[2] = 0, r.keys[1].v[0] = r.keys[1].v[1] = 0, r.keys[1].v[2] = 0.1f;
        flip.segments[0] = {r};
        cr::computeLocalPoses(sk, &flip, 1.0f / 3, mid);
        bad += !near(zTurn(mid[0]), 0.1f / 3);
    }

    std::printf("pose blend: weighted sum, slerp, 2-frame change, changes in the frame, cuts, sub-frame steps, loop boundary, a turn keyed "
                "as its other Euler triple, empty tail; %d problems\n", bad);
    return bad ? 1 : 0;
}
