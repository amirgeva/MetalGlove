#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "app/game.h"

namespace {

void usage() {
    std::printf(
        "Metal Glove - an overhead dungeon crawler.\n\n"
        "  --scale N              window size as a multiple of 640x360 (default: as large as fits)\n"
        "  --screenshot FILE.bmp  play offscreen with the autopilot, save one frame and exit\n"
        "  --scene NAME           what to capture: menu | play | magic | pause | clear | over (default play)\n"
        "  --level N              level to play for --screenshot (default 1)\n"
        "  --hero N               hero to play for --screenshot: 1 warrior, 2 guardian, 3 wizard, 4 archer\n"
        "  --players N            players for --screenshot (default 1)\n"
        "  --time S               seconds of autopilot play before the capture\n"
        "  --seed N               random seed (screenshots default to 1)\n"
        "  --shot-scale N         pixel scale of the saved screenshot (default 2)\n");
}

}  // namespace

int main(int argc, char* argv[]) {
    glove::Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const char* next = i + 1 < argc ? argv[i + 1] : nullptr;
        if (a == "--help" || a == "-h") {
            usage();
            return 0;
        }
        if (!next) continue;
        if (a == "--scale") opt.scale = std::atoi(next);
        else if (a == "--screenshot") opt.screenshot = next;
        else if (a == "--scene") opt.scene = next;
        else if (a == "--level") opt.level = std::atoi(next);
        else if (a == "--hero") opt.hero = std::atoi(next);
        else if (a == "--players") opt.players = std::atoi(next);
        else if (a == "--time") opt.seconds = float(std::atof(next));
        else if (a == "--seed") opt.seed = std::strtoull(next, nullptr, 10);
        else if (a == "--shot-scale") opt.shotScale = std::atoi(next);
        else continue;
        ++i;
    }
    glove::Game game;
    return game.run(opt);
}
