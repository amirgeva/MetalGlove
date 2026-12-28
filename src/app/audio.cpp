#include "app/audio.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace glove {
namespace {

constexpr float kTwoPi = 6.28318530718f;

struct Noise {
    uint32_t s = 0x12345678u;
    float next() {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 23) - 1.f;
    }
};

// One-pole low-pass filter.
struct LowPass {
    float y = 0.f;
    float operator()(float x, float k) { return y += (x - y) * k; }
};

}  // namespace

bool Audio::init() {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SDL_Log("Audio unavailable: %s", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = &Audio::callback;
    want.userdata = this;
    device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!device_) {
        SDL_Log("No audio device: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    rate_ = have.freq;
    synthesize();
    voices_.reserve(32);
    SDL_PauseAudioDevice(device_, 0);
    return true;
}

void Audio::shutdown() {
    if (device_) {
        SDL_CloseAudioDevice(device_);
        device_ = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
}

void Audio::play(Sfx sfx, float volume) {
    if (!device_ || muted_) return;
    // A crowd dying at once is one sound, not twenty on top of each other.
    const Uint32 now = SDL_GetTicks();
    Uint32& last = lastPlayed_[int(sfx)];
    if (last && now - last < 35) return;
    last = now;
    SDL_LockAudioDevice(device_);
    if (voices_.size() < 24) voices_.push_back(Voice{int(sfx), 0, volume});
    SDL_UnlockAudioDevice(device_);
}

void SDLCALL Audio::callback(void* user, Uint8* stream, int len) {
    auto* self = static_cast<Audio*>(user);
    float* out = reinterpret_cast<float*>(stream);
    const size_t frames = size_t(len) / sizeof(float);
    std::fill(out, out + frames, 0.f);
    for (size_t v = 0; v < self->voices_.size();) {
        Voice& voice = self->voices_[v];
        const std::vector<float>& snd = self->sounds_[voice.sound];
        const size_t n = std::min(frames, snd.size() - voice.pos);
        for (size_t i = 0; i < n; ++i) out[i] += snd[voice.pos + i] * voice.volume;
        voice.pos += n;
        if (voice.pos >= snd.size()) {
            self->voices_[v] = self->voices_.back();
            self->voices_.pop_back();
        } else {
            ++v;
        }
    }
    // Soft clip so a busy fight saturates instead of crackling.
    for (size_t i = 0; i < frames; ++i) out[i] = std::tanh(out[i] * 1.2f) * 0.85f;
}

void Audio::synthesize() {
    const float rate = float(rate_);
    auto make = [&](float seconds) { return std::vector<float>(size_t(seconds * rate)); };
    auto at = [&](Sfx s) -> std::vector<float>& { return sounds_[int(s)]; };
    Noise noise;

    // A plucked tone with a few harmonics, added at `start` seconds.
    auto note = [&](std::vector<float>& s, float start, float freq, float decay, float gain, float h2 = 0.3f,
                    float h3 = 0.12f) {
        for (size_t i = size_t(start * rate); i < s.size(); ++i) {
            const float t = float(i) / rate - start;
            const float ph = kTwoPi * freq * t;
            const float env = std::exp(-t * decay) * std::min(1.f, t * 600.f);
            s[i] += (std::sin(ph) + h2 * std::sin(2.f * ph) + h3 * std::sin(3.f * ph)) * env * gain;
        }
    };

    // A tone that slides from one pitch to another.
    auto slide = [&](std::vector<float>& s, float from, float to, float rateOfFall, float decay, float gain, float buzz) {
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (to + (from - to) * std::exp(-t * rateOfFall)) / rate;
            const float v = std::sin(ph) + buzz * (std::sin(3.f * ph) * 0.4f + std::sin(5.f * ph) * 0.25f);
            s[i] += v * std::exp(-t * decay) * std::min(1.f, t * 800.f) * gain;
        }
    };
    // Filtered noise that fades: k near 1 is a hiss, near 0 a rumble.
    auto burst = [&](std::vector<float>& s, float start, float k, float decay, float gain, float attack = 900.f) {
        LowPass lp;
        for (size_t i = size_t(start * rate); i < s.size(); ++i) {
            const float t = float(i) / rate - start;
            s[i] += lp(noise.next(), k) * std::exp(-t * decay) * std::min(1.f, t * attack) * gain / std::sqrt(k);
        }
    };
    auto metal = [&](std::vector<float>& s, float start, float f, float decay, float gain) {
        const float r[4] = {1.f, 1.52f, 2.11f, 2.83f};
        for (int k = 0; k < 4; ++k) note(s, start, f * r[k], decay * (1.f + 0.35f * float(k)), gain / float(k + 1), 0.f, 0.f);
    };

    {  // The axe: a slow, heavy whoosh.
        auto& s = at(Sfx::Shot0) = make(0.2f);
        burst(s, 0.f, 0.12f, 18.f, 0.16f, 25.f);
        slide(s, 240.f, 110.f, 14.f, 20.f, 0.10f, 0.2f);
    }
    {  // The sword: a lighter one with an edge.
        auto& s = at(Sfx::Shot1) = make(0.18f);
        burst(s, 0.f, 0.3f, 22.f, 0.12f, 40.f);
        metal(s, 0.f, 1900.f, 34.f, 0.03f);
    }
    // The wizard's bolt.
    slide(at(Sfx::Shot2) = make(0.22f), 1250.f, 260.f, 16.f, 17.f, 0.12f, 0.5f);
    {  // The bow: a twang and a hiss.
        auto& s = at(Sfx::Shot3) = make(0.16f);
        slide(s, 420.f, 300.f, 30.f, 30.f, 0.14f, 0.8f);
        burst(s, 0.01f, 0.6f, 34.f, 0.07f);
    }
    {
        auto& s = at(Sfx::Thud) = make(0.08f);
        burst(s, 0.f, 0.2f, 60.f, 0.10f);
        slide(s, 170.f, 90.f, 40.f, 50.f, 0.10f, 0.f);
    }
    {
        auto& s = at(Sfx::Hit) = make(0.12f);
        burst(s, 0.f, 0.35f, 45.f, 0.14f);
        slide(s, 380.f, 160.f, 35.f, 32.f, 0.14f, 0.4f);
    }
    {
        auto& s = at(Sfx::Kill) = make(0.24f);
        burst(s, 0.f, 0.25f, 20.f, 0.16f);
        slide(s, 520.f, 70.f, 16.f, 15.f, 0.17f, 0.6f);
    }
    {  // Ghost: a short rising wail.
        auto& s = at(Sfx::Ghost) = make(0.45f);
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (330.f + 620.f * t + 34.f * std::sin(kTwoPi * 17.f * t)) / rate;
            s[i] = (std::sin(ph) + 0.4f * std::sin(2.f * ph)) * std::sin(3.14159f * t / 0.45f) * std::exp(-t * 3.f) * 0.22f;
        }
        burst(s, 0.f, 0.3f, 14.f, 0.12f);
    }
    {
        auto& s = at(Sfx::GenHit) = make(0.22f);
        burst(s, 0.f, 0.15f, 22.f, 0.24f);
        slide(s, 210.f, 80.f, 24.f, 20.f, 0.16f, 0.3f);
    }
    {  // GenBreak: it all comes down.
        auto& s = at(Sfx::GenBreak) = make(0.9f);
        burst(s, 0.f, 0.08f, 5.f, 0.30f);
        burst(s, 0.10f, 0.3f, 12.f, 0.14f);
        burst(s, 0.22f, 0.2f, 11.f, 0.12f);
        slide(s, 180.f, 42.f, 8.f, 6.f, 0.24f, 0.2f);
    }
    slide(at(Sfx::Spawn) = make(0.12f), 140.f, 260.f, 18.f, 24.f, 0.07f, 0.5f);
    {
        auto& s = at(Sfx::Fireball) = make(0.32f);
        burst(s, 0.f, 0.18f, 11.f, 0.15f, 60.f);
        slide(s, 300.f, 130.f, 9.f, 11.f, 0.08f, 0.7f);
    }
    {
        auto& s = at(Sfx::Hurt) = make(0.2f);
        slide(s, 330.f, 150.f, 18.f, 17.f, 0.20f, 0.9f);
        burst(s, 0.f, 0.3f, 40.f, 0.12f);
    }
    slide(at(Sfx::Drain) = make(0.12f), 880.f, 620.f, 20.f, 20.f, 0.10f, 0.7f);
    metal(at(Sfx::Clank) = make(0.25f), 0.f, 640.f, 20.f, 0.10f);
    {
        auto& s = at(Sfx::Melee) = make(0.12f);
        burst(s, 0.f, 0.25f, 38.f, 0.18f);
        metal(s, 0.f, 980.f, 40.f, 0.05f);
    }
    {  // Food: two bites and a contented hum.
        auto& s = at(Sfx::Food) = make(0.55f);
        burst(s, 0.f, 0.4f, 34.f, 0.17f);
        burst(s, 0.13f, 0.35f, 34.f, 0.17f);
        note(s, 0.27f, 392.f, 9.f, 0.10f);
        note(s, 0.35f, 523.25f, 9.f, 0.11f);
    }
    {
        auto& s = at(Sfx::Key) = make(0.45f);
        const float notes[4] = {2093.f, 2637.f, 2349.f, 3136.f};
        for (int n = 0; n < 4; ++n) note(s, 0.06f * float(n), notes[n], 15.f, 0.06f, 0.3f, 0.2f);
    }
    {  // Potion: bubbles.
        auto& s = at(Sfx::Potion) = make(0.5f);
        const float notes[5] = {440.f, 587.33f, 523.25f, 698.46f, 880.f};
        for (int n = 0; n < 5; ++n) note(s, 0.07f * float(n), notes[n], 16.f, 0.09f, 0.1f, 0.f);
    }
    {
        auto& s = at(Sfx::Treasure) = make(0.5f);
        note(s, 0.f, 1318.5f, 14.f, 0.08f, 0.4f, 0.2f);
        note(s, 0.07f, 1975.5f, 8.f, 0.09f, 0.4f, 0.2f);
    }
    {  // Door: a bolt, then a creak.
        auto& s = at(Sfx::Door) = make(0.6f);
        metal(s, 0.f, 420.f, 26.f, 0.12f);
        LowPass lp;
        for (size_t i = size_t(0.08f * rate); i < s.size(); ++i) {
            const float t = float(i) / rate - 0.08f;
            const float teeth = std::fmod(t * (42.f + 46.f * t), 1.f) < 0.25f ? 1.f : 0.f;
            s[i] += lp(teeth * noise.next(), 0.4f) * std::exp(-t * 5.f) * 0.32f;
        }
    }
    {
        auto& s = at(Sfx::Locked) = make(0.2f);
        metal(s, 0.f, 300.f, 30.f, 0.12f);
        metal(s, 0.08f, 280.f, 30.f, 0.12f);
    }
    {
        auto& s = at(Sfx::Splat) = make(0.3f);
        burst(s, 0.f, 0.2f, 16.f, 0.24f);
        slide(s, 700.f, 90.f, 22.f, 15.f, 0.12f, 0.3f);
    }
    {  // Magic: a sweep up, then a long boom.
        auto& s = at(Sfx::Magic) = make(1.3f);
        burst(s, 0.f, 0.05f, 3.2f, 0.34f);
        burst(s, 0.f, 0.5f, 6.f, 0.12f);
        slide(s, 90.f, 1500.f, 3.f, 5.f, 0.12f, 0.4f);
        slide(s, 160.f, 38.f, 5.f, 3.2f, 0.26f, 0.1f);
    }
    {
        auto& s = at(Sfx::Heartbeat) = make(0.5f);
        slide(s, 95.f, 48.f, 26.f, 16.f, 0.42f, 0.f);
        note(s, 0.19f, 55.f, 16.f, 0.32f, 0.2f, 0.f);
    }
    {
        auto& s = at(Sfx::Die) = make(1.2f);
        float ph = 0.f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float t = float(i) / rate;
            ph += kTwoPi * (460.f * std::exp(-t * 1.9f) * (1.f + 0.05f * std::sin(kTwoPi * 8.f * t))) / rate;
            s[i] = (std::sin(ph) + 0.4f * std::sin(3.f * ph)) * std::exp(-t * 2.2f) * std::min(1.f, t * 400.f) * 0.24f;
        }
        burst(s, 0.f, 0.15f, 8.f, 0.16f);
    }
    {  // Exit: footsteps going down.
        auto& s = at(Sfx::Exit) = make(1.f);
        const float notes[6] = {783.99f, 659.25f, 587.33f, 523.25f, 392.f, 329.63f};
        for (int n = 0; n < 6; ++n) note(s, 0.10f * float(n), notes[n], n == 5 ? 4.f : 12.f, 0.11f, 0.35f, 0.15f);
    }
    {
        auto& s = at(Sfx::LevelStart) = make(1.4f);
        const float notes[4] = {196.f, 293.66f, 392.f, 466.16f};
        const float starts[4] = {0.f, 0.16f, 0.32f, 0.48f};
        for (int n = 0; n < 4; ++n) note(s, starts[n], notes[n], n == 3 ? 3.f : 6.f, 0.13f, 0.5f, 0.3f);
        note(s, 0.48f, 233.08f, 3.f, 0.10f, 0.5f, 0.3f);
    }
    {
        auto& s = at(Sfx::GameOver) = make(2.2f);
        const float notes[4] = {392.f, 311.13f, 261.63f, 196.f};
        for (int n = 0; n < 4; ++n) note(s, 0.34f * float(n), notes[n], n == 3 ? 1.5f : 4.f, 0.13f, 0.45f, 0.25f);
    }
    {
        auto& s = at(Sfx::Tick) = make(0.035f);
        note(s, 0.f, 1250.f, 140.f, 0.1f, 0.f, 0.f);
    }
    {
        auto& s = at(Sfx::Select) = make(0.25f);
        note(s, 0.f, 587.33f, 20.f, 0.11f, 0.4f, 0.2f);
        note(s, 0.07f, 880.f, 13.f, 0.11f, 0.4f, 0.2f);
    }
}

}  // namespace glove
