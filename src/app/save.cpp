#include "app/save.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "core/world.h"

namespace glove {
namespace {

std::string settingsPath() {
    char* base = SDL_GetPrefPath("MetalGlove", "MetalGlove");
    if (!base) return {};
    std::string path = std::string(base) + "settings.ini";
    SDL_free(base);
    return path;
}

}  // namespace

Settings loadSettings() {
    Settings s;
    const std::string path = settingsPath();
    if (path.empty()) return s;
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return s;
    char line[256];
    while (std::fgets(line, sizeof line, f)) {
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const int value = std::atoi(eq + 1);
        if (!std::strcmp(line, "hiscore")) s.hiscore = value;
        else if (!std::strcmp(line, "best_level")) s.bestLevel = value;
        else if (!std::strcmp(line, "start_level")) s.startLevel = value;
        else if (!std::strcmp(line, "players")) s.players = value;
        else if (!std::strcmp(line, "hero1")) s.hero[0] = value;
        else if (!std::strcmp(line, "hero2")) s.hero[1] = value;
        else if (!std::strcmp(line, "muted")) s.muted = value != 0;
        else if (!std::strcmp(line, "fullscreen")) s.fullscreen = value != 0;
    }
    std::fclose(f);
    s.hiscore = std::max(0, s.hiscore);
    s.bestLevel = std::clamp(s.bestLevel, 0, 98);
    s.startLevel = std::clamp(s.startLevel, 0, s.bestLevel);
    s.players = std::clamp(s.players, 1, kMaxPlayers);
    for (int& h : s.hero) h = std::clamp(h, 0, kHeroCount - 1);
    if (s.hero[1] == s.hero[0]) s.hero[1] = (s.hero[0] + 1) % kHeroCount;
    return s;
}

void storeSettings(const Settings& s) {
    const std::string path = settingsPath();
    if (path.empty()) return;
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) {
        SDL_Log("Could not write %s", path.c_str());
        return;
    }
    std::fprintf(f, "hiscore=%d\nbest_level=%d\nstart_level=%d\nplayers=%d\nhero1=%d\nhero2=%d\nmuted=%d\nfullscreen=%d\n",
                 s.hiscore, s.bestLevel, s.startLevel, s.players, s.hero[0], s.hero[1], s.muted ? 1 : 0,
                 s.fullscreen ? 1 : 0);
    std::fclose(f);
}

}  // namespace glove
