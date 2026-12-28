#pragma once

namespace glove {

// Kept between sessions in the per-user preferences folder that SDL picks for
// each platform (e.g. %APPDATA%\MetalGlove\MetalGlove on Windows,
// ~/.local/share/MetalGlove/MetalGlove on Linux).
struct Settings {
    int hiscore = 0;
    int bestLevel = 0;   // highest level reached (0-based); play can start at any level up to it
    int startLevel = 0;  // the level chosen in the menu
    int players = 1;
    int hero[2] = {0, 3};  // never the same one twice
    bool muted = false;
    bool fullscreen = false;
};

Settings loadSettings();
void storeSettings(const Settings& s);

}  // namespace glove
