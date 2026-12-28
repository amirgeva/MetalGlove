// Headless checks of the levels, the heroes, the monsters and the game flow.
//
// Usage: glove_tests [--balance]   (--balance prints how the autopilot fares)

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/autopilot.h"
#include "core/levels.h"
#include "core/world.h"

using namespace glove;

namespace {

int g_failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            ++g_failures;                                                  \
            std::printf("  FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::printf(__VA_ARGS__);                                      \
            std::printf("\n");                                             \
        }                                                                  \
    } while (0)

float mid(int t) { return (float(t) + 0.5f) * float(kTile); }

int ticksFor(float seconds) { return int(std::lround(seconds / kTick)); }

// Runs the world, collecting what happened.
std::vector<Event> run(World& w, float seconds) {
    std::vector<Event> all;
    for (int i = 0; i < ticksFor(seconds); ++i) {
        w.tick();
        for (const Event& e : w.takeEvents()) all.push_back(e);
    }
    return all;
}

int count(const std::vector<Event>& ev, Ev type) {
    int n = 0;
    for (const Event& e : ev) n += e.type == type;
    return n;
}

Input hold(int dx, int dy, bool fire = false, bool magic = false) {
    Input in;
    in.dx = dx;
    in.dy = dy;
    in.fire = fire;
    in.magic = magic;
    return in;
}

// A small room to try things in. The view covers all of it.
const LevelDef kRoom = {"ROOM", 1, R"(
######################
#....................#
#....................#
#....................#
#....................#
#....................#
#....................#
#.1..................#
#....................#
#.2..................#
#....................#
#....................#
#....................#
#...................X#
######################
)"};

World room(const LevelDef& def, std::vector<Hero> heroes = {Hero::Warrior}) {
    World w(1);
    w.newGame(heroes, 0);
    w.loadLevel(def);
    w.takeEvents();
    return w;
}

// ---------------------------------------------------------------- levels

// Everything that can be reached from the start with some door groups open.
struct Reach {
    std::set<int> tiles;
    std::set<int> doors;  // closed groups that touch the reached part
    int keys = 0;
    bool exit = false;
};

void testLevels() {
    std::printf("levels\n");
    CHECK(levelCount() >= 8, "only %d levels", levelCount());
    for (int l = 0; l < levelCount(); ++l) {
        const LevelDef& def = levelDef(l);
        const std::vector<std::string> rows = levelRows(def);
        const int h = int(rows.size()), w = h ? int(rows[0].size()) : 0;
        CHECK(w * kTile >= kViewW && h * kTile >= kViewH, "%s is smaller than the view", def.name);
        CHECK(def.strength >= 1 && def.strength <= 3, "%s: strength %d", def.name, def.strength);
        int ones = 0, twos = 0, exits = 0, keys = 0;
        for (int y = 0; y < h; ++y) {
            CHECK(int(rows[size_t(y)].size()) == w, "%s: row %d is %d wide", def.name, y, int(rows[size_t(y)].size()));
            for (int x = 0; x < w; ++x) {
                const char c = rows[size_t(y)][size_t(x)];
                CHECK(std::strchr("#.DXkfptgrdRGUM12", c), "%s: unknown '%c' at %d,%d", def.name, c, x, y);
                if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
                    CHECK(c == '#', "%s: gap in the outer wall at %d,%d", def.name, x, y);
                ones += c == '1';
                twos += c == '2';
                exits += c == 'X';
                keys += c == 'k';
            }
        }
        CHECK(ones == 1 && twos == 1 && exits > 0, "%s: starts or exit missing", def.name);

        // Number the door groups.
        std::vector<int> group(size_t(w * h), 0);
        int groups = 0;
        std::function<void(int, int)> paint = [&](int x, int y) {
            if (rows[size_t(y)][size_t(x)] != 'D' || group[size_t(y * w + x)]) return;
            group[size_t(y * w + x)] = groups;
            paint(x + 1, y);
            paint(x - 1, y);
            paint(x, y + 1);
            paint(x, y - 1);
        };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (rows[size_t(y)][size_t(x)] == 'D' && !group[size_t(y * w + x)]) {
                    ++groups;
                    paint(x, y);
                }

        auto explore = [&](unsigned opened) {
            Reach r;
            std::vector<int> todo;
            for (int t = 0; t < w * h; ++t)
                if (rows[size_t(t / w)][size_t(t % w)] == '1') todo.push_back(t);
            while (!todo.empty()) {
                const int t = todo.back();
                todo.pop_back();
                if (!r.tiles.insert(t).second) continue;
                const char c = rows[size_t(t / w)][size_t(t % w)];
                r.keys += c == 'k';
                if (c == 'X') {
                    r.exit = true;
                    continue;
                }
                for (int u : {t - 1, t + 1, t - w, t + w}) {
                    const char d = rows[size_t(u / w)][size_t(u % w)];
                    if (d == '#') continue;
                    if (d == 'D' && !(opened >> group[size_t(u)] & 1u)) r.doors.insert(group[size_t(u)]);
                    else todo.push_back(u);
                }
            }
            return r;
        };
        // Whatever order the doors are opened in, the exit stays within reach.
        std::set<unsigned> seen;
        std::function<void(unsigned, int)> tryDoors = [&](unsigned opened, int used) {
            if (!seen.insert(opened).second) return;
            const Reach r = explore(opened);
            if (r.keys - used <= 0) CHECK(r.exit, "%s: no way out after opening doors %x", def.name, opened);
            else
                for (int g : r.doors) tryDoors(opened | 1u << g, used + 1);
        };
        tryDoors(0, 0);
        // With every door open, nothing is walled off.
        const Reach all = explore(~0u);
        CHECK(all.exit, "%s: exit walled off", def.name);
        CHECK(all.keys == keys, "%s: a key is walled off", def.name);
        for (int t = 0; t < w * h; ++t) {
            const char c = rows[size_t(t / w)][size_t(t % w)];
            if (std::strchr("kfptgrdRGUM2", c)) CHECK(all.tiles.count(t), "%s: '%c' at %d,%d is walled off", def.name, c, t % w, t / w);
        }
    }
    CHECK(&levelDef(levelCount()) == &levelDef(0), "levels do not repeat");
}

// ---------------------------------------------------------------- heroes

void testWalking() {
    std::printf("walking\n");
    for (int h = 0; h < kHeroCount; ++h) {
        World w = room(kRoom, {Hero(h)});
        const float x = w.player(0).x;
        w.setInput(0, hold(1, 0));
        run(w, 1.f);
        CHECK(std::fabs(w.player(0).x - x - heroDef(Hero(h)).speed) < 2.f, "%s walked %.1f px", heroDef(Hero(h)).name,
              w.player(0).x - x);
    }
    // Eight ways into the walls, never through them.
    for (int d = 0; d < 8; ++d) {
        World w = room(kRoom);
        const Vec v = dirVec(d);
        w.setInput(0, hold(int(std::lround(v.x)), int(std::lround(v.y))));
        run(w, 8.f);
        const Player& p = w.player(0);
        CHECK(p.x >= kTile + kPlayerR - 0.1f && p.x <= 21 * kTile - kPlayerR + 0.1f && p.y >= kTile + kPlayerR - 0.1f &&
                  p.y <= 14 * kTile - kPlayerR + 0.1f,
              "direction %d ended at %.1f,%.1f", d, p.x, p.y);
    }
    // Standing off-centre before a one-tile opening, a hero slides into it.
    World w = room({"GAP", 1, R"(
######################
#........#...........#
#........#...........#
#........#...........#
#........#...........#
#........#...........#
#........#...........#
#.1..................#
#.2......#...........#
#........#...........#
#........#...........#
#........#...........#
#........#...........#
#........#..........X#
######################
)"});
    w.setPosition(0, mid(6), mid(7) - 11.f);
    w.setInput(0, hold(1, 0));
    run(w, 3.f);
    CHECK(w.player(0).x > mid(11), "stuck at the corner, x %.1f", w.player(0).x);
}

void testShooting() {
    std::printf("shooting\n");
    // Holding fire turns but does not walk, and keeps one shot in the air.
    World w = room(kRoom);
    const float x = w.player(0).x;
    w.setInput(0, hold(1, 0, true));
    int most = 0, shots = 0;
    for (int i = 0; i < ticksFor(4.f); ++i) {
        w.tick();
        most = std::max(most, int(w.shots().size()));
        shots += count(w.takeEvents(), Ev::Shoot);
    }
    CHECK(w.player(0).x == x, "walked while shooting");
    CHECK(most == 1 && shots >= 2, "%d shots, %d at once", shots, most);

    // A ghost of each level takes that many archer shots.
    for (int level = 1; level <= 3; ++level) {
        World a = room(kRoom, {Hero::Archer});
        a.addMonster(MonsterKind::Ghost, level, mid(12), mid(7));
        a.setInput(0, hold(1, 0, true));
        const std::vector<Event> ev = run(a, 1.5f);
        CHECK(count(ev, Ev::MonsterDie) == 1 && count(ev, Ev::MonsterHit) == level - 1, "level %d: %d hits, %d dead", level,
              count(ev, Ev::MonsterHit), count(ev, Ev::MonsterDie));
        CHECK(a.player(0).score == 10 * level, "score %d", a.player(0).score);
    }

    // Shots wreck food. Potions go off.
    const LevelDef larder = {"LARDER", 1, R"(
######################
#....................#
#....................#
#....................#
#....................#
#....................#
#....................#
#.1...f..............#
#....................#
#.2...p.....g........#
#....................#
#....................#
#....................#
#...................X#
######################
)"};
    World f = room(larder, {Hero::Warrior, Hero::Wizard});
    f.setInput(0, hold(1, 0, true));
    f.setInput(1, hold(1, 0, true));
    const std::vector<Event> ev = run(f, 0.6f);
    CHECK(count(ev, Ev::FoodShot) == 1 && f.item(6, 7) == Item::None, "food survived");
    CHECK(count(ev, Ev::PotionShot) == 1 && count(ev, Ev::Magic) == 1 && f.monsters().empty(), "potion did nothing");
}

void testItems() {
    std::printf("items\n");
    World w = room({"ITEMS", 1, R"(
######################
#..........#.........#
#..........#.........#
#..........#.........#
#..........#.........#
#..........#.........#
#..........#.........#
#.1..k.f.p.D.t......X#
#..........D.........#
#.2........#.........#
#..........#.........#
#..........#.........#
#..........#.........#
#..........#.........#
######################
)"});
    // Locked without the key.
    w.setPosition(0, mid(9), mid(8));
    w.setInput(0, hold(1, 0));
    std::vector<Event> ev = run(w, 1.f);
    CHECK(count(ev, Ev::DoorLocked) == 1 && w.tile(11, 7) == Tile::Door, "door gave way");
    // Along the row: everything is picked up, and one key opens both doors.
    w.setPosition(0, mid(2), mid(7));
    ev = run(w, 6.f);
    CHECK(count(ev, Ev::Pickup) == 4, "%d things picked up", count(ev, Ev::Pickup));
    CHECK(count(ev, Ev::DoorOpen) == 1 && w.tile(11, 7) == Tile::Floor && w.tile(11, 8) == Tile::Floor, "doors still shut");
    CHECK(w.keys() == 0 && w.player(0).potions == 1, "%d keys, %d potions", w.keys(), w.player(0).potions);
    CHECK(w.player(0).score == 200, "score %d", w.player(0).score);
    CHECK(w.player(0).health > kStartHealth + kFoodHealth - 10.f, "health %.0f", w.player(0).health);
    CHECK(count(ev, Ev::PlayerExit) == 1 && w.phase() == Phase::Clear, "did not leave");
}

// ---------------------------------------------------------------- monsters

void testMonsters() {
    std::printf("monsters\n");
    {  // Health runs down by one a second.
        World w = room(kRoom);
        run(w, 10.f);
        CHECK(std::fabs(w.player(0).health - (kStartHealth - 10.f)) < 0.1f, "health %.2f", w.player(0).health);
    }
    {  // A ghost spends itself; the armour takes its share.
        World w = room(kRoom, {Hero::Guardian});
        w.addMonster(MonsterKind::Ghost, 3, mid(6), mid(7));
        const std::vector<Event> ev = run(w, 3.f);
        CHECK(count(ev, Ev::GhostPop) == 1 && w.monsters().empty(), "ghost still there");
        CHECK(std::fabs(w.player(0).health - (kStartHealth - 3.f - 36.f * heroDef(Hero::Guardian).armour)) < 0.2f,
              "health %.2f", w.player(0).health);
    }
    {  // A grunt keeps hitting, and walking into it fights back.
        World w = room(kRoom);
        w.addMonster(MonsterKind::Grunt, 3, mid(5), mid(7));
        std::vector<Event> ev = run(w, 4.f);
        CHECK(count(ev, Ev::Hurt) >= 3 && w.monsters().size() == 1, "%d blows", count(ev, Ev::Hurt));
        w.setInput(0, hold(1, 0));
        ev = run(w, 1.f);
        CHECK(count(ev, Ev::MonsterDie) == 1, "grunt survived the warrior");
    }
    {  // A demon shoots along the row.
        World w = room(kRoom);
        w.addMonster(MonsterKind::Demon, 1, mid(14), mid(7));
        const std::vector<Event> ev = run(w, 4.f);
        CHECK(count(ev, Ev::EnemyShoot) >= 1 && count(ev, Ev::Hurt) >= 1, "%d fireballs, %d hits",
              count(ev, Ev::EnemyShoot), count(ev, Ev::Hurt));
    }
    {  // A reaper shrugs off shots, takes its fill and leaves.
        World w = room(kRoom);
        w.addMonster(MonsterKind::Reaper, 1, mid(7), mid(7));
        w.setInput(0, hold(1, 0, true));
        const std::vector<Event> ev = run(w, 10.f);
        CHECK(count(ev, Ev::ShotReaper) >= 1 && count(ev, Ev::MonsterDie) == 0, "shots hurt the reaper");
        CHECK(count(ev, Ev::ReaperDone) == 1 && w.monsters().empty(), "reaper still there");
        CHECK(std::fabs(w.player(0).health - (kStartHealth - 10.f - kReaperDrain)) < 2.f, "health %.1f", w.player(0).health);
    }
    {  // Magic stops one.
        World w = room(kRoom);
        w.addMonster(MonsterKind::Reaper, 1, mid(12), mid(7));
        w.addMonster(MonsterKind::Grunt, 3, mid(14), mid(3));
        w.setPotions(0, 2);
        w.setInput(0, hold(0, 0, false, true));
        const std::vector<Event> ev = run(w, 0.5f);
        CHECK(count(ev, Ev::Magic) == 1 && w.player(0).potions == 1, "holding magic used %d", count(ev, Ev::Magic));
        CHECK(w.monsters().size() == 1 && w.monsters()[0].level == 2, "warrior magic is off");
        CHECK(w.player(0).score == 1010, "score %d", w.player(0).score);
    }
}

void testGenerators() {
    std::printf("generators\n");
    const LevelDef nest = {"NEST", 3, R"(
######################
#...........#........#
#...........#........#
#...........#........#
#...........#........#
#...........#........#
#...........#........#
#.1.........#..U.....#
#...........#........#
#.2.........#........#
#...........#........#
#...........#........#
#...........#........#
#...........#.......X#
######################
)"};
    World w = room(nest);
    std::vector<Event> ev = run(w, 40.f);
    CHECK(count(ev, Ev::Spawn) >= 15, "only %d spawned", count(ev, Ev::Spawn));
    for (const Monster& m : w.monsters()) {
        CHECK(!w.solid(int(m.x) / kTile, int(m.y) / kTile), "monster in a wall at %.1f,%.1f", m.x, m.y);
        CHECK(m.x > 13 * kTile, "monster came through the wall");
    }
    // Three hits from a guardian, each one tier down.
    World g = room({"NEST", 3, R"(
######################
#....................#
#....................#
#....................#
#....................#
#....................#
#....................#
#.1..G...............#
#....................#
#.2..................#
#....................#
#....................#
#....................#
#...................X#
######################
)"},
                   {Hero::Guardian});
    g.setInput(0, hold(1, 0, true));
    ev = run(g, 0.9f);
    CHECK(count(ev, Ev::GenHit) + count(ev, Ev::GenBreak) + count(ev, Ev::MonsterHit) + count(ev, Ev::MonsterDie) >= 3,
          "guardian too slow");
    ev = run(g, 8.f);
    CHECK(!g.generatorAt(5, 7) && !g.solid(5, 7), "generator still there");
}

// ---------------------------------------------------------------- flow

void testPlayers() {
    std::printf("players\n");
    {  // Two players stay on one screen.
        World w(1);
        w.newGame({Hero::Archer, Hero::Warrior}, 1);
        w.setInput(0, hold(0, 1));
        w.setInput(1, hold(0, -1));
        for (int i = 0; i < ticksFor(12.f); ++i) {
            w.clearMonsters();
            w.tick();
            for (int k = 0; k < 2; ++k)
                CHECK(w.inView(w.player(k).x, w.player(k).y, 0.f), "player %d off the screen", k + 1);
            if (g_failures) break;
        }
    }
    {  // The level goes on until both are out. The fallen come back on the next one.
        World w = room(kRoom, {Hero::Archer, Hero::Warrior});
        w.setHealth(1, 0.5f);
        std::vector<Event> ev = run(w, 1.f);
        CHECK(count(ev, Ev::PlayerDie) == 1 && w.player(1).state == PlayerState::Dead && w.phase() == Phase::Play,
              "player 2 did not fall");
        w.setPosition(0, mid(20), mid(13));
        ev = run(w, 3.f);
        CHECK(count(ev, Ev::LevelClear) == 1 && count(ev, Ev::LevelStart) == 1 && w.level() == 1, "level %d", w.level());
        CHECK(w.player(1).state == PlayerState::Alive && w.player(1).health > kReviveHealth - 3.f, "player 2 stayed down");
    }
    {  // Alone, it is over.
        World w = room(kRoom);
        w.setHealth(0, 150.f);
        std::vector<Event> ev = run(w, 1.f);
        w.setHealth(0, 0.5f);
        ev = run(w, 1.f);
        CHECK(count(ev, Ev::GameOver) == 1 && w.phase() == Phase::GameOver, "still going");
    }
}

struct Result {
    bool cleared = false;
    float time = 0.f, health = 0.f;
    int score = 0;
};

Result playLevel(int level, std::vector<Hero> heroes, uint64_t seed, float limit) {
    World w(seed);
    w.newGame(heroes, level);
    std::vector<Autopilot> pilots;
    for (size_t i = 0; i < heroes.size(); ++i) pilots.emplace_back(seed * 7 + i);
    Result r;
    while (w.phase() == Phase::Play && w.levelTime() < limit) {
        for (size_t i = 0; i < heroes.size(); ++i) w.setInput(int(i), pilots[i].drive(w, int(i)));
        w.tick();
        w.takeEvents();
    }
    r.cleared = w.phase() == Phase::Clear;
    r.time = w.levelTime();
    r.health = w.player(0).health;
    r.score = w.player(0).score;
    return r;
}

void testAutopilotClearsLevels() {
    std::printf("every hero can finish every level\n");
    for (int l = 0; l < levelCount(); ++l)
        for (int h = 0; h < kHeroCount; ++h) {
            bool cleared = false;
            for (uint64_t seed = 1; seed <= 6 && !cleared; ++seed) cleared = playLevel(l, {Hero(h)}, seed, 400.f).cleared;
            CHECK(cleared, "%s never got out of %s", heroDef(Hero(h)).name, levelDef(l).name);
        }
    for (int l = 0; l < levelCount(); ++l) {
        bool cleared = false;
        for (uint64_t seed = 1; seed <= 4 && !cleared; ++seed)
            cleared = playLevel(l, {Hero::Warrior, Hero::Archer}, seed, 400.f).cleared;
        CHECK(cleared, "two players never got out of %s", levelDef(l).name);
    }
}

void testDeterminism() {
    std::printf("determinism\n");
    const Result a = playLevel(1, {Hero::Wizard}, 42, 60.f), b = playLevel(1, {Hero::Wizard}, 42, 60.f);
    CHECK(a.score == b.score && a.health == b.health && a.time == b.time, "same seed, different game");
}

// How the autopilot fares: one thread per hero, as the games do not depend on
// each other.
void balance() {
    constexpr int kRuns = 10, kGames = 8, kLastLevel = 24;
    std::string levels[kHeroCount][64], games[kHeroCount];
    std::vector<std::thread> threads;
    for (int h = 0; h < kHeroCount; ++h)
        threads.emplace_back([&, h] {
            for (int l = 0; l < levelCount(); ++l) {
                int won = 0;
                float time = 0.f, health = 0.f;
                for (int s = 0; s < kRuns; ++s) {
                    const Result r = playLevel(l, {Hero(h)}, uint64_t(s) + 1, 400.f);
                    if (!r.cleared) continue;
                    ++won;
                    time += r.time;
                    health += r.health - kStartHealth;
                }
                const float n = float(std::max(1, won));
                char buf[64];
                std::snprintf(buf, sizeof buf, "%2d/%d %4.0fs health %+4.0f  ", won, kRuns, time / n, health / n);
                levels[h][l] = buf;
            }
            for (uint64_t seed = 1; seed <= kGames; ++seed) {  // whole games from the first level
                World w(seed);
                w.newGame({Hero(h)}, 0);
                Autopilot pilot(seed);
                while (w.phase() != Phase::GameOver && w.level() < kLastLevel) {
                    w.setInput(0, pilot.drive(w, 0));
                    w.tick();
                    w.takeEvents();
                }
                games[h] += " " + std::to_string(w.level() + 1);
            }
        });
    for (std::thread& t : threads) t.join();
    std::printf("%-12s", "");
    for (int h = 0; h < kHeroCount; ++h) std::printf("%-26s", heroDef(Hero(h)).name);
    std::printf("\n");
    for (int l = 0; l < levelCount(); ++l) {
        std::printf("%-12s", levelDef(l).name);
        for (int h = 0; h < kHeroCount; ++h) std::printf("%s", levels[h][l].c_str());
        std::printf("\n");
    }
    for (int h = 0; h < kHeroCount; ++h)
        std::printf("%-10s falls on level (stops at %d):%s\n", heroDef(Hero(h)).name, kLastLevel + 1, games[h].c_str());
}

}  // namespace

int main(int argc, char** argv) {
    const auto start = std::chrono::steady_clock::now();
    if (argc > 1 && !std::strcmp(argv[1], "--balance")) {
        balance();
        return 0;
    }
    testLevels();
    testWalking();
    testShooting();
    testItems();
    testMonsters();
    testGenerators();
    testPlayers();
    testAutopilotClearsLevels();
    testDeterminism();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (g_failures) {
        std::printf("%d check(s) failed (%.1f s)\n", g_failures, secs);
        return 1;
    }
    std::printf("all tests passed (%.1f s)\n", secs);
    return 0;
}
