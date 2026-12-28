#pragma once

#include <cstdint>

#include "gfx/canvas.h"

// Procedural art. Nothing here touches SDL; everything is drawn into a
// Canvas (through a Pen) or straight into an ARGB pixel buffer.
namespace glove::art {

constexpr int kThemeCount = 4;   // kinds of stone, one per level in turn
constexpr int kTilePx = 24;
constexpr int kCell = 40;        // sprite cells are this big, with the origin in the middle
constexpr int kWalkFrames = 4;
constexpr int kPoses = kWalkFrames + 1;  // the last one is throwing or hitting

enum Cell : uint8_t { kFloorCell, kWallCell, kExitCell };

RGBA heroColor(int hero);
RGBA monsterColor(int kind, int level);

// Seen from above, facing east, in pixels around the origin. Turn the pen to
// face another way. Heroes and kinds are numbered as in the core.
void hero(const Pen& p, int hero, int pose);
void monster(const Pen& p, int kind, int level, int pose);
void heroShot(const Pen& p, int hero);
void fireball(const Pen& p);

// 24 x 24 tiles, in pixels.
void generator(const Pen& p, int kind, int level);
void key(const Pen& p);
void potion(const Pen& p);
void treasure(const Pen& p);
constexpr int kFoods = 3;
void food(const Pen& p, int which);
// Which neighbours carry the door on: 1 east, 2 south, 4 west, 8 north.
void door(const Pen& p, int joins);

void glow(const Pen& p);    // unit square: soft white light
void shadow(const Pen& p);  // unit square: soft black blot
void panel(const Pen& p);   // 24 x 24 box for nine-slice scaling

// The floor, walls and exits of a whole level: cols * 24 by rows * 24 opaque
// ARGB pixels.
void dungeon(uint32_t* px, int cols, int rows, const uint8_t* cells, int theme);
// The stone behind the side panel, w * h opaque ARGB pixels.
void slab(uint32_t* px, int w, int h);

// Riveted steel lettering. Units are font pixels; the text fills
// (length * 6) x 8 units with its shadow.
void logo(const Pen& p, const char* text);

void icon(const Pen& p, bool background);  // unit square: a steel gauntlet

}  // namespace glove::art
