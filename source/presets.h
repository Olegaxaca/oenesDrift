// Заводские пресеты: указаны только отличия от значений по умолчанию.
#pragma once
#include "dsp.h"
#include <utility>
#include <vector>

namespace drift {

struct Preset { const char* name; std::vector<std::pair<int, double>> set; };

inline const std::vector<Preset>& presets ()
{
    static const std::vector<Preset> list = {
        {"Dusk Field", {}},
        {"Morning Haze", {{kShape, .55}, {kCutoff, .7}, {kAttack, .5}, {kRelease, .65}, {kNoise, .15}, {kRevMix, .6}}},
        {"Glass Rain", {{kShape, .75}, {kCutoff, .4}, {kAttack, 0}, {kSustain, 0}, {kDecay, .2}, {kRelease, .2},
                        {kPluck, .7}, {kPluckTime, .2}, {kDlyMix, .45}, {kRevSize, .75}, {kShimmer, .3}}},
        {"Warm Tape", {{kShape, .55}, {kCutoff, .48}, {kAttack, .04}, {kDecay, .4}, {kSustain, .35}, {kRelease, .3},
                       {kPluck, .25}, {kNoise, .2}, {kDepth, .55}, {kRevMix, .4}, {kShimmer, 0}}},
        {"Deep Drone", {{kShape, 0}, {kCutoff, .32}, {kAttack, .6}, {kRelease, .8}, {kDetune, .5}, {kOscBOct, .25},
                        {kOscBLevel, .5}, {kRevSize, .85}, {kRevDamp, .65}, {kShimmer, 0}, {kDepth, .65}, {kRate, .15}}},
        {"Shimmer Sky", {{kShape, .9}, {kCutoff, .8}, {kAttack, .45}, {kRelease, .7}, {kShimmer, .85},
                         {kRevSize, .85}, {kRevDamp, .2}, {kRevMix, .65}}},
        {"Night Wind", {{kNoise, .75}, {kCutoff, .45}, {kReso, .7}, {kAttack, .55}, {kRelease, .7}, {kDepth, .9},
                        {kRate, .25}, {kOscBLevel, 0}, {kShimmer, 0}}},
        {"Soft Keys", {{kShape, .8}, {kCutoff, .55}, {kAttack, .02}, {kDecay, .35}, {kSustain, .25}, {kRelease, .35},
                       {kDetune, .2}, {kNoise, 0}, {kDlyMix, .3}, {kRevMix, .4}}},
    };
    return list;
}

inline double presetValue (int preset, int id)
{
    for (const auto& kv : presets ()[preset].set)
        if (kv.first == id)
            return kv.second;
    return kInfo[id].def;
}

} // namespace drift
