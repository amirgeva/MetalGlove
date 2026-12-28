#include "core/autopilot.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <queue>
#include <utility>

namespace glove {
namespace {

constexpr int kFar = 1 << 28;
constexpr int kReaction = 18;   // ticks
constexpr int kPatience = 960;  // ticks of shooting from one place
constexpr int kMoveOn = 150;    // ticks of walking on after that

int tileOf(float v) { return int(std::floor(v / float(kTile))); }
float centreOf(int t) { return (float(t) + 0.5f) * float(kTile); }
int sign(float v, float dead) { return v > dead ? 1 : (v < -dead ? -1 : 0); }

}  // namespace

// Finds the cheapest way to everything, then picks the best thing to walk to.
void Autopilot::plan(const World& w, int player) {
    const Player& p = w.player(player);
    const int cols = w.cols(), rows = w.rows(), n = cols * rows;
    const int start = tileOf(p.y) * cols + tileOf(p.x);
    std::vector<int> extra(size_t(n), 0);
    for (const Monster& m : w.monsters()) {
        const int t = tileOf(m.y) * cols + tileOf(m.x);
        if (t < 0 || t >= n) continue;
        extra[size_t(t)] += m.kind == MonsterKind::Reaper ? 12 : 1;
    }
    cost_.assign(size_t(n), kFar);
    from_.assign(size_t(n), -1);
    using Entry = std::pair<int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    cost_[size_t(start)] = 0;
    open.push({0, start});
    while (!open.empty()) {
        const auto [c, t] = open.top();
        open.pop();
        if (c > cost_[size_t(t)]) continue;
        const int x = t % cols, y = t / cols;
        if (w.tile(x, y) == Tile::Exit && t != start) continue;  // the way out is not a way through
        const int nx[4] = {x + 1, x - 1, x, x}, ny[4] = {y, y, y + 1, y - 1};
        for (int k = 0; k < 4; ++k) {
            const Tile tile = w.tile(nx[k], ny[k]);
            if (tile == Tile::Wall || (tile == Tile::Door && w.keys() == 0)) continue;
            const int u = ny[k] * cols + nx[k];
            const int d = c + 1 + extra[size_t(u)] + (tile == Tile::Door ? 4 : 0) + (w.generatorAt(nx[k], ny[k]) ? 8 : 0);
            if (d >= cost_[size_t(u)]) continue;
            cost_[size_t(u)] = d;
            from_[size_t(u)] = t;
            open.push({d, u});
        }
    }

    int best = -1, bestCost = kFar;
    auto offer = [&](int t, int c) {
        if (cost_[size_t(t)] < kFar && c < bestCost) {
            bestCost = c;
            best = t;
        }
    };
    for (int t = 0; t < n; ++t) {
        const int x = t % cols, y = t / cols, c = cost_[size_t(t)];
        if (c >= kFar) continue;
        switch (w.item(x, y)) {
            case Item::Food:
                if (p.health < 350.f) offer(t, c - 40);
                else if (c < 16) offer(t, c);
                break;
            case Item::Key: offer(t, c + 4); break;
            case Item::Potion:
                if (p.potions < kMaxPotions && c < 20) offer(t, c);
                break;
            case Item::Treasure:
                if (c < 14 && p.health > 250.f) offer(t, c);
                break;
            case Item::None: break;
        }
        if (w.tile(x, y) == Tile::Exit) offer(t, c + 60);
    }
    path_.clear();
    for (int t = best; t >= 0 && t != start; t = from_[size_t(t)]) path_.push_back(t);
}

int Autopilot::aim(const World& w, int player) const {
    const Player& p = w.player(player);
    int best = -1;
    float bestD = 280.f;
    for (int d = 0; d < 8; ++d) {
        const Vec v = dirVec(d);
        // As finely as a real shot moves, or it seems to fit past wall corners.
        for (float r = 5.f; r < bestD; r += 2.f) {
            const float x = p.x + v.x * r, y = p.y + v.y * r;
            if (!w.inView(x, y, 0.f)) break;
            const int tx = tileOf(x), ty = tileOf(y);
            if (w.generatorAt(tx, ty)) {
                bestD = r;
                best = d;
                break;
            }
            if (w.solid(tx, ty)) break;
            const Item it = w.item(tx, ty);
            if (it == Item::Food || it == Item::Potion) break;
            bool foe = false, reaper = false;
            for (const Monster& m : w.monsters()) {
                if (std::max(std::fabs(m.x - x), std::fabs(m.y - y)) > kMonsterR + 1.f) continue;
                if (m.kind == MonsterKind::Reaper) reaper = true;
                else foe = true;
            }
            if (reaper) break;
            if (foe) {
                bestD = r;
                best = d;
                break;
            }
        }
    }
    return best;
}

Input Autopilot::drive(const World& w, int player) {
    Input in;
    const Player& p = w.player(player);
    if (w.phase() != Phase::Play || p.state != PlayerState::Alive) return in;
    if (level_ != w.level()) {
        level_ = w.level();
        path_.clear();
        planIn_ = 0;
        stuck_ = shake_ = 0;
    }

    if (magicIn_ > 0) --magicIn_;
    if (p.potions > 0 && magicIn_ == 0) {
        int close = 0;
        bool reaper = false;
        for (const Monster& m : w.monsters()) {
            const float d = std::hypot(m.x - p.x, m.y - p.y);
            close += d < 90.f;
            reaper = reaper || (m.kind == MonsterKind::Reaper && d < 60.f);
        }
        if (reaper || close >= 9 || (p.health < 150.f && close >= 4)) {
            in.magic = true;
            magicIn_ = 90;
            return in;
        }
    }

    // It takes a moment to react to something new to shoot at, and it does not
    // stand in one place for ever.
    int shot = aim(w, player);
    if (shot != aimDir_) {
        aimDir_ = shot;
        react_ = kReaction;
    }
    if (react_ > 0) --react_;
    if (shot >= 0 && react_ == 0 && ++standing_ > kPatience) moveOn_ = kMoveOn;
    if (moveOn_ > 0) {
        --moveOn_;
        standing_ = 0;
    }
    if (shot >= 0 && react_ == 0 && moveOn_ == 0) {
        const Vec v = dirVec(shot);
        in.dx = sign(v.x, 0.1f);
        in.dy = sign(v.y, 0.1f);
        in.fire = true;
        stuck_ = 0;
        return in;
    }

    if (shake_ > 0) {
        --shake_;
        const Vec v = dirVec(shakeDir_);
        in.dx = sign(v.x, 0.1f);
        in.dy = sign(v.y, 0.1f);
        return in;
    }
    if (--planIn_ <= 0) {
        planIn_ = 12;
        plan(w, player);
    }
    while (!path_.empty()) {
        const int t = path_.back();
        const float dx = centreOf(t % w.cols()) - p.x, dy = centreOf(t / w.cols()) - p.y;
        if (std::max(std::fabs(dx), std::fabs(dy)) < 3.f) {
            path_.pop_back();
            continue;
        }
        in.dx = sign(dx, 1.5f);
        in.dy = sign(dy, 1.5f);
        break;
    }
    if (std::hypot(p.x - lastX_, p.y - lastY_) > 4.f) {
        lastX_ = p.x;
        lastY_ = p.y;
        stuck_ = 0;
        standing_ = 0;
    } else if (++stuck_ > 150) {
        stuck_ = 0;
        shake_ = 30;
        shakeDir_ = int(rng_.below(8));
    }
    return in;
}

}  // namespace glove
