#pragma once

#include <SDL.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "app/audio.h"
#include "app/save.h"
#include "core/autopilot.h"
#include "core/world.h"
#include "gfx/art.h"

namespace glove {

class Canvas;

// The game draws a fixed 640 x 360 screen and scales it up to the window. The
// dungeon takes the left of it and a panel the rest.
constexpr int kScreenW = 640;
constexpr int kScreenH = 360;
constexpr int kPanelX = kViewW;
constexpr int kPanelW = kScreenW - kViewW;

struct Options {
    int scale = 0;               // window size as a multiple of 640 x 360 (0 = as large as fits)
    std::string screenshot;      // render one frame to this .bmp and exit
    std::string scene = "play";  // menu | play | magic | pause | clear | over
    int level = 1;               // screenshot: level to play (1-based)
    int hero = 1;                // screenshot: 1-based
    int players = 1;             // screenshot
    float seconds = -1.f;        // screenshot: seconds of autopilot play first (-1 = per scene)
    uint64_t seed = 0;           // 0 = random (screenshots default to 1)
    int shotScale = 2;           // screenshot: pixel scale of the saved image
};

class Game {
public:
    ~Game();
    int run(const Options& opt);

private:
    enum class Scene { Menu, Play };
    enum class Item { Play, Players, Hero1, Hero2, Level, Sound, Screen, Quit };

    struct Bit {  // a flying splinter
        float x, y, vx, vy, rot, spin, size, life, maxLife;
        SDL_Color color;
    };
    struct Spark {
        float x, y, vx, vy, life, maxLife, size;
        SDL_Color color;
    };
    struct Floater {
        float x, y, t;
        std::string text;
        SDL_Color color;
    };
    struct Wave {  // the ring of a spell
        float x, y, t;
        SDL_Color color;
    };

    bool init(const Options& opt);
    void shutdown();
    int runScreenshot(const Options& opt);

    // Assets.
    void createAssets();
    void destroyAssets();
    SDL_Texture* makeTexture(const Canvas& c);
    template <class Draw>
    SDL_Texture* bakeSheet(Draw draw);
    void ensureDungeon(const World& w);
    void setWindowIcon();

    // Flow and input.
    void startGame(uint64_t seed);
    void goToMenu();
    void newDemo(uint64_t seed);
    void handleEvent(const SDL_Event& e);
    void onKey(SDL_Scancode code, SDL_Keycode key, bool repeat);
    void onMouseDown(const SDL_MouseButtonEvent& b);
    void onMouseMove(const SDL_MouseMotionEvent& m);
    void menuKey(SDL_Keycode key);
    void pauseKey(SDL_Keycode key);
    void activate(Item item, int dir);
    void changeHero(int player, int dir);
    void setPaused(bool paused);
    void toggleFullscreen();
    void toggleMute();
    void record();  // the high score and the furthest level
    void persist();
    bool inPlay() const;  // a game is on, not paused and not over
    void readControls();
    std::vector<Item> menuItems() const;

    // Simulation and effects.
    void update(float dt);
    void drivePilots(World& w);
    void consumeEvents(World& w, bool live);
    void updateEffects(float dt);
    void clearEffects();
    void say(const std::string& s, SDL_Color c);
    void hint(int which, const std::string& s);  // says it once per game
    void splinters(float x, float y, SDL_Color c, int count, float power);
    void sparks(float x, float y, SDL_Color c, int count, float speed);
    void floatText(float x, float y, const std::string& s, SDL_Color c);
    float frand();
    float frand(float lo, float hi) { return lo + (hi - lo) * frand(); }

    // Rendering, in screen pixels (render.cpp).
    void renderFrame();
    void present();
    void renderWorld(const World& w);
    void renderEffects();
    void renderPanel(const World* w);
    void renderPlayerBox(const World& w, int player, int y);
    void renderBanner(const World& w);
    void renderMenu();
    void renderHeroCard(int player, int x, int y, int w);
    void renderPause();
    void drawSprite(SDL_Texture* sheet, float x, float y, int dir, int pose, float flash, SDL_Color tint);
    void drawGlow(float x, float y, float size, SDL_Color c);
    void drawTile(SDL_Texture* t, int x, int y, int size = kTile);
    void drawPanel(int x, int y, int w, int h);
    void dimView(Uint8 alpha);

    // Text.
    int textWidth(const std::string& s, int scale) const;
    void drawText(const std::string& s, int x, int y, int scale, SDL_Color color, int align = -1, bool shadow = true);
    void drawTextRaw(const std::string& s, int x, int y, int scale, SDL_Color color);
    void fillRect(float x, float y, float w, float h, SDL_Color c);

    // Window mapping and layout.
    SDL_Rect screenRect() const;  // where the 640 x 360 image lands, in renderer output pixels
    bool toScreen(int wx, int wy, float& sx, float& sy) const;
    SDL_Rect itemRect(int index) const;
    SDL_Rect pauseRect(int index) const;
    std::string itemText(Item item) const;

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    bool sdlReady_ = false;
    bool running_ = true;
    bool vsync_ = false;
    bool persist_ = true;
    float time_ = 0.f;
    uint32_t rngState_ = 0x9E3779B9u;

    Audio audio_;
    Settings settings_;
    Scene scene_ = Scene::Menu;
    std::unique_ptr<World> world_;  // the players' game
    std::unique_ptr<World> demo_;   // the autopilot game behind the menu
    Autopilot pilots_[kMaxPlayers];
    bool held_[SDL_NUM_SCANCODES] = {};    // keys down
    bool tapped_[SDL_NUM_SCANCODES] = {};  // went down since the last tick, even if they are up again
    bool paused_ = false;
    int pauseSel_ = 0;
    int menuSel_ = 0;
    bool newHigh_ = false;
    float beatT_ = 0.f;  // until the next heartbeat
    unsigned hinted_ = 0;
    std::string message_;
    SDL_Color messageColor_{};
    float messageT_ = 0.f;

    // Textures.
    SDL_Texture* screen_ = nullptr;  // the 640 x 360 render target
    SDL_Texture* font_ = nullptr;
    SDL_Texture* heroes_[kHeroCount] = {};  // sheets: poses across, directions down
    SDL_Texture* monsters_[kMonsterKinds][3] = {};
    SDL_Texture* shots_[kHeroCount + 1] = {};  // one row of directions; the last is the fireball
    SDL_Texture* generators_[3][3] = {};
    SDL_Texture* foods_[art::kFoods] = {};
    SDL_Texture* key_ = nullptr;
    SDL_Texture* potion_ = nullptr;
    SDL_Texture* treasure_ = nullptr;
    SDL_Texture* doors_[2] = {};
    SDL_Texture* glow_ = nullptr;
    SDL_Texture* shadow_ = nullptr;
    SDL_Texture* panel_ = nullptr;
    SDL_Texture* slab_ = nullptr;
    SDL_Texture* logo_ = nullptr;
    SDL_Texture* smallLogo_[2] = {};
    SDL_Texture* dungeon_ = nullptr;  // the whole level
    int dungeonLevel_ = -1;
    int dungeonW_ = 0, dungeonH_ = 0;

    // Effects, in level coordinates.
    std::vector<Bit> bits_;
    std::vector<Spark> sparks_;
    std::vector<Floater> floaters_;
    std::vector<Wave> waves_;
    SDL_Color flashColor_{};
    float flash_ = 0.f;
    float shake_ = 0.f;
    float shakeX_ = 0.f, shakeY_ = 0.f;
};

// Shared by game.cpp and render.cpp.
inline SDL_Color rgba(Uint8 r, Uint8 g, Uint8 b, Uint8 a = 255) { return SDL_Color{r, g, b, a}; }
SDL_Color toColor(RGBA c);

}  // namespace glove
