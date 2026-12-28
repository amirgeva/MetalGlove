#pragma once

#include <cstdint>
#include <vector>

#include "core/heroes.h"
#include "core/levels.h"
#include "core/rng.h"

// The rules of the game: no SDL, fixed ticks and its own random numbers, so
// the same seed and inputs always play out the same way.
namespace glove {

constexpr float kTick = 1.f / 120.f;
constexpr int kTile = 24;                      // pixels
constexpr int kViewW = 512, kViewH = 360;      // the part of the level on the screen
constexpr int kMaxPlayers = 2;
constexpr int kMaxMonsters = 120;

constexpr float kPlayerR = 8.f;                // half the side of the square that collides
constexpr float kMonsterR = 9.f;
constexpr float kStartHealth = 700.f;
constexpr float kReviveHealth = 300.f;         // a fallen player comes back with this on the next level
constexpr float kLowHealth = 200.f;
constexpr float kFoodHealth = 100.f;
constexpr float kReaperDrain = 200.f;          // a reaper has had enough after this much
constexpr int kMaxPotions = 8;

// Directions run clockwise from east, 0..7.
struct Vec {
    float x, y;
};
Vec dirVec(int dir);                // unit length
int dirFrom(int dx, int dy);        // from signs; (0, 0) gives 0
int dirToward(float dx, float dy);  // the nearest of the eight

enum class Tile : uint8_t { Floor, Wall, Door, Exit };
enum class Item : uint8_t { None, Food, Key, Potion, Treasure };
enum class MonsterKind : uint8_t { Ghost, Grunt, Demon, Reaper, Count };
constexpr int kMonsterKinds = int(MonsterKind::Count);

// What a player holds down during a tick.
struct Input {
    int dx = 0, dy = 0;  // -1, 0 or 1
    bool fire = false;   // stand and shoot; dx, dy only turn
    bool magic = false;  // acts when it goes down
};

struct Monster {
    int id = 0;
    MonsterKind kind = MonsterKind::Ghost;
    int level = 1;  // also the hits left: a level 3 monster turns into a level 2 one
    float x = 0.f, y = 0.f;
    int dir = 2;
    float walk = 0.f;     // distance walked, for the animation
    float attackT = 0.f;  // until the next blow
    float shootT = 0.f;   // until the next fireball
    float pauseT = 0.f;   // standing still
    float stuckT = 0.f;
    float sideT = 0.f, sideX = 0.f, sideY = 0.f;  // sidestepping an obstacle
    float flash = 0.f;
    float drained = 0.f;  // reapers: health taken so far
    bool dead = false;
};

struct Generator {
    int tx = 0, ty = 0;
    MonsterKind kind = MonsterKind::Ghost;
    int level = 1;  // hits left, and the level of the monsters it makes
    float timer = 0.f;
    float flash = 0.f;
};

struct Shot {
    int id = 0;
    int owner = -1;  // player index, or -1 for a fireball
    int dir = 0;
    float x = 0.f, y = 0.f, speed = 0.f;
    float damage = 0.f;
    float t = 0.f;
    bool dead = false;
};

enum class PlayerState { Absent, Alive, Exited, Dead };

struct Player {
    PlayerState state = PlayerState::Absent;
    Hero hero = Hero::Warrior;
    float x = 0.f, y = 0.f;
    int dir = 0;
    float walk = 0.f;
    float health = 0.f;
    int score = 0;
    int potions = 0;
    float fireT = 0.f;    // until the next shot may start
    float meleeT = 0.f;   // until the next blow
    float attackT = 0.f;  // shows the throwing or hitting pose
    float hurtT = 0.f;    // shows the hit
    bool magicHeld = false;
    bool warned = false;  // low health announced
};

enum class Phase { Play, Clear, GameOver };

enum class Ev {
    Shoot,        // a player
    ShotWall,     // a player's shot ended on a wall or door
    MonsterHit,   // b = kind
    MonsterDie,   // b = kind, c = score
    GhostPop,     // a ghost spent itself on player a
    ShotReaper,   // shots do nothing to it
    GenHit,       // b = kind
    GenBreak,     // b = kind, c = score
    Spawn,        // b = kind
    EnemyShoot,
    Hurt,         // b = damage
    Drain,        // a reaper is feeding (several times a second)
    ReaperDone,
    Melee,
    Pickup,       // b = Item, c = score
    DoorOpen,
    DoorLocked,
    FoodShot,
    PotionShot,
    Magic,        // b = power
    LowHealth,
    PlayerDie,
    PlayerExit,
    LevelStart,   // b = level
    LevelClear,
    GameOver,
};

struct Event {
    Ev type;
    float x, y;
    int a;  // player index, or -1
    int b;
    int c;
};

class World {
public:
    explicit World(uint64_t seed);

    // Starts a game with one hero per player, on any level (0-based).
    void newGame(const std::vector<Hero>& heroes, int level);
    void setInput(int player, const Input& in) { inputs_[player] = in; }
    int update(float dt);  // runs whole ticks, keeps the rest and returns how many it ran
    void tick();
    std::vector<Event> takeEvents();

    Phase phase() const { return phase_; }
    float phaseTime() const { return phaseTime_; }
    float levelTime() const { return levelTime_; }
    int level() const { return level_; }
    const LevelDef& def() const { return levelDef(level_); }

    int cols() const { return cols_; }
    int rows() const { return rows_; }
    Tile tile(int tx, int ty) const { return inside(tx, ty) ? tiles_[index(tx, ty)] : Tile::Wall; }
    Item item(int tx, int ty) const { return inside(tx, ty) ? items_[index(tx, ty)] : Item::None; }
    const Generator* generatorAt(int tx, int ty) const;
    bool solid(int tx, int ty) const;  // walls, doors and generators

    int playerCount() const { return playerCount_; }
    const Player& player(int i) const { return players_[i]; }
    bool playerShooting(int i) const;  // has a shot in the air
    const std::vector<Monster>& monsters() const { return monsters_; }
    const std::vector<Generator>& generators() const { return generators_; }
    const std::vector<Shot>& shots() const { return shots_; }
    int keys() const { return keys_; }  // shared by the players

    // Top-left corner of the view, in level pixels.
    float viewX() const { return viewX_; }
    float viewY() const { return viewY_; }
    bool inView(float x, float y, float margin) const;

    // No wall, door or generator between two points.
    bool clearLine(float x0, float y0, float x1, float y1) const;

    // For tests and screenshots.
    void loadLevel(const LevelDef& def);
    void setHealth(int player, float health) { players_[player].health = health; }
    void setPotions(int player, int n) { players_[player].potions = n; }
    void setPosition(int player, float x, float y);
    void setKeys(int n) { keys_ = n; }
    void addMonster(MonsterKind kind, int level, float x, float y);
    void clearMonsters() { monsters_.clear(); }

private:
    bool inside(int tx, int ty) const { return tx >= 0 && ty >= 0 && tx < cols_ && ty < rows_; }
    size_t index(int tx, int ty) const { return size_t(ty) * size_t(cols_) + size_t(tx); }
    void emit(Ev type, float x, float y, int a = -1, int b = 0, int c = 0);

    void startLevel(int level);
    void placePlayers();
    void updateCamera();
    void fileMonsters();

    void updatePlayer(int i);
    void walkPlayer(int i, float dx, float dy);
    bool stepPlayer(int i, float dx, float dy);
    void strike(int i, int monster, Generator* gen);
    void collect(int i);
    void openDoors(int tx, int ty);
    void hurtPlayer(int i, float damage);
    void losing(int i, float health);
    void castMagic(int player, int power, float x, float y);

    void updateMonster(int i);
    bool stepMonster(Monster& m, float dx, float dy);
    int nearestPlayer(float x, float y) const;
    void hurtMonster(int i, int damage, int player);
    void hurtGenerator(Generator& g, int damage, int player);
    void updateGenerator(Generator& g);
    void updateShot(size_t i);
    bool shotHits(Shot& s);

    template <class F>
    bool nearbyMonsters(float x, float y, F f);  // stops when f returns true

    Rng rng_;
    Phase phase_ = Phase::Play;
    float phaseTime_ = 0.f, levelTime_ = 0.f, spare_ = 0.f;
    int level_ = 0;
    int strengthBonus_ = 0;  // one more for every time round the levels
    float hurry_ = 1.f;      // generators get quicker as well
    int cols_ = 0, rows_ = 0;
    std::vector<Tile> tiles_;
    std::vector<Item> items_;
    std::vector<int> gens_;          // generator index + 1 per tile
    std::vector<int> first_, next_;  // monsters by tile, as linked lists
    std::vector<Generator> generators_;
    std::vector<Monster> monsters_;
    std::vector<Shot> shots_;
    std::vector<Event> events_;
    Vec starts_[kMaxPlayers] = {};
    Player players_[kMaxPlayers];
    Input inputs_[kMaxPlayers];
    int playerCount_ = 0;
    int keys_ = 0;
    int nextId_ = 1;
    float lockedT_ = 0.f;
    float viewX_ = 0.f, viewY_ = 0.f;
};

const char* monsterName(MonsterKind k);

}  // namespace glove
