#pragma once

#include <SDL.h>

#include <vector>

namespace glove {

enum class Sfx {
    Shot0,  // one per hero: axe, sword, magic bolt, arrow
    Shot1,
    Shot2,
    Shot3,
    Thud,       // a shot ends on a wall
    Hit,        // a monster loses a level
    Kill,
    Ghost,      // a ghost spends itself on a hero
    GenHit,
    GenBreak,
    Spawn,
    Fireball,
    Hurt,
    Drain,
    Clank,      // shots against a reaper
    Melee,
    Food,
    Key,
    Potion,
    Treasure,
    Door,
    Locked,
    Splat,      // food shot to pieces
    Magic,
    Heartbeat,
    Die,
    Exit,
    LevelStart,
    GameOver,
    Tick,
    Select,
    Count
};

// Synthesized sound effects mixed in the SDL audio callback. If no audio
// device is available the game simply runs silently.
class Audio {
public:
    ~Audio() { shutdown(); }

    bool init();
    void shutdown();
    void play(Sfx sfx, float volume = 1.f);
    void setMuted(bool muted) { muted_ = muted; }

private:
    static void SDLCALL callback(void* user, Uint8* stream, int len);
    void synthesize();

    struct Voice {
        int sound;
        size_t pos;
        float volume;
    };

    SDL_AudioDeviceID device_ = 0;
    int rate_ = 44100;
    std::vector<float> sounds_[int(Sfx::Count)];
    std::vector<Voice> voices_;  // guarded by SDL_LockAudioDevice
    Uint32 lastPlayed_[int(Sfx::Count)] = {};
    bool muted_ = false;
};

}  // namespace glove
