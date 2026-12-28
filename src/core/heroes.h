#pragma once

namespace glove {

enum class Hero { Warrior, Guardian, Wizard, Archer, Count };
constexpr int kHeroCount = int(Hero::Count);

struct HeroDef {
    const char* name;
    float speed;        // px/s
    float armour;       // share of the damage that gets through
    int shotDamage;     // monster and generator levels taken off by a shot
    float shotSpeed;    // px/s
    int meleeDamage;    // the same, for a blow by hand
    float meleePeriod;  // seconds between blows
    int magic;          // levels a potion takes off everything on the screen
    int bars[5];        // 1..5 for the menu: speed, armour, shot, fight, magic
};

const HeroDef& heroDef(Hero h);

}  // namespace glove
