#include "app/game.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "gfx/canvas.h"

namespace glove {
namespace {

constexpr float kPi = 3.14159265f;

const SDL_Color kGood = rgba(140, 240, 150);
const SDL_Color kBad = rgba(255, 110, 96);
const SDL_Color kGold = rgba(255, 214, 90);
const SDL_Color kPlain = rgba(240, 244, 255);

enum Hint { kHintGenerator, kHintGhost, kHintKey, kHintDoor, kHintFood, kHintPotion, kHintReaper };

// Two sets of keys. A lone player can use either.
struct Keys {
    SDL_Scancode up, down, left, right, fire[2], magic[2];
};
const Keys kKeys[kMaxPlayers] = {
    {SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, {SDL_SCANCODE_SPACE, SDL_SCANCODE_F},
     {SDL_SCANCODE_E, SDL_SCANCODE_Q}},
    {SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, {SDL_SCANCODE_RCTRL, SDL_SCANCODE_SLASH},
     {SDL_SCANCODE_RETURN, SDL_SCANCODE_PERIOD}},
};

bool isConfirm(SDL_Keycode k) { return k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE; }

uint64_t freshSeed() {
    return (uint64_t(SDL_GetPerformanceCounter()) * 0x9E3779B97F4A7C15ull) ^ (uint64_t(SDL_GetTicks()) << 32);
}

bool inside(const SDL_Rect& r, float x, float y) {
    return x >= float(r.x) && x < float(r.x + r.w) && y >= float(r.y) && y < float(r.y + r.h);
}

}  // namespace

SDL_Color toColor(RGBA c) {
    auto ch = [](float v) { return Uint8(std::lround(clamp01(v) * 255.f)); };
    return rgba(ch(c.r), ch(c.g), ch(c.b), ch(c.a));
}

Game::~Game() { shutdown(); }

// ---------------------------------------------------------------- lifecycle

int Game::run(const Options& opt) {
    if (!init(opt)) {
        shutdown();
        return 1;
    }
    if (!opt.screenshot.empty()) {
        const int rc = runScreenshot(opt);
        shutdown();
        return rc;
    }
    const double freq = double(SDL_GetPerformanceFrequency());
    Uint64 last = SDL_GetPerformanceCounter();
    while (running_) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) handleEvent(e);
        const Uint64 now = SDL_GetPerformanceCounter();
        const float dt = std::min(0.05f, float(double(now - last) / freq));
        last = now;
        update(dt);
        renderFrame();
        present();
        if (!vsync_) {
            const double spent = double(SDL_GetPerformanceCounter() - now) / freq;
            if (spent < 1.0 / 120.0) SDL_Delay(Uint32((1.0 / 120.0 - spent) * 1000.0));
        }
    }
    record();
    persist();
    shutdown();
    return 0;
}

bool Game::init(const Options& opt) {
    const bool offscreen = !opt.screenshot.empty();
    persist_ = !offscreen;
    // Window sizes in real pixels, so the 640 x 360 screen scales by whole steps.
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    sdlReady_ = true;
    settings_ = offscreen ? Settings{} : loadSettings();

    int scale = opt.scale;
    if (scale <= 0) {
        SDL_Rect usable{0, 0, 1280, 720};
        SDL_GetDisplayUsableBounds(0, &usable);
        scale = std::min((usable.w - 32) / kScreenW, (usable.h - 64) / kScreenH);
    }
    scale = std::clamp(scale, 1, 8);
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (offscreen) flags |= SDL_WINDOW_HIDDEN;
    else if (settings_.fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    window_ = SDL_CreateWindow("Metal Glove", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kScreenW * scale,
                               kScreenH * scale, flags);
    if (!window_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create window: %s", SDL_GetError());
        return false;
    }
    SDL_SetWindowMinimumSize(window_, kScreenW, kScreenH);

    renderer_ = SDL_CreateRenderer(window_, -1,
                                   SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    if (!renderer_) renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
    if (!renderer_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not create renderer: %s", SDL_GetError());
        return false;
    }
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(renderer_, &info) == 0) vsync_ = (info.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);

    setWindowIcon();
    createAssets();
    if (!screen_) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Render target unavailable: %s", SDL_GetError());
        return false;
    }
    if (!offscreen) audio_.init();
    audio_.setMuted(settings_.muted);

    newDemo(opt.seed ? opt.seed : (offscreen ? 1u : freshSeed()));
    return true;
}

void Game::shutdown() {
    audio_.shutdown();
    destroyAssets();
    if (renderer_) SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
    if (window_) SDL_DestroyWindow(window_);
    window_ = nullptr;
    if (sdlReady_) SDL_Quit();
    sdlReady_ = false;
}

void Game::persist() {
    if (persist_) storeSettings(settings_);
}

// Plays offscreen with the autopilot up to the requested moment and saves one
// frame as a .bmp. Used for README screenshots and as an end-to-end smoke test.
int Game::runScreenshot(const Options& opt) {
    const uint64_t seed = opt.seed ? opt.seed : 1u;
    const float step = 1.f / 60.f;
    const std::string& s = opt.scene;
    settings_.players = std::clamp(opt.players, 1, kMaxPlayers);
    settings_.hero[0] = std::clamp(opt.hero, 1, kHeroCount) - 1;
    if (settings_.hero[1] == settings_.hero[0]) settings_.hero[1] = (settings_.hero[0] + 1) % kHeroCount;
    if (s == "menu") {
        const float secs = opt.seconds >= 0.f ? opt.seconds : 6.f;
        for (int i = 0; i < int(secs * 60.f); ++i) update(step);
    } else {
        settings_.startLevel = settings_.bestLevel = std::max(0, opt.level - 1);
        startGame(seed);
        for (int i = 0; i < kMaxPlayers; ++i) pilots_[i] = Autopilot(seed * 5 + uint64_t(i));
        auto play = [&](float seconds) {
            for (int i = 0; i < int(seconds * 60.f); ++i) {
                for (int k = 0; k < 2; ++k) {
                    drivePilots(*world_);
                    world_->tick();
                }
                consumeEvents(*world_, true);
                updateEffects(step);
                time_ += step;
            }
        };
        play(opt.seconds >= 0.f ? opt.seconds : 8.f);
        if (s == "magic") {
            world_->setPotions(0, 3);
            Input in;
            in.magic = true;
            world_->setInput(0, in);
            world_->tick();
            consumeEvents(*world_, true);
            play(0.15f);
        } else if (s == "clear") {
            for (int i = 0; i < 60 * 400 && world_->phase() == Phase::Play; ++i) play(step * 1.01f);
            play(0.8f);
        } else if (s == "over") {
            for (int i = 0; i < settings_.players; ++i) world_->setHealth(i, 0.01f);
            play(1.5f);
        } else if (s == "pause") {
            paused_ = true;
        }
        SDL_Log("screenshot: level %d phase %d health %.0f score %d monsters %d", world_->level() + 1,
                int(world_->phase()), double(world_->player(0).health), world_->player(0).score,
                int(world_->monsters().size()));
    }
    time_ = 0.25f;  // blinking prompts are visible
    renderFrame();  // leaves screen_ as the render target
    std::vector<uint32_t> px(size_t(kScreenW) * size_t(kScreenH));
    const int read = SDL_RenderReadPixels(renderer_, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), kScreenW * 4);
    SDL_SetRenderTarget(renderer_, nullptr);
    if (read != 0) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not read pixels: %s", SDL_GetError());
        return 1;
    }
    const int k = std::clamp(opt.shotScale, 1, 8), w = kScreenW * k, h = kScreenH * k;
    std::vector<uint32_t> big(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) big[size_t(y) * size_t(w) + size_t(x)] = px[size_t(y / k) * kScreenW + size_t(x / k)];
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(big.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
    const int saved = surf ? SDL_SaveBMP(surf, opt.screenshot.c_str()) : -1;
    if (surf) SDL_FreeSurface(surf);
    if (saved != 0) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Could not save screenshot: %s", SDL_GetError());
    return saved == 0 ? 0 : 1;
}

// ---------------------------------------------------------------- flow

void Game::startGame(uint64_t seed) {
    std::vector<Hero> heroes;
    for (int i = 0; i < settings_.players; ++i) heroes.push_back(Hero(settings_.hero[i]));
    world_ = std::make_unique<World>(seed);
    world_->newGame(heroes, settings_.startLevel);
    scene_ = Scene::Play;
    paused_ = false;
    newHigh_ = false;
    hinted_ = 0;
    dungeonLevel_ = -1;
    clearEffects();
    // The keys that chose Play are not meant for the hero.
    std::memset(tapped_, 0, sizeof tapped_);
    SDL_ShowCursor(SDL_DISABLE);
}

void Game::goToMenu() {
    record();
    persist();
    scene_ = Scene::Menu;
    paused_ = false;
    world_.reset();
    clearEffects();
    newDemo(freshSeed());
    SDL_ShowCursor(SDL_ENABLE);
}

// The attract mode: two autopilots play one of the levels.
void Game::newDemo(uint64_t seed) {
    demo_ = std::make_unique<World>(seed);
    const int a = int(seed % kHeroCount), b = (a + 1 + int((seed >> 8) % (kHeroCount - 1))) % kHeroCount;
    demo_->newGame({Hero(a), Hero(b)}, int((seed >> 16) % uint64_t(levelCount())));
    for (int i = 0; i < kMaxPlayers; ++i) pilots_[i] = Autopilot(seed + uint64_t(i));
    dungeonLevel_ = -1;
}

void Game::record() {
    if (!world_) return;
    int best = 0;
    for (int i = 0; i < world_->playerCount(); ++i) best = std::max(best, world_->player(i).score);
    if (best > settings_.hiscore) {
        settings_.hiscore = best;
        newHigh_ = true;
    }
    settings_.bestLevel = std::clamp(world_->level(), settings_.bestLevel, 98);
}

bool Game::inPlay() const {
    return scene_ == Scene::Play && world_ && !paused_ && world_->phase() != Phase::GameOver;
}

void Game::setPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    pauseSel_ = 0;
    std::memset(tapped_, 0, sizeof tapped_);
    audio_.play(Sfx::Tick);
    SDL_ShowCursor(paused ? SDL_ENABLE : SDL_DISABLE);
}

void Game::toggleFullscreen() {
    settings_.fullscreen = !settings_.fullscreen;
    SDL_SetWindowFullscreen(window_, settings_.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

void Game::toggleMute() {
    settings_.muted = !settings_.muted;
    audio_.setMuted(settings_.muted);
    audio_.play(Sfx::Tick);
}

// ---------------------------------------------------------------- input

void Game::handleEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_QUIT:
            running_ = false;
            break;
        case SDL_KEYDOWN: {
            const SDL_Scancode code = e.key.keysym.scancode;
            if (code >= 0 && code < SDL_NUM_SCANCODES) {
                held_[code] = true;
                if (!e.key.repeat) tapped_[code] = true;
            }
            onKey(code, e.key.keysym.sym, e.key.repeat != 0);
            break;
        }
        case SDL_KEYUP:
            if (e.key.keysym.scancode >= 0 && e.key.keysym.scancode < SDL_NUM_SCANCODES)
                held_[e.key.keysym.scancode] = false;
            break;
        case SDL_MOUSEMOTION:
            onMouseMove(e.motion);
            break;
        case SDL_MOUSEBUTTONDOWN:
            onMouseDown(e.button);
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                std::memset(held_, 0, sizeof held_);
                if (inPlay()) setPaused(true);
            }
            break;
        case SDL_RENDER_DEVICE_RESET:
            destroyAssets();
            createAssets();
            break;
        default:
            break;
    }
}

void Game::onKey(SDL_Scancode, SDL_Keycode key, bool repeat) {
    const bool alt = (SDL_GetModState() & KMOD_ALT) != 0;
    if (key == SDLK_F11 || (alt && (key == SDLK_RETURN || key == SDLK_KP_ENTER))) {
        if (!repeat) toggleFullscreen();
        return;
    }
    if (key == SDLK_m) {
        if (!repeat) toggleMute();
        return;
    }
    if (scene_ == Scene::Menu) {
        menuKey(key);
        return;
    }
    if (!world_ || repeat) return;
    if (paused_) {
        pauseKey(key);
    } else if (world_->phase() == Phase::GameOver) {
        if ((isConfirm(key) || key == SDLK_ESCAPE) && world_->phaseTime() > 1.2f) goToMenu();
    } else if (key == SDLK_ESCAPE || key == SDLK_p) {
        setPaused(true);
    }
}

std::vector<Game::Item> Game::menuItems() const {
    std::vector<Item> items = {Item::Play, Item::Players, Item::Hero1};
    if (settings_.players > 1) items.push_back(Item::Hero2);
    for (Item i : {Item::Level, Item::Sound, Item::Screen, Item::Quit}) items.push_back(i);
    return items;
}

void Game::menuKey(SDL_Keycode key) {
    const std::vector<Item> items = menuItems();
    const int count = int(items.size());
    menuSel_ = std::clamp(menuSel_, 0, count - 1);
    const Item item = items[size_t(menuSel_)];
    const bool valued = item != Item::Play && item != Item::Quit;
    switch (key) {
        case SDLK_UP:
        case SDLK_w:
            menuSel_ = (menuSel_ + count - 1) % count;
            audio_.play(Sfx::Tick);
            break;
        case SDLK_DOWN:
        case SDLK_s:
            menuSel_ = (menuSel_ + 1) % count;
            audio_.play(Sfx::Tick);
            break;
        case SDLK_LEFT:
        case SDLK_a:
            if (valued) activate(item, -1);
            break;
        case SDLK_RIGHT:
        case SDLK_d:
            if (valued) activate(item, 1);
            break;
        case SDLK_ESCAPE:
            running_ = false;
            break;
        default:
            if (isConfirm(key)) activate(item, 1);
            break;
    }
}

void Game::pauseKey(SDL_Keycode key) {
    if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_w || key == SDLK_s) {
        pauseSel_ ^= 1;
        audio_.play(Sfx::Tick);
    } else if (key == SDLK_ESCAPE || key == SDLK_p) {
        setPaused(false);
    } else if (isConfirm(key)) {
        if (pauseSel_ == 0) setPaused(false);
        else goToMenu();
    }
}

// Every player picks a hero of their own.
void Game::changeHero(int player, int dir) {
    int& h = settings_.hero[player];
    do h = (h + dir + kHeroCount) % kHeroCount;
    while (settings_.players > 1 && h == settings_.hero[1 - player]);
}

void Game::activate(Item item, int dir) {
    switch (item) {
        case Item::Play:
            startGame(freshSeed());
            return;
        case Item::Players:
            settings_.players = settings_.players % kMaxPlayers + 1;
            if (settings_.hero[1] == settings_.hero[0]) changeHero(1, 1);
            break;
        case Item::Hero1: changeHero(0, dir); break;
        case Item::Hero2: changeHero(1, dir); break;
        case Item::Level: {
            const int n = settings_.bestLevel + 1;
            settings_.startLevel = (settings_.startLevel + dir + n) % n;
            break;
        }
        case Item::Sound: toggleMute(); return;
        case Item::Screen: toggleFullscreen(); break;
        case Item::Quit: running_ = false; return;
    }
    audio_.play(Sfx::Tick);
}

void Game::onMouseMove(const SDL_MouseMotionEvent& m) {
    float sx = 0.f, sy = 0.f;
    if (!toScreen(m.x, m.y, sx, sy)) return;
    if (scene_ == Scene::Menu) {
        for (int i = 0; i < int(menuItems().size()); ++i)
            if (inside(itemRect(i), sx, sy) && menuSel_ != i) {
                menuSel_ = i;
                audio_.play(Sfx::Tick);
            }
    } else if (paused_) {
        for (int i = 0; i < 2; ++i)
            if (inside(pauseRect(i), sx, sy) && pauseSel_ != i) {
                pauseSel_ = i;
                audio_.play(Sfx::Tick);
            }
    }
}

void Game::onMouseDown(const SDL_MouseButtonEvent& b) {
    if (b.button != SDL_BUTTON_LEFT && b.button != SDL_BUTTON_RIGHT) return;
    float sx = 0.f, sy = 0.f;
    const bool on = toScreen(b.x, b.y, sx, sy);
    if (scene_ == Scene::Play && world_) {
        if (paused_) {
            if (on && inside(pauseRect(0), sx, sy)) setPaused(false);
            else if (on && inside(pauseRect(1), sx, sy)) goToMenu();
        } else if (world_->phase() == Phase::GameOver && world_->phaseTime() > 1.2f) {
            goToMenu();
        }
        return;
    }
    if (!on) return;
    const std::vector<Item> items = menuItems();
    for (int i = 0; i < int(items.size()); ++i) {
        const SDL_Rect r = itemRect(i);
        if (!inside(r, sx, sy)) continue;
        menuSel_ = i;
        // Values step back with the right button or on the left half of the line.
        const bool back = b.button == SDL_BUTTON_RIGHT || sx < float(r.x + r.w / 2);
        activate(items[size_t(i)], back ? -1 : 1);
        return;
    }
}

void Game::readControls() {
    auto down = [&](SDL_Scancode c) { return held_[c] || tapped_[c]; };
    const bool alone = world_->playerCount() == 1;
    for (int i = 0; i < world_->playerCount(); ++i) {
        Input in;
        for (int k = 0; k < kMaxPlayers; ++k) {
            if (k != i && !alone) continue;
            const Keys& key = kKeys[k];
            in.dx += int(down(key.right)) - int(down(key.left));
            in.dy += int(down(key.down)) - int(down(key.up));
            in.fire = in.fire || down(key.fire[0]) || down(key.fire[1]);
            in.magic = in.magic || down(key.magic[0]) || down(key.magic[1]);
        }
        in.dx = std::clamp(in.dx, -1, 1);
        in.dy = std::clamp(in.dy, -1, 1);
        world_->setInput(i, in);
    }
}

// ---------------------------------------------------------------- simulation

void Game::drivePilots(World& w) {
    for (int i = 0; i < w.playerCount(); ++i) w.setInput(i, pilots_[i].drive(w, i));
}

void Game::update(float dt) {
    time_ += dt;
    if (scene_ == Scene::Menu) {
        if (!demo_) return;
        // The pilots expect to be asked every tick.
        const int ticks = std::max(1, int(std::lround(dt / kTick)));
        for (int i = 0; i < ticks; ++i) {
            drivePilots(*demo_);
            demo_->tick();
        }
        consumeEvents(*demo_, false);
        if (demo_->phase() == Phase::GameOver && demo_->phaseTime() > 2.f) {
            clearEffects();
            newDemo(freshSeed());
        }
        updateEffects(dt);
        return;
    }
    if (paused_ || !world_) return;
    readControls();
    if (world_->update(dt) > 0) std::memset(tapped_, 0, sizeof tapped_);
    consumeEvents(*world_, true);
    updateEffects(dt);

    // A heartbeat while anyone is close to the end.
    beatT_ -= dt;
    if (beatT_ > 0.f || world_->phase() != Phase::Play) return;
    for (int i = 0; i < world_->playerCount(); ++i) {
        const Player& p = world_->player(i);
        if (p.state != PlayerState::Alive || p.health >= kLowHealth * 0.5f) continue;
        beatT_ = 0.6f + p.health / kLowHealth;
        audio_.play(Sfx::Heartbeat, 0.9f);
        return;
    }
}

void Game::say(const std::string& s, SDL_Color c) {
    message_ = s;
    messageColor_ = c;
    messageT_ = 3.2f;
}

void Game::hint(int which, const std::string& s) {
    if (hinted_ >> which & 1u) return;
    hinted_ |= 1u << which;
    say(s, kPlain);
}

void Game::consumeEvents(World& w, bool live) {
    auto sound = [&](Sfx s, float volume) {
        if (live) audio_.play(s, volume);
    };
    for (const Event& e : w.takeEvents()) {
        const bool byPlayer = e.a >= 0 && e.a < w.playerCount();
        const Hero hero = byPlayer ? w.player(e.a).hero : Hero::Warrior;
        const SDL_Color own = toColor(art::heroColor(int(hero)));
        const std::string name = heroDef(hero).name;
        switch (e.type) {
            case Ev::Shoot: sound(Sfx(int(Sfx::Shot0) + e.b), 0.55f); break;
            case Ev::ShotWall:
                sparks(e.x, e.y, rgba(220, 214, 196), 3, 50.f);
                sound(Sfx::Thud, 0.4f);
                break;
            case Ev::MonsterHit:
                sparks(e.x, e.y, toColor(art::monsterColor(e.b, 1)), 5, 80.f);
                sound(Sfx::Hit, 0.6f);
                break;
            case Ev::MonsterDie:
                splinters(e.x, e.y, toColor(art::monsterColor(e.b, 1)), 9, 1.f);
                sparks(e.x, e.y, rgba(255, 240, 210), 5, 90.f);
                sound(Sfx::Kill, 0.6f);
                if (e.c >= 500) floatText(e.x, e.y, std::to_string(e.c), kGold);
                break;
            case Ev::GhostPop:
                sparks(e.x, e.y, rgba(190, 220, 255), 14, 110.f);
                sound(Sfx::Ghost, 0.7f);
                if (live) hint(kHintGhost, "SHOOT GHOSTS BEFORE THEY TOUCH YOU");
                break;
            case Ev::ShotReaper:
                sparks(e.x, e.y, rgba(200, 200, 230), 4, 70.f);
                sound(Sfx::Clank, 0.6f);
                if (live) hint(kHintReaper, "ONLY MAGIC STOPS A REAPER");
                break;
            case Ev::GenHit:
                splinters(e.x, e.y, rgba(200, 190, 168), 6, 0.8f);
                sound(Sfx::GenHit, 0.8f);
                break;
            case Ev::GenBreak:
                splinters(e.x, e.y, rgba(200, 190, 168), 22, 1.4f);
                sparks(e.x, e.y, toColor(art::monsterColor(e.b, 3)), 14, 130.f);
                floatText(e.x, e.y - 6.f, std::to_string(e.c), kGold);
                sound(Sfx::GenBreak, 0.8f);
                shake_ = std::max(shake_, 0.25f);
                break;
            case Ev::Spawn:
                sparks(e.x, e.y, toColor(art::monsterColor(e.b, 2)), 5, 40.f);
                sound(Sfx::Spawn, 0.35f);
                if (live) hint(kHintGenerator, "MONSTERS KEEP COMING UNTIL YOU SMASH WHAT MAKES THEM");
                break;
            case Ev::EnemyShoot: sound(Sfx::Fireball, 0.5f); break;
            case Ev::Hurt:
                sparks(e.x, e.y, rgba(255, 90, 80), 6, 70.f);
                sound(Sfx::Hurt, 0.6f);
                break;
            case Ev::Drain:
                sparks(e.x, e.y, rgba(255, 60, 60), 3, 50.f);
                sound(Sfx::Drain, 0.6f);
                if (live) hint(kHintReaper, "ONLY MAGIC STOPS A REAPER");
                break;
            case Ev::ReaperDone:
                sparks(e.x, e.y, rgba(120, 90, 160), 20, 90.f);
                sound(Sfx::Ghost, 0.8f);
                break;
            case Ev::Melee: sound(Sfx::Melee, 0.5f); break;
            case Ev::Pickup: {
                const SDL_Color c = e.b == int(glove::Item::Food) ? kGood : kGold;
                sparks(e.x, e.y, c, 8, 60.f);
                switch (glove::Item(e.b)) {
                    case glove::Item::Food:
                        floatText(e.x, e.y - 8.f, "+" + std::to_string(int(kFoodHealth)), kGood);
                        sound(Sfx::Food, 0.8f);
                        if (live) hint(kHintFood, "FOOD RESTORES HEALTH - DO NOT SHOOT IT");
                        break;
                    case glove::Item::Key:
                        sound(Sfx::Key, 0.8f);
                        if (live) hint(kHintKey, "A KEY OPENS ONE DOOR");
                        break;
                    case glove::Item::Potion:
                        sound(Sfx::Potion, 0.8f);
                        if (live)
                            hint(kHintPotion, e.a == 0 ? "PRESS E TO USE A POTION" : "PRESS ENTER TO USE A POTION");
                        break;
                    case glove::Item::Treasure:
                        floatText(e.x, e.y - 8.f, std::to_string(e.c), kGold);
                        sound(Sfx::Treasure, 0.8f);
                        break;
                    case glove::Item::None: break;
                }
                break;
            }
            case Ev::DoorOpen:
                splinters(e.x, e.y, rgba(170, 110, 60), 12, 0.8f);
                sound(Sfx::Door, 0.8f);
                break;
            case Ev::DoorLocked:
                sound(Sfx::Locked, 0.6f);
                if (live) hint(kHintDoor, "LOCKED - FIND A KEY");
                break;
            case Ev::FoodShot:
                splinters(e.x, e.y, rgba(230, 160, 90), 12, 0.9f);
                sound(Sfx::Splat, 0.8f);
                if (live) say("THE " + name + " SHOT THE FOOD!", kBad);
                break;
            case Ev::PotionShot: splinters(e.x, e.y, rgba(120, 180, 255), 10, 0.9f); break;
            case Ev::Magic: {
                const SDL_Color c = e.b >= 3 ? rgba(255, 230, 120) : (e.b == 2 ? rgba(130, 190, 255) : rgba(190, 150, 255));
                waves_.push_back(Wave{e.x, e.y, 0.f, c});
                flash_ = 0.3f + 0.06f * float(e.b);
                flashColor_ = c;
                shake_ = std::max(shake_, 0.25f + 0.12f * float(e.b));
                sparks(e.x, e.y, c, 40, 260.f);
                sound(Sfx::Magic, 0.9f);
                break;
            }
            case Ev::LowHealth:
                if (live) say("THE " + name + " NEEDS FOOD!", kBad);
                break;
            case Ev::PlayerDie:
                splinters(e.x, e.y, own, 26, 1.3f);
                sparks(e.x, e.y, rgba(255, 90, 80), 20, 130.f);
                sound(Sfx::Die, 0.9f);
                shake_ = std::max(shake_, 0.5f);
                if (live && w.playerCount() > 1)
                    say("THE " + name + " HAS FALLEN - REACH THE EXIT TO BRING THEM BACK", kBad);
                break;
            case Ev::PlayerExit:
                sparks(e.x, e.y, own, 24, 90.f);
                sound(Sfx::Exit, 0.8f);
                break;
            case Ev::LevelStart:
                clearEffects();
                dungeonLevel_ = -1;
                sound(Sfx::LevelStart, 0.8f);
                if (live) {
                    record();
                    persist();
                }
                break;
            case Ev::LevelClear: break;
            case Ev::GameOver:
                if (live) {
                    audio_.play(Sfx::GameOver, 0.9f);
                    messageT_ = 0.f;
                    record();
                    persist();
                    SDL_ShowCursor(SDL_ENABLE);
                }
                break;
        }
    }
}

float Game::frand() {
    rngState_ = rngState_ * 1664525u + 1013904223u;
    return float(rngState_ >> 8) / float(1u << 24);
}

void Game::splinters(float x, float y, SDL_Color c, int count, float power) {
    for (int i = 0; i < count; ++i) {
        Bit b;
        b.x = x + frand(-6.f, 6.f);
        b.y = y + frand(-6.f, 6.f);
        const float a = frand(0.f, 2.f * kPi), v = frand(30.f, 120.f) * power;
        b.vx = std::cos(a) * v;
        b.vy = std::sin(a) * v;
        b.rot = frand(0.f, 2.f * kPi);
        b.spin = frand(-12.f, 12.f);
        b.size = frand(1.6f, 3.8f);
        b.maxLife = b.life = frand(0.35f, 0.8f);
        const float k = frand(0.7f, 1.2f);
        b.color = rgba(Uint8(std::min(255.f, float(c.r) * k)), Uint8(std::min(255.f, float(c.g) * k)),
                       Uint8(std::min(255.f, float(c.b) * k)));
        bits_.push_back(b);
    }
}

void Game::sparks(float x, float y, SDL_Color c, int count, float speed) {
    for (int i = 0; i < count; ++i) {
        const float a = frand(0.f, 2.f * kPi), v = frand(0.3f, 1.f) * speed, life = frand(0.2f, 0.5f);
        sparks_.push_back(Spark{x, y, std::cos(a) * v, std::sin(a) * v, life, life, frand(5.f, 9.f), c});
    }
}

void Game::floatText(float x, float y, const std::string& s, SDL_Color c) {
    floaters_.push_back(Floater{x, y, 0.f, s, c});
}

void Game::clearEffects() {
    bits_.clear();
    sparks_.clear();
    floaters_.clear();
    waves_.clear();
    messageT_ = 0.f;
    flash_ = shake_ = shakeX_ = shakeY_ = 0.f;
}

void Game::updateEffects(float dt) {
    for (Bit& b : bits_) {  // seen from above, splinters slide to a stop
        const float drag = std::max(0.f, 1.f - 3.5f * dt);
        b.vx *= drag;
        b.vy *= drag;
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        b.rot += b.spin * dt;
        b.life -= dt;
    }
    for (Spark& s : sparks_) {
        const float drag = std::max(0.f, 1.f - 4.f * dt);
        s.vx *= drag;
        s.vy *= drag;
        s.x += s.vx * dt;
        s.y += s.vy * dt;
        s.life -= dt;
    }
    for (Floater& f : floaters_) {
        f.t += dt;
        f.y -= 18.f * dt;
    }
    for (Wave& w : waves_) w.t += dt;
    auto prune = [](auto& v, auto gone) { v.erase(std::remove_if(v.begin(), v.end(), gone), v.end()); };
    prune(bits_, [](const Bit& b) { return b.life <= 0.f; });
    prune(sparks_, [](const Spark& s) { return s.life <= 0.f; });
    prune(floaters_, [](const Floater& f) { return f.t > 1.2f; });
    prune(waves_, [](const Wave& w) { return w.t > 0.7f; });
    messageT_ = std::max(0.f, messageT_ - dt);
    flash_ = std::max(0.f, flash_ - dt * 2.2f);
    shake_ = std::max(0.f, shake_ - dt * 1.6f);
    shakeX_ = std::round((frand() - 0.5f) * shake_ * 14.f);
    shakeY_ = std::round((frand() - 0.5f) * shake_ * 14.f);
}

}  // namespace glove
