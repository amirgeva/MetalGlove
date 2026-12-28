#include "core/heroes.h"

namespace glove {
namespace {

// clang-format off
const HeroDef kHeroes[kHeroCount] = {
    //  name       speed armour  shot        melee       magic   bars: SPD ARM SHT FGT MAG
    {"WARRIOR",   92.f, 0.80f,  2, 250.f,   2, 0.28f,   1,      {2, 4, 4, 5, 1}},
    {"GUARDIAN",  98.f, 0.62f,  1, 290.f,   1, 0.22f,   2,      {3, 5, 2, 4, 3}},
    {"WIZARD",    95.f, 1.00f,  2, 300.f,   1, 0.45f,   3,      {2, 2, 5, 1, 5}},
    {"ARCHER",   118.f, 0.92f,  1, 400.f,   1, 0.32f,   2,      {5, 3, 3, 2, 3}},
};
// clang-format on

}  // namespace

const HeroDef& heroDef(Hero h) { return kHeroes[int(h)]; }

}  // namespace glove
