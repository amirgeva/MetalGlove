#include "core/world.h"

#include <algorithm>
#include <cmath>

namespace glove {
namespace {

constexpr float kClearTime = 2.2f;     // from the last player leaving to the next level
constexpr float kActiveMargin = 84.f;  // monsters this far outside the view still move
constexpr float kShotR = 2.f;
constexpr float kMinShotGap = 0.16f;
constexpr float kFireballSpeed = 150.f;
constexpr float kHugeDist = 1e9f;

struct MonsterDef {
    const char* name;
    float speed;
    float damage;  // per level, before armour
    float period;  // seconds between blows
    int score;     // per level
};

const MonsterDef kMonsters[kMonsterKinds] = {
    {"GHOST", 74.f, 12.f, 0.f, 10},
    {"GRUNT", 62.f, 8.f, 0.55f, 10},
    {"DEMON", 52.f, 7.f, 0.60f, 15},
    {"REAPER", 60.f, 0.f, 0.f, 1000},
};
constexpr float kFireballDamage = 11.f;  // per level
constexpr float kDrainRate = 50.f;      // per second

const Vec kDirs[8] = {{1.f, 0.f},  {0.70710678f, 0.70710678f},   {0.f, 1.f},  {-0.70710678f, 0.70710678f},
                      {-1.f, 0.f}, {-0.70710678f, -0.70710678f}, {0.f, -1.f}, {0.70710678f, -0.70710678f}};

int tileOf(float v) { return int(std::floor(v / float(kTile))); }
float centreOf(int t) { return (float(t) + 0.5f) * float(kTile); }
float cheb(float dx, float dy) { return std::max(std::fabs(dx), std::fabs(dy)); }

}  // namespace

Vec dirVec(int dir) { return kDirs[dir & 7]; }

int dirFrom(int dx, int dy) {
    static const int table[3][3] = {{5, 6, 7}, {4, 0, 0}, {3, 2, 1}};
    return table[std::clamp(dy, -1, 1) + 1][std::clamp(dx, -1, 1) + 1];
}

int dirToward(float dx, float dy) {
    const float ax = std::fabs(dx), ay = std::fabs(dy);
    const int sx = ax * 2.4142f < ay ? 0 : (dx > 0.f) - (dx < 0.f);  // tan(67.5 degrees)
    const int sy = ay * 2.4142f < ax ? 0 : (dy > 0.f) - (dy < 0.f);
    return dirFrom(sx, sy);
}

const char* monsterName(MonsterKind k) { return kMonsters[int(k)].name; }

World::World(uint64_t seed) : rng_(seed) {}

// ---------------------------------------------------------------- set-up

void World::newGame(const std::vector<Hero>& heroes, int level) {
    playerCount_ = std::min(int(heroes.size()), kMaxPlayers);
    for (int i = 0; i < kMaxPlayers; ++i) {
        players_[i] = Player{};
        inputs_[i] = Input{};
        if (i >= playerCount_) continue;
        players_[i].state = PlayerState::Alive;
        players_[i].hero = heroes[size_t(i)];
        players_[i].health = kStartHealth;
    }
    keys_ = 0;
    startLevel(level);
}

void World::startLevel(int level) {
    level_ = level;
    strengthBonus_ = level / levelCount();
    hurry_ = std::pow(0.85f, float(strengthBonus_));
    loadLevel(levelDef(level));
    emit(Ev::LevelStart, viewX_ + kViewW * 0.5f, viewY_ + kViewH * 0.5f, -1, level);
}

void World::loadLevel(const LevelDef& def) {
    const std::vector<std::string> rows = levelRows(def);
    rows_ = int(rows.size());
    cols_ = rows_ ? int(rows[0].size()) : 0;
    const size_t n = size_t(cols_) * size_t(rows_);
    tiles_.assign(n, Tile::Floor);
    items_.assign(n, Item::None);
    gens_.assign(n, 0);
    first_.assign(n, -1);
    generators_.clear();
    monsters_.clear();
    shots_.clear();
    const int strength = std::clamp(def.strength + strengthBonus_, 1, 3);
    for (int y = 0; y < rows_; ++y) {
        for (int x = 0; x < cols_; ++x) {
            const char ch = x < int(rows[size_t(y)].size()) ? rows[size_t(y)][size_t(x)] : '#';
            const size_t k = index(x, y);
            const float cx = centreOf(x), cy = centreOf(y);
            auto generator = [&](MonsterKind kind) {
                Generator g;
                g.tx = x;
                g.ty = y;
                g.kind = kind;
                g.level = strength;
                g.timer = rng_.uniform(0.3f, 1.8f);
                generators_.push_back(g);
                gens_[k] = int(generators_.size());
            };
            switch (ch) {
                case '#': tiles_[k] = Tile::Wall; break;
                case 'D': tiles_[k] = Tile::Door; break;
                case 'X': tiles_[k] = Tile::Exit; break;
                case 'k': items_[k] = Item::Key; break;
                case 'f': items_[k] = Item::Food; break;
                case 'p': items_[k] = Item::Potion; break;
                case 't': items_[k] = Item::Treasure; break;
                case 'g': addMonster(MonsterKind::Ghost, strength, cx, cy); break;
                case 'r': addMonster(MonsterKind::Grunt, strength, cx, cy); break;
                case 'd': addMonster(MonsterKind::Demon, strength, cx, cy); break;
                case 'R': addMonster(MonsterKind::Reaper, 1, cx, cy); break;
                case 'G': generator(MonsterKind::Ghost); break;
                case 'U': generator(MonsterKind::Grunt); break;
                case 'M': generator(MonsterKind::Demon); break;
                case '1': starts_[0] = Vec{cx, cy}; break;
                case '2': starts_[1] = Vec{cx, cy}; break;
                default: break;
            }
        }
    }
    phase_ = Phase::Play;
    phaseTime_ = 0.f;
    levelTime_ = 0.f;
    placePlayers();
    updateCamera();
    fileMonsters();
}

void World::placePlayers() {
    for (int i = 0; i < playerCount_; ++i) {
        Player& p = players_[i];
        if (p.state == PlayerState::Dead) p.health = kReviveHealth;
        p.state = PlayerState::Alive;
        p.x = starts_[i].x;
        p.y = starts_[i].y;
        p.dir = 0;
        p.fireT = p.meleeT = p.attackT = p.hurtT = 0.f;
        p.warned = p.health < kLowHealth;
    }
}

void World::setPosition(int player, float x, float y) {
    players_[player].x = x;
    players_[player].y = y;
    updateCamera();
}

void World::addMonster(MonsterKind kind, int level, float x, float y) {
    Monster m;
    m.id = nextId_++;
    m.kind = kind;
    m.level = level;
    m.x = x;
    m.y = y;
    m.shootT = rng_.uniform(0.6f, 1.8f);
    monsters_.push_back(m);
}

void World::emit(Ev type, float x, float y, int a, int b, int c) { events_.push_back(Event{type, x, y, a, b, c}); }

std::vector<Event> World::takeEvents() {
    std::vector<Event> out;
    out.swap(events_);
    return out;
}

// ---------------------------------------------------------------- queries

const Generator* World::generatorAt(int tx, int ty) const {
    if (!inside(tx, ty)) return nullptr;
    const int g = gens_[index(tx, ty)];
    return g ? &generators_[size_t(g - 1)] : nullptr;
}

bool World::solid(int tx, int ty) const {
    if (!inside(tx, ty)) return true;
    const Tile t = tiles_[index(tx, ty)];
    return t == Tile::Wall || t == Tile::Door || gens_[index(tx, ty)] != 0;
}

bool World::playerShooting(int i) const {
    for (const Shot& s : shots_)
        if (s.owner == i) return true;
    return false;
}

bool World::inView(float x, float y, float margin) const {
    return x >= viewX_ - margin && y >= viewY_ - margin && x < viewX_ + float(kViewW) + margin &&
           y < viewY_ + float(kViewH) + margin;
}

bool World::clearLine(float x0, float y0, float x1, float y1) const {
    const float dx = x1 - x0, dy = y1 - y0;
    const int steps = std::max(1, int(std::ceil(cheb(dx, dy) / 6.f)));
    for (int i = 0; i <= steps; ++i) {
        const float t = float(i) / float(steps);
        if (solid(tileOf(x0 + dx * t), tileOf(y0 + dy * t))) return false;
    }
    return true;
}

int World::nearestPlayer(float x, float y) const {
    int best = -1;
    float bestD = kHugeDist;
    for (int i = 0; i < playerCount_; ++i) {
        const Player& p = players_[i];
        if (p.state != PlayerState::Alive) continue;
        const float d = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

// Files every monster under its tile, so that neighbours are quick to find.
// Nothing moves far enough in a tick to matter before the next filing.
void World::fileMonsters() {
    std::fill(first_.begin(), first_.end(), -1);
    next_.assign(monsters_.size(), -1);
    for (size_t i = 0; i < monsters_.size(); ++i) {
        const int tx = tileOf(monsters_[i].x), ty = tileOf(monsters_[i].y);
        if (monsters_[i].dead || !inside(tx, ty)) continue;
        next_[i] = first_[index(tx, ty)];
        first_[index(tx, ty)] = int(i);
    }
}

template <class F>
bool World::nearbyMonsters(float x, float y, F f) {
    const int tx = tileOf(x), ty = tileOf(y);
    for (int r = ty - 1; r <= ty + 1; ++r)
        for (int c = tx - 1; c <= tx + 1; ++c) {
            if (!inside(c, r)) continue;
            for (int k = first_[index(c, r)]; k >= 0; k = next_[size_t(k)])
                if (!monsters_[size_t(k)].dead && f(k)) return true;
        }
    return false;
}

// ---------------------------------------------------------------- the tick

int World::update(float dt) {
    int ran = 0;
    spare_ += dt;
    for (; spare_ >= kTick; ++ran) {
        spare_ -= kTick;
        tick();
    }
    return ran;
}

void World::tick() {
    phaseTime_ += kTick;
    if (phase_ == Phase::Clear) {
        if (phaseTime_ >= kClearTime) startLevel(level_ + 1);
        return;
    }
    if (phase_ == Phase::GameOver) return;
    levelTime_ += kTick;
    lockedT_ = std::max(0.f, lockedT_ - kTick);

    fileMonsters();
    for (int i = 0; i < playerCount_; ++i)
        if (players_[i].state == PlayerState::Alive) updatePlayer(i);
    updateCamera();
    for (size_t i = 0; i < monsters_.size(); ++i)
        if (!monsters_[i].dead) updateMonster(int(i));
    fileMonsters();
    for (Generator& g : generators_)
        if (g.level > 0) updateGenerator(g);
    fileMonsters();
    for (size_t i = 0; i < shots_.size(); ++i)
        if (!shots_[i].dead) updateShot(i);

    monsters_.erase(std::remove_if(monsters_.begin(), monsters_.end(), [](const Monster& m) { return m.dead; }),
                    monsters_.end());
    shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [](const Shot& s) { return s.dead; }), shots_.end());

    int alive = 0, exited = 0;
    for (int i = 0; i < playerCount_; ++i) {
        alive += players_[i].state == PlayerState::Alive;
        exited += players_[i].state == PlayerState::Exited;
    }
    if (alive > 0) return;
    phaseTime_ = 0.f;
    if (exited > 0) {
        phase_ = Phase::Clear;
        emit(Ev::LevelClear, viewX_ + kViewW * 0.5f, viewY_ + kViewH * 0.5f, -1, level_);
    } else {
        phase_ = Phase::GameOver;
        emit(Ev::GameOver, viewX_ + kViewW * 0.5f, viewY_ + kViewH * 0.5f);
    }
}

// The view follows the middle of the players still in the level.
void World::updateCamera() {
    float x0 = kHugeDist, y0 = kHugeDist, x1 = -kHugeDist, y1 = -kHugeDist;
    for (int i = 0; i < playerCount_; ++i) {
        const Player& p = players_[i];
        if (p.state != PlayerState::Alive) continue;
        x0 = std::min(x0, p.x);
        x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y);
        y1 = std::max(y1, p.y);
    }
    if (x1 < x0) return;  // nobody left: stay
    const float maxX = std::max(0.f, float(cols_ * kTile - kViewW)), maxY = std::max(0.f, float(rows_ * kTile - kViewH));
    const float gx = std::clamp((x0 + x1) * 0.5f - kViewW * 0.5f, 0.f, maxX);
    const float gy = std::clamp((y0 + y1) * 0.5f - kViewH * 0.5f, 0.f, maxY);
    // Glide rather than jump when a player leaves the level or falls.
    const float step = levelTime_ > 0.f ? 400.f * kTick : kHugeDist;
    viewX_ += std::clamp(gx - viewX_, -step, step);
    viewY_ += std::clamp(gy - viewY_, -step, step);
}

// ---------------------------------------------------------------- players

void World::updatePlayer(int i) {
    Player& p = players_[i];
    const Input in = inputs_[i];
    const HeroDef& h = heroDef(p.hero);
    p.fireT = std::max(0.f, p.fireT - kTick);
    p.meleeT = std::max(0.f, p.meleeT - kTick);
    p.attackT = std::max(0.f, p.attackT - kTick);
    p.hurtT = std::max(0.f, p.hurtT - kTick);

    // Time itself wears heroes down.
    losing(i, kTick);
    if (p.state != PlayerState::Alive) return;

    if (in.dx || in.dy) p.dir = dirFrom(in.dx, in.dy);
    if (in.magic && !p.magicHeld && p.potions > 0) {
        --p.potions;
        p.attackT = 0.25f;
        castMagic(i, h.magic, p.x, p.y);
    }
    p.magicHeld = in.magic;

    if (in.fire) {
        // One shot in the air per hero: the closer the target, the faster the fire.
        if (p.fireT <= 0.f && !playerShooting(i)) {
            const Vec d = dirVec(p.dir);
            Shot s;
            s.id = nextId_++;
            s.owner = i;
            s.dir = p.dir;
            s.x = p.x + d.x * 5.f;
            s.y = p.y + d.y * 5.f;
            s.speed = h.shotSpeed;
            s.damage = float(h.shotDamage);
            shots_.push_back(s);
            p.fireT = kMinShotGap;
            p.attackT = 0.14f;
            emit(Ev::Shoot, s.x, s.y, i, int(p.hero));
        }
    } else if (in.dx || in.dy) {
        const Vec d = dirVec(p.dir);
        walkPlayer(i, d.x * h.speed * kTick, d.y * h.speed * kTick);
    }

    collect(i);
    if (tile(tileOf(p.x), tileOf(p.y)) == Tile::Exit) {
        p.state = PlayerState::Exited;
        emit(Ev::PlayerExit, p.x, p.y, i);
    }
}

void World::walkPlayer(int i, float dx, float dy) {
    Player& p = players_[i];
    const float x = p.x, y = p.y;
    const bool movedX = dx == 0.f || stepPlayer(i, dx, 0.f);
    const bool movedY = dy == 0.f || stepPlayer(i, 0.f, dy);
    // Walking straight into the edge of an opening slides round the corner.
    if (!movedX && dy == 0.f) {
        const int tx = tileOf(p.x + (dx > 0.f ? kPlayerR + 1.f : -kPlayerR - 1.f));
        const bool up = solid(tx, tileOf(p.y - kPlayerR + 0.01f)), down = solid(tx, tileOf(p.y + kPlayerR - 0.01f));
        if (up != down) stepPlayer(i, 0.f, up ? std::fabs(dx) : -std::fabs(dx));
    } else if (!movedY && dx == 0.f) {
        const int ty = tileOf(p.y + (dy > 0.f ? kPlayerR + 1.f : -kPlayerR - 1.f));
        const bool left = solid(tileOf(p.x - kPlayerR + 0.01f), ty), right = solid(tileOf(p.x + kPlayerR - 0.01f), ty);
        if (left != right) stepPlayer(i, left ? std::fabs(dy) : -std::fabs(dy), 0.f);
    }
    p.walk += std::hypot(p.x - x, p.y - y);
}

// Moves along one axis. Returns false when something is in the way, after
// opening it, fighting it or walking right up to it.
bool World::stepPlayer(int i, float dx, float dy) {
    Player& p = players_[i];
    const float nx = p.x + dx, ny = p.y + dy;
    const float e = 0.01f;

    // Players stay on the same screen.
    for (int k = 0; k < playerCount_; ++k) {
        const Player& o = players_[k];
        if (k == i || o.state != PlayerState::Alive) continue;
        if (std::fabs(nx - o.x) > float(kViewW - 2 * kTile) && std::fabs(nx - o.x) > std::fabs(p.x - o.x)) return false;
        if (std::fabs(ny - o.y) > float(kViewH - 2 * kTile) && std::fabs(ny - o.y) > std::fabs(p.y - o.y)) return false;
    }

    const int x0 = tileOf(nx - kPlayerR + e), x1 = tileOf(nx + kPlayerR - e);
    const int y0 = tileOf(ny - kPlayerR + e), y1 = tileOf(ny + kPlayerR - e);
    bool blocked = false;
    for (int ty = y0; ty <= y1; ++ty)
        for (int tx = x0; tx <= x1; ++tx) {
            if (!solid(tx, ty)) continue;
            blocked = true;
            if (tile(tx, ty) == Tile::Door) {
                if (keys_ > 0) {
                    --keys_;
                    openDoors(tx, ty);
                    emit(Ev::DoorOpen, centreOf(tx), centreOf(ty), i);
                } else if (lockedT_ <= 0.f) {
                    lockedT_ = 2.f;
                    emit(Ev::DoorLocked, centreOf(tx), centreOf(ty), i);
                }
            } else if (inside(tx, ty) && gens_[index(tx, ty)]) {
                strike(i, -1, &generators_[size_t(gens_[index(tx, ty)] - 1)]);
            }
        }
    if (blocked) {
        // Close the gap that is left.
        if (dx > 0.f) p.x = std::max(p.x, float(x1 * kTile) - kPlayerR);
        if (dx < 0.f) p.x = std::min(p.x, float((x0 + 1) * kTile) + kPlayerR);
        if (dy > 0.f) p.y = std::max(p.y, float(y1 * kTile) - kPlayerR);
        if (dy < 0.f) p.y = std::min(p.y, float((y0 + 1) * kTile) + kPlayerR);
        return false;
    }

    const float reach = kPlayerR + kMonsterR;
    int foe = -1;
    nearbyMonsters(p.x, p.y, [&](int k) {
        const Monster& m = monsters_[size_t(k)];
        if (m.kind == MonsterKind::Reaper) return false;  // nothing solid to it
        const float now = cheb(m.x - p.x, m.y - p.y), then = cheb(m.x - nx, m.y - ny);
        if (then >= reach || then >= now) return false;
        foe = k;
        return true;
    });
    if (foe >= 0) {
        strike(i, foe, nullptr);
        return false;
    }
    p.x = nx;
    p.y = ny;
    return true;
}

void World::strike(int i, int monster, Generator* gen) {
    Player& p = players_[i];
    if (p.meleeT > 0.f) return;
    const HeroDef& h = heroDef(p.hero);
    p.meleeT = h.meleePeriod;
    p.attackT = 0.14f;
    emit(Ev::Melee, p.x, p.y, i);
    if (monster >= 0) hurtMonster(monster, h.meleeDamage, i);
    if (gen) hurtGenerator(*gen, h.meleeDamage, i);
}

void World::collect(int i) {
    Player& p = players_[i];
    const int tx0 = tileOf(p.x - kPlayerR), tx1 = tileOf(p.x + kPlayerR);
    const int ty0 = tileOf(p.y - kPlayerR), ty1 = tileOf(p.y + kPlayerR);
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx) {
            const Item it = item(tx, ty);
            if (it == Item::None || cheb(centreOf(tx) - p.x, centreOf(ty) - p.y) > 15.f) continue;
            int score = 0;
            switch (it) {
                case Item::Food:
                    p.health += kFoodHealth;
                    if (p.health >= kLowHealth) p.warned = false;
                    break;
                case Item::Key:
                    ++keys_;
                    score = 50;
                    break;
                case Item::Potion:
                    if (p.potions >= kMaxPotions) continue;
                    ++p.potions;
                    score = 50;
                    break;
                case Item::Treasure: score = 100; break;
                case Item::None: break;
            }
            p.score += score;
            items_[index(tx, ty)] = Item::None;
            emit(Ev::Pickup, centreOf(tx), centreOf(ty), i, int(it), score);
        }
}

// Doors that touch open together.
void World::openDoors(int tx, int ty) {
    if (tile(tx, ty) != Tile::Door) return;
    tiles_[index(tx, ty)] = Tile::Floor;
    openDoors(tx + 1, ty);
    openDoors(tx - 1, ty);
    openDoors(tx, ty + 1);
    openDoors(tx, ty - 1);
}

void World::losing(int i, float health) {
    Player& p = players_[i];
    if (p.state != PlayerState::Alive) return;
    p.health -= health;
    if (p.health <= 0.f) {
        p.health = 0.f;
        p.state = PlayerState::Dead;
        emit(Ev::PlayerDie, p.x, p.y, i);
    } else if (p.health < kLowHealth && !p.warned) {
        p.warned = true;
        emit(Ev::LowHealth, p.x, p.y, i);
    }
}

void World::hurtPlayer(int i, float damage) {
    Player& p = players_[i];
    const float d = damage * heroDef(p.hero).armour;
    p.hurtT = 0.18f;
    emit(Ev::Hurt, p.x, p.y, i, int(std::ceil(d)));
    losing(i, d);
}

// Magic reaches everything on the screen, and is the only thing that stops a
// reaper.
void World::castMagic(int player, int power, float x, float y) {
    emit(Ev::Magic, x, y, player, power);
    for (size_t k = 0; k < monsters_.size(); ++k) {
        const Monster& m = monsters_[k];
        if (!m.dead && inView(m.x, m.y, 6.f)) hurtMonster(int(k), m.kind == MonsterKind::Reaper ? 99 : power, player);
    }
    for (Generator& g : generators_)
        if (g.level > 0 && power > 1 && inView(centreOf(g.tx), centreOf(g.ty), 6.f)) hurtGenerator(g, power - 1, player);
}

// ---------------------------------------------------------------- monsters

void World::hurtMonster(int i, int damage, int player) {
    Monster& m = monsters_[size_t(i)];
    if (m.dead) return;
    const int before = m.level;
    m.level -= damage;
    m.flash = 1.f;
    const int score = kMonsters[int(m.kind)].score * std::min(damage, before);
    if (player >= 0) players_[player].score += score;
    if (m.level <= 0) {
        m.level = 0;
        m.dead = true;
        emit(Ev::MonsterDie, m.x, m.y, player, int(m.kind), score);
    } else {
        emit(Ev::MonsterHit, m.x, m.y, player, int(m.kind));
    }
}

void World::hurtGenerator(Generator& g, int damage, int player) {
    g.level -= damage;
    g.flash = 1.f;
    const float x = centreOf(g.tx), y = centreOf(g.ty);
    const int score = g.level <= 0 ? 100 : 20;
    if (player >= 0) players_[player].score += score;
    if (g.level <= 0) {
        g.level = 0;
        gens_[index(g.tx, g.ty)] = 0;
        emit(Ev::GenBreak, x, y, player, int(g.kind), score);
    } else {
        emit(Ev::GenHit, x, y, player, int(g.kind));
    }
}

void World::updateGenerator(Generator& g) {
    g.flash = std::max(0.f, g.flash - kTick * 6.f);
    const float x = centreOf(g.tx), y = centreOf(g.ty);
    if (!inView(x, y, 60.f)) return;
    g.timer -= kTick;
    if (g.timer > 0.f) return;
    g.timer = (1.9f - 0.2f * float(g.level)) * rng_.uniform(0.7f, 1.3f) * hurry_;
    if (int(monsters_.size()) >= kMaxMonsters) return;
    // Try the tiles around it, starting anywhere.
    const int start = int(rng_.below(8));
    for (int k = 0; k < 8; ++k) {
        const int d = (start + k * 3) & 7;
        const Vec v = dirVec(d);
        const int tx = g.tx + int(std::lround(v.x)), ty = g.ty + int(std::lround(v.y));
        if (solid(tx, ty) || tile(tx, ty) == Tile::Exit) continue;
        const float cx = centreOf(tx), cy = centreOf(ty);
        bool taken = nearbyMonsters(cx, cy, [&](int m) {
            return cheb(monsters_[size_t(m)].x - cx, monsters_[size_t(m)].y - cy) < 2.f * kMonsterR;
        });
        for (int p = 0; p < playerCount_; ++p)
            taken = taken || (players_[p].state == PlayerState::Alive &&
                              cheb(players_[p].x - cx, players_[p].y - cy) < kPlayerR + kMonsterR);
        if (taken) continue;
        addMonster(g.kind, g.level, cx, cy);
        monsters_.back().dir = d;
        monsters_.back().pauseT = 0.25f;
        emit(Ev::Spawn, cx, cy, -1, int(g.kind));
        return;
    }
}

bool World::stepMonster(Monster& m, float dx, float dy) {
    const float nx = m.x + dx, ny = m.y + dy, e = 0.01f;
    for (int ty = tileOf(ny - kMonsterR + e); ty <= tileOf(ny + kMonsterR - e); ++ty)
        for (int tx = tileOf(nx - kMonsterR + e); tx <= tileOf(nx + kMonsterR - e); ++tx)
            if (solid(tx, ty) || tile(tx, ty) == Tile::Exit) return false;
    // A step may lead out of an overlap, but not further into one.
    const bool blocked = nearbyMonsters(m.x, m.y, [&](int k) {
        const Monster& o = monsters_[size_t(k)];
        if (&o == &m) return false;
        const float then = cheb(o.x - nx, o.y - ny);
        return then < 2.f * kMonsterR && then < cheb(o.x - m.x, o.y - m.y);
    });
    if (blocked) return false;
    if (m.kind != MonsterKind::Reaper)
        for (int i = 0; i < playerCount_; ++i) {
            const Player& p = players_[i];
            if (p.state != PlayerState::Alive) continue;
            const float then = cheb(p.x - nx, p.y - ny);
            if (then < kPlayerR + kMonsterR && then < cheb(p.x - m.x, p.y - m.y)) return false;
        }
    m.x = nx;
    m.y = ny;
    return true;
}

void World::updateMonster(int i) {
    Monster& m = monsters_[size_t(i)];
    m.flash = std::max(0.f, m.flash - kTick * 6.f);
    m.attackT = std::max(0.f, m.attackT - kTick);
    if (!inView(m.x, m.y, kActiveMargin)) return;
    if (m.pauseT > 0.f) {
        m.pauseT -= kTick;
        return;
    }
    const int target = nearestPlayer(m.x, m.y);
    if (target < 0) return;
    const Player& p = players_[target];
    const MonsterDef& def = kMonsters[int(m.kind)];
    const float dx = p.x - m.x, dy = p.y - m.y, dist = std::hypot(dx, dy);
    const bool touching = cheb(dx, dy) < kPlayerR + kMonsterR + 1.5f;

    if (m.kind == MonsterKind::Reaper) {
        if (cheb(dx, dy) < 14.f) {
            const float take = kDrainRate * kTick;
            if (int((m.drained + take) / 5.f) != int(m.drained / 5.f)) emit(Ev::Drain, p.x, p.y, target);
            m.drained += take;
            players_[target].hurtT = 0.1f;
            losing(target, take);
            if (m.drained >= kReaperDrain) {
                m.dead = true;
                emit(Ev::ReaperDone, m.x, m.y, target);
                return;
            }
        }
        if (dist < 3.f) return;
    } else if (touching) {
        m.dir = dirToward(dx, dy);
        if (m.kind == MonsterKind::Ghost) {
            m.dead = true;
            emit(Ev::GhostPop, m.x, m.y, target);
            hurtPlayer(target, def.damage * float(m.level));
        } else if (m.attackT <= 0.f) {
            m.attackT = def.period;
            hurtPlayer(target, def.damage * float(m.level));
        }
        return;
    }

    if (m.kind == MonsterKind::Demon) {
        m.shootT -= kTick;
        if (m.shootT <= 0.f && inView(m.x, m.y, -4.f)) {
            const int d = dirToward(dx, dy);
            const Vec v = dirVec(d);
            const float off = std::fabs(dx * v.y - dy * v.x);  // how far the shot would miss by
            if (off < 11.f && clearLine(m.x, m.y, p.x, p.y)) {
                Shot s;
                s.id = nextId_++;
                s.dir = d;
                s.x = m.x + v.x * 8.f;
                s.y = m.y + v.y * 8.f;
                s.speed = kFireballSpeed;
                s.damage = kFireballDamage * float(m.level);
                shots_.push_back(s);
                m.dir = d;
                m.pauseT = 0.3f;
                m.shootT = rng_.uniform(1.4f, 2.6f);
                emit(Ev::EnemyShoot, s.x, s.y);
                return;
            }
            m.shootT = 0.1f;
        }
    }

    // Straight at the player, sliding along walls. When that leads nowhere,
    // wander sideways for a moment.
    float vx = dx / dist, vy = dy / dist;
    if (m.sideT > 0.f) {
        m.sideT -= kTick;
        vx = m.sideX;
        vy = m.sideY;
    }
    const float step = def.speed * kTick;
    const float x = m.x, y = m.y;
    if (vx != 0.f) stepMonster(m, vx * step, 0.f);
    if (vy != 0.f) stepMonster(m, 0.f, vy * step);
    const float moved = std::hypot(m.x - x, m.y - y);
    m.walk += moved;
    m.dir = dirToward(vx, vy);
    if (moved < step * 0.35f) {
        m.stuckT += kTick;
        if (m.sideT > 0.f) m.sideT = 0.f;
        if (m.stuckT > 0.25f) {
            m.stuckT = rng_.uniform(-0.3f, 0.1f);
            m.sideT = rng_.uniform(0.3f, 1.1f);
            const float s = rng_.below(2) ? 1.f : -1.f;
            const bool across = std::fabs(dx) > std::fabs(dy);  // blocked along x: go along y
            m.sideX = across ? 0.f : s;
            m.sideY = across ? s : 0.f;
        }
    } else {
        m.stuckT = std::max(0.f, m.stuckT - kTick);
    }
}

// ---------------------------------------------------------------- shots

void World::updateShot(size_t i) {
    Shot& s = shots_[i];
    s.t += kTick;
    const Vec v = dirVec(s.dir);
    const float dist = s.speed * kTick;
    const int steps = std::max(1, int(std::ceil(dist / 3.f)));
    for (int k = 0; k < steps; ++k) {
        s.x += v.x * dist / float(steps);
        s.y += v.y * dist / float(steps);
        if (shotHits(s)) {
            s.dead = true;
            return;
        }
    }
    if (!inView(s.x, s.y, 12.f)) s.dead = true;
}

bool World::shotHits(Shot& s) {
    const int tx = tileOf(s.x), ty = tileOf(s.y);
    if (s.owner < 0) {
        if (solid(tx, ty)) return true;
        for (int i = 0; i < playerCount_; ++i) {
            const Player& p = players_[i];
            if (p.state != PlayerState::Alive || cheb(p.x - s.x, p.y - s.y) > kPlayerR + kShotR) continue;
            hurtPlayer(i, s.damage);
            return true;
        }
        return false;
    }

    int hit = -1;
    nearbyMonsters(s.x, s.y, [&](int k) {
        const Monster& m = monsters_[size_t(k)];
        if (cheb(m.x - s.x, m.y - s.y) > kMonsterR + kShotR) return false;
        hit = k;
        return true;
    });
    if (hit >= 0) {
        if (monsters_[size_t(hit)].kind == MonsterKind::Reaper) emit(Ev::ShotReaper, s.x, s.y, s.owner);
        else hurtMonster(hit, int(s.damage), s.owner);
        return true;
    }
    if (solid(tx, ty)) {
        if (inside(tx, ty) && gens_[index(tx, ty)])
            hurtGenerator(generators_[size_t(gens_[index(tx, ty)] - 1)], int(s.damage), s.owner);
        else emit(Ev::ShotWall, s.x, s.y, s.owner);
        return true;
    }
    const Item it = item(tx, ty);
    if ((it == Item::Food || it == Item::Potion) && cheb(centreOf(tx) - s.x, centreOf(ty) - s.y) < 8.f) {
        items_[index(tx, ty)] = Item::None;
        if (it == Item::Food) {
            emit(Ev::FoodShot, centreOf(tx), centreOf(ty), s.owner);
        } else {
            // Spilt magic is weaker than magic thrown by hand.
            emit(Ev::PotionShot, centreOf(tx), centreOf(ty), s.owner);
            castMagic(s.owner, std::max(1, heroDef(players_[s.owner].hero).magic - 1), centreOf(tx), centreOf(ty));
        }
        return true;
    }
    return false;
}

}  // namespace glove
