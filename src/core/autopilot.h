#pragma once

#include <cstdint>
#include <vector>

#include "core/rng.h"
#include "core/world.h"

namespace glove {

// Plays one hero: collects what is worth having, shoots what is in line and
// heads for the exit. Used by the menu's demo, the screenshots and the tests.
class Autopilot {
public:
    explicit Autopilot(uint64_t seed = 1) : rng_(seed) {}

    // Call once per tick; returns what the player holds down.
    Input drive(const World& w, int player);

private:
    void plan(const World& w, int player);
    int aim(const World& w, int player) const;  // a direction worth shooting in, or -1

    Rng rng_;
    std::vector<int> cost_, from_;
    std::vector<int> path_;  // tiles still to walk, nearest last
    int level_ = -1;
    int planIn_ = 0;   // ticks until the next plan
    int magicIn_ = 0;
    int stuck_ = 0;    // ticks without getting anywhere
    int shake_ = 0;    // ticks left of a random step
    int aimDir_ = -1;
    int react_ = 0;     // ticks until it notices the target
    int standing_ = 0;  // ticks spent shooting from one place
    int moveOn_ = 0;    // ticks left of walking without shooting
    int shakeDir_ = 0;
    float lastX_ = 0.f, lastY_ = 0.f;
};

}  // namespace glove
