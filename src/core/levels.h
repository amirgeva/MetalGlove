#pragma once

#include <string>
#include <vector>

namespace glove {

// Levels are drawn as text, one character per tile:
//
//   #  wall          k  key            g  ghost            G  ghost generator
//   .  floor         f  food           r  grunt            U  grunt generator
//   D  door          p  potion         d  demon            M  demon generator
//   X  exit          t  treasure       R  reaper
//   1  2  where the players start
//
// Doors that touch open together, for one key.
struct LevelDef {
    const char* name;
    int strength;     // level of the monsters and generators, 1..3
    const char* map;  // rows separated by newlines
};

int levelCount();
const LevelDef& levelDef(int index);  // any index >= 0: the levels repeat

std::vector<std::string> levelRows(const LevelDef& def);

}  // namespace glove
