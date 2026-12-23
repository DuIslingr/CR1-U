#pragma once
// MCA_ animations and skeletal posing — see docs/FORMATS.md ("MCA_", "Skinning").

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace cr {

struct Key {
    float time = 0;
    uint8_t mode = 0;   // 1 linear, 2 Hermite, 3 step
    uint8_t n = 0;      // values per component group: 1 = value, 3 = value, in, out
    float v[12] = {};   // value[comps], in[comps], out[comps]
};

struct Track {
    uint8_t type = 0;   // 1 translation, 5 Euler XYZ rotation (turns), 11 scale, 12 visibility
    uint8_t comps = 0;  // 0 = unsupported encoding (skipped)
    std::vector<Key> keys;
};

struct Action {
    std::string name;
    float duration = 0; // frames
    uint32_t objClass = 0, objId = 0, objUser = 0; // the record header's class / id / user words
    uint32_t gid = 0xffffffff; // its gid: what an Animatable's (Appearance's, TransformTree's) refGid names (_mceActionTable_findAction)
    int table = 0;             // the package's action file (an ActionTable) it came from: _mdl_set_act binds one table
    int wrap = 2;              // the header's second byte (+0x3c): 2 a frame past the duration wraps (modf), 1 the last keys hold
                               // (_mceAnimatable_setFrame_i 121346)
    std::vector<std::vector<Track>> segments; // segment i animates skeleton node i
};

// Parses an MCA_ block at data[pos]. Appends its actions to `out`.
bool parseMca(const uint8_t* data, size_t size, size_t pos, std::vector<Action>& out,
              std::string* error = nullptr);

// Evaluates a track at `time` into out[comps]. Returns false if the result is unusable.
bool evaluateTrack(const Track& track, float time, float* out);
// As above, but interpolates the last loop frame toward loopStart instead of sampling the
// non-looping continuation after loopEnd. Times at or beyond loopEnd wrap into the loop.
bool evaluateTrackLooped(const Track& track, float time, float loopStart, float loopEnd, float* out);
// What both take a moment between two whole frames from: those frames sampled - `a` the one before, `b` the next (after a
// loop's last frame, its start; no loop: loopEnd <= loopStart) - and how far between them (`frac`): 2. A whole frame, or a
// moment where either can't be sampled (sampled as it is): 1, `a` alone. 0: neither. (A rotation is blended as a rotation
// from these: scene/pose.cpp)
int sampleTrackFrames(const Track& track, float time, float loopStart, float loopEnd, float* a, float* b, float& frac);

} // namespace cr
