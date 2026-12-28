#include "gfx/art.h"

#include <cstring>

#include "gfx/font.h"

namespace glove::art {
namespace {

constexpr float kPi = 3.14159265f;

const RGBA kSkin = rgb(0xE0AC80);
const RGBA kSteel = rgb(0xC2CCDA);
const RGBA kSteelDark = rgb(0x6A7488);
const RGBA kWood = rgb(0x8A5A30);
const RGBA kBoot = rgb(0x3A2A22);

RGBA light(RGBA c, float t) { return mix(c, RGBA{1.f, 1.f, 1.f, c.a}, t); }
RGBA dark(RGBA c, float t) { return mix(c, RGBA{0.02f, 0.02f, 0.06f, c.a}, t); }

// Lit in the middle and darker at the rim: looks right whichever way it turns.
Radial round(float cx, float cy, float r, RGBA c) { return Radial{cx, cy, r, light(c, 0.28f), dark(c, 0.42f)}; }

uint32_t hash(int x, int y, int salt = 0) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(salt) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float hash01(int x, int y, int salt = 0) { return float(hash(x, y, salt) & 0xFFFFu) / 65535.f; }

// Smooth noise in 0..1.
float soft(float x, float y, int salt) {
    const int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - float(ix), fy = y - float(iy);
    fx = fx * fx * (3.f - 2.f * fx);
    fy = fy * fy * (3.f - 2.f * fy);
    const float a = hash01(ix, iy, salt), b = hash01(ix + 1, iy, salt);
    const float c = hash01(ix, iy + 1, salt), d = hash01(ix + 1, iy + 1, salt);
    return (a + (b - a) * fx) * (1.f - fy) + (c + (d - c) * fx) * fy;
}

uint32_t argb(RGBA c, float k) {
    auto ch = [k](float v) { return uint32_t(std::lround(clamp01(v * k) * 255.f)); };
    return 0xFF000000u | ch(c.r) << 16 | ch(c.g) << 8 | ch(c.b);
}

// Forward swing of the legs and arms for a pose: -1, 0 or 1.
float swing(int pose) {
    static const float s[kWalkFrames] = {0.f, 1.f, 0.f, -1.f};
    return pose < kWalkFrames ? s[pose] : 0.f;
}

void feet(const Pen& p, float s, RGBA c, float apart = 4.f) {
    p.ellipse(1.f + s * 4.5f, -apart, 3.4f, 2.2f, solid(c));
    p.ellipse(1.f - s * 4.5f, apart, 3.4f, 2.2f, solid(c));
}

void arm(const Pen& p, float x, float y, RGBA sleeve, RGBA hand) {
    const float side = y > 0.f ? 1.f : -1.f;
    p.line(-0.5f, side * 7.5f, x, y, 4.f, solid(dark(sleeve, 0.15f)));
    p.circle(x, y, 2.4f, round(x, y, 2.4f, hand));
}

}  // namespace

RGBA heroColor(int h) {
    static const uint32_t c[4] = {0xE04A3C, 0x4C86F0, 0xF0C840, 0x4CC45C};
    return rgb(c[h & 3]);
}

RGBA monsterColor(int kind, int level) {
    static const uint32_t c[4][3] = {{0xA8D8E8, 0xB8A8F0, 0xF0A0B8},   // ghosts
                                     {0x7C9A48, 0xB08040, 0x5878B8},   // grunts
                                     {0xD05030, 0xC83C78, 0x8C48D0},   // demons
                                     {0x2C2838, 0x2C2838, 0x2C2838}};  // reapers
    return rgb(c[kind & 3][std::clamp(level, 1, 3) - 1]);
}

// ---------------------------------------------------------------- heroes

void hero(const Pen& p, int h, int pose) {
    const RGBA col = heroColor(h);
    const bool act = pose == kWalkFrames;
    const float s = swing(pose);
    feet(p, act ? 0.6f : s, kBoot);
    switch (h) {
        case 0: {  // Warrior: bare arms, horned helmet, axe.
            const float hx = act ? 9.f : 5.f + s * 2.f, hy = act ? 5.f : 8.5f;
            arm(p, 5.f - s * 2.f, -8.5f, kSkin, kSteel);
            p.line(hx - 6.f, hy + 1.f, hx + 7.f, hy, 1.8f, solid(kWood));
            p.ellipse(hx + 6.f, hy + 2.5f, 2.8f, 4.2f, HGrad{hx + 3.f, hx + 9.f, kSteelDark, light(kSteel, 0.4f)});
            arm(p, hx, hy, kSkin, kSteel);
            p.ellipse(-0.5f, 0.f, 5.5f, 9.f, round(0.f, 0.f, 9.f, col));
            p.line(-3.f, -6.f, 3.f, 5.f, 1.8f, solid(kWood));
            p.line(1.f, -4.f, 3.5f, -8.f, 1.8f, solid(rgb(0xF0E8D0)));
            p.line(1.f, 4.f, 3.5f, 8.f, 1.8f, solid(rgb(0xF0E8D0)));
            p.circle(1.f, 0.f, 4.8f, round(0.5f, 0.f, 4.8f, kSteel));
            p.ellipse(4.6f, 0.f, 1.5f, 2.8f, solid(kSkin));
            p.line(-3.f, 0.f, 4.f, 0.f, 1.2f, solid(kSteelDark));
            break;
        }
        case 1: {  // Guardian: shield and sword.
            const float hx = act ? 10.f : 5.f + s * 2.f, hy = act ? 4.f : 8.f;
            p.line(hx, hy, hx + 9.f, hy, 2.2f, HGrad{hx, hx + 9.f, kSteel, light(kSteel, 0.7f)});
            p.line(hx + 1.f, hy - 2.5f, hx + 1.f, hy + 2.5f, 1.4f, solid(rgb(0xE8C050)));
            arm(p, hx, hy, col, kSteel);
            p.ellipse(-0.5f, 0.f, 5.5f, 8.6f, round(0.f, 0.f, 9.f, col));
            p.ellipse(5.5f - s, -6.f, 3.f, 6.2f, round(5.f, -6.f, 6.f, rgb(0xD8DEEA)));
            p.ellipse(6.f - s, -6.f, 1.4f, 3.4f, solid(col));
            p.ellipse(-4.f, 0.f, 2.2f, 3.6f, solid(rgb(0xF0D070)));  // a blond plait
            p.circle(1.f, 0.f, 4.6f, round(0.5f, 0.f, 4.6f, rgb(0xE8C050)));
            p.ellipse(4.4f, 0.f, 1.5f, 2.7f, solid(kSkin));
            break;
        }
        case 2: {  // Wizard: wide hat, robe and staff.
            const float hx = act ? 9.f : 6.f + s, hy = act ? 6.f : 8.f;
            p.line(hx - 9.f, hy + 1.f, hx + 6.f, hy, 1.8f, solid(kWood));
            p.circle(hx + 7.f, hy, 2.8f, Radial{hx + 6.5f, hy - 0.5f, 2.8f, rgb(0xFFFFFF), rgb(0x58B8FF)});
            arm(p, 5.f - s, -8.f, col, kSkin);
            arm(p, hx, hy, col, kSteel);
            p.ellipse(-2.f, 0.f, 7.f, 8.f, round(-1.f, 0.f, 9.f, dark(col, 0.12f)));
            p.ellipse(6.f, 0.f, 3.2f, 2.2f, solid(rgb(0xF0F0F0)));  // beard
            p.circle(0.f, 0.f, 6.6f, round(0.f, 0.f, 6.6f, dark(col, 0.05f)));
            p.ring(0.f, 0.f, 4.f, 4.f, 1.2f, solid(rgb(0x9050C0)));
            p.triangle(1.5f, -3.2f, 1.5f, 3.2f, -8.f, 1.f, HGrad{-8.f, 2.f, dark(col, 0.35f), light(col, 0.3f)});
            break;
        }
        default: {  // Archer: hood, bow and quiver.
            const float hx = act ? 9.f : 7.f + s;
            p.fill(hx - 6.f, -11.f, hx + 5.f, 11.f,
                   [=](float x, float y) {
                       return x > hx - 1.5f && inEllipse(x, y, hx - 2.f, 0.f, 5.6f, 10.4f) &&
                              !inEllipse(x, y, hx - 3.2f, 0.f, 5.2f, 10.f);
                   },
                   solid(kWood));
            p.line(hx - 1.5f, -9.f, act ? hx - 1.5f : hx - 5.f, 0.f, 0.8f, solid(rgb(0xE8E4D8)));
            p.line(hx - 1.5f, 9.f, act ? hx - 1.5f : hx - 5.f, 0.f, 0.8f, solid(rgb(0xE8E4D8)));
            arm(p, hx + 1.f, -1.5f, col, kSkin);
            arm(p, act ? 0.f : 4.f - s, 6.5f, col, kSteel);
            p.ellipse(-0.5f, 0.f, 5.f, 7.6f, round(0.f, 0.f, 8.f, col));
            p.line(-6.f, -4.f, -1.f, 4.f, 3.2f, solid(kWood));
            for (int k = -1; k <= 1; ++k) p.circle(-6.f + float(k) * 0.8f, -4.5f + float(k) * 1.4f, 1.f, solid(rgb(0xF4F0E4)));
            p.circle(1.f, 0.f, 4.7f, round(0.5f, 0.f, 4.7f, dark(col, 0.25f)));
            p.ellipse(4.f, 0.f, 1.7f, 2.7f, solid(kSkin));
            break;
        }
    }
}

// ---------------------------------------------------------------- monsters

void monster(const Pen& p, int kind, int level, int pose) {
    const RGBA col = monsterColor(kind, level);
    const float s = swing(pose);
    const bool act = pose == kWalkFrames;
    switch (kind) {
        case 0: {  // Ghost: a sheet with a ragged hem.
            const float drift = s * 0.9f;
            p.fill(-13.f, -9.f, 9.f, 9.f,
                   [=](float x, float y) {
                       if (x > 0.f) return inEllipse(x, y, 0.f, 0.f, 8.4f, 8.2f);
                       const float hem = -9.5f + 2.2f * std::sin(y * 1.25f + drift * 1.6f);  // the ragged edge
                       return x > hem && std::fabs(y - drift * x * 0.12f) < 8.2f + x * 0.16f;
                   },
                   [=](float x, float y) {
                       const RGBA c = mix(light(col, 0.7f), dark(col, 0.45f), clamp01((3.f - x) / 13.f));
                       return mix(c, dark(col, 0.35f), clamp01((std::fabs(y) - 5.f) / 6.f));
                   });
            p.line(-7.f, -2.6f, -1.f, -2.2f, 0.8f, solid(dark(col, 0.4f)));  // folds
            p.line(-7.f, 2.6f, -1.f, 2.2f, 0.8f, solid(dark(col, 0.4f)));
            p.ellipse(4.2f, -2.8f, 2.3f, 1.7f, solid(rgb(0x181428)));
            p.ellipse(4.2f, 2.8f, 2.3f, 1.7f, solid(rgb(0x181428)));
            p.ellipse(7.2f, 0.f, 0.9f, 1.5f, solid(rgb(0x181428)));
            break;
        }
        case 1: {  // Grunt: broad, tusked, with a club.
            const float hx = act ? 9.f : 5.f + s * 2.5f, hy = act ? 4.f : 8.5f;
            const RGBA skin = mix(col, rgb(0x90A860), 0.35f);
            feet(p, s, dark(skin, 0.5f), 4.5f);
            p.line(hx, hy, hx + 7.f, hy - 1.f, 3.f, solid(dark(kWood, 0.2f)));
            p.circle(hx + 7.f, hy - 1.f, 2.8f, round(hx + 7.f, hy - 1.f, 2.8f, kWood));
            arm(p, 5.f - s * 2.5f, -8.5f, skin, skin);
            arm(p, hx, hy, skin, skin);
            p.ellipse(-1.f, 0.f, 6.f, 9.4f, round(-0.5f, 0.f, 9.4f, col));
            p.line(-6.f, 0.f, 3.f, 0.f, 1.6f, solid(dark(col, 0.5f)));
            p.ellipse(2.f, 0.f, 4.8f, 5.f, round(2.f, 0.f, 5.f, skin));
            p.ellipse(4.2f, -2.2f, 1.2f, 1.2f, solid(rgb(0xFFE060)));
            p.ellipse(4.2f, 2.2f, 1.2f, 1.2f, solid(rgb(0xFFE060)));
            p.line(6.f, -1.8f, 7.6f, -2.4f, 1.2f, solid(rgb(0xF4F0E0)));
            p.line(6.f, 1.8f, 7.6f, 2.4f, 1.2f, solid(rgb(0xF4F0E0)));
            break;
        }
        case 2: {  // Demon: wings, horns and a hot mouth.
            const float flap = s * 2.f;
            p.triangle(-1.f, -4.f, -9.f, -13.f - flap * 0.5f, -7.f, -3.f, HGrad{-9.f, 0.f, dark(col, 0.55f), dark(col, 0.2f)});
            p.triangle(-1.f, 4.f, -9.f, 13.f + flap * 0.5f, -7.f, 3.f, HGrad{-9.f, 0.f, dark(col, 0.55f), dark(col, 0.2f)});
            p.line(-5.f, 0.f, -12.f, s * 3.f, 1.6f, solid(dark(col, 0.3f)));
            feet(p, s, dark(col, 0.5f), 3.6f);
            arm(p, 6.f - s * 2.f, -7.f, col, dark(col, 0.1f));
            arm(p, 6.f + s * 2.f, 7.f, col, dark(col, 0.1f));
            p.ellipse(-1.f, 0.f, 5.8f, 7.2f, round(-0.5f, 0.f, 7.6f, col));
            p.circle(2.2f, 0.f, 4.6f, round(1.8f, 0.f, 4.8f, light(col, 0.08f)));
            p.triangle(2.f, -3.f, 4.5f, -2.8f, 7.f, -7.f, solid(rgb(0xF0E4C8)));
            p.triangle(2.f, 3.f, 4.5f, 2.8f, 7.f, 7.f, solid(rgb(0xF0E4C8)));
            p.circle(4.4f, -1.8f, 1.1f, solid(rgb(0xFFF080)));
            p.circle(4.4f, 1.8f, 1.1f, solid(rgb(0xFFF080)));
            if (act) p.circle(7.f, 0.f, 2.4f, Radial{7.f, 0.f, 2.4f, rgb(0xFFFFC0), rgb(0xFF8020)});
            break;
        }
        default: {  // Reaper: an empty hood and a scythe.
            p.line(-5.f, 9.f, 10.f, 7.f, 1.6f, solid(dark(kWood, 0.3f)));
            p.fill(4.f, -8.f, 15.f, 9.f,
                   [](float x, float y) { return inEllipse(x, y, 7.f, 1.f, 7.f, 8.f) && !inEllipse(x, y, 4.6f, 0.f, 7.f, 8.f) && x > 7.f; },
                   solid(light(kSteel, 0.4f)));
            for (int k = -1; k <= 1; ++k)
                p.line(-3.f, float(k) * 4.5f, -11.f, float(k) * 5.f + s * 1.5f, 5.f, solid(dark(col, 0.2f)));
            arm(p, 6.f, 7.6f, col, rgb(0xE8E4D4));
            p.ellipse(-1.f, 0.f, 7.f, 9.f, round(-1.f, 0.f, 9.5f, light(col, 0.12f)));
            p.circle(2.f, 0.f, 5.6f, round(1.f, 0.f, 6.f, light(col, 0.2f)));
            p.ellipse(4.f, 0.f, 3.2f, 3.8f, solid(rgb(0x06040C)));
            p.circle(5.f, -1.6f, 1.f, solid(rgb(0xFF3830)));
            p.circle(5.f, 1.6f, 1.f, solid(rgb(0xFF3830)));
            break;
        }
    }
}

void heroShot(const Pen& p, int h) {
    switch (h) {
        case 0:  // axe
            p.line(-6.f, 0.f, 5.f, 0.f, 1.8f, solid(kWood));
            p.ellipse(4.f, 2.6f, 2.8f, 3.8f, HGrad{1.f, 7.f, kSteelDark, light(kSteel, 0.5f)});
            p.ellipse(4.f, -2.6f, 2.8f, 3.8f, HGrad{1.f, 7.f, kSteelDark, light(kSteel, 0.5f)});
            break;
        case 1:  // sword
            p.line(-3.f, 0.f, 8.f, 0.f, 2.4f, HGrad{-3.f, 8.f, kSteel, light(kSteel, 0.8f)});
            p.line(-3.f, -3.f, -3.f, 3.f, 1.6f, solid(rgb(0xE8C050)));
            p.line(-7.f, 0.f, -4.f, 0.f, 1.8f, solid(kWood));
            break;
        case 2:  // a ball of blue fire
            p.ellipse(-3.f, 0.f, 6.f, 2.6f, solid(rgb(0x3888FF, 0.55f)));
            p.circle(1.f, 0.f, 4.2f, Radial{1.5f, 0.f, 4.2f, rgb(0xFFFFFF), rgb(0x48A8FF)});
            break;
        default:  // arrow
            p.line(-7.f, 0.f, 6.f, 0.f, 1.4f, solid(rgb(0xD8B080)));
            p.triangle(8.5f, 0.f, 4.f, -2.6f, 4.f, 2.6f, solid(light(kSteel, 0.3f)));
            p.triangle(-9.f, -2.6f, -4.f, 0.f, -7.f, 0.f, solid(rgb(0xF4F0E4)));
            p.triangle(-9.f, 2.6f, -4.f, 0.f, -7.f, 0.f, solid(rgb(0xF4F0E4)));
            break;
    }
}

void fireball(const Pen& p) {
    p.ellipse(-4.f, 0.f, 6.f, 2.8f, solid(rgb(0xE04010, 0.6f)));
    p.circle(0.f, 0.f, 4.4f, Radial{0.5f, 0.f, 4.4f, rgb(0xFFFFC8), rgb(0xFF7018)});
}

// ---------------------------------------------------------------- things

void generator(const Pen& p, int kind, int level) {
    const RGBA col = monsterColor(kind, level);
    const RGBA bone = rgb(0xE8E0C8);
    switch (kind) {
        case 0: {  // A heap of bones: the bigger it is, the more it takes.
            p.ellipse(12.f, 14.f, 11.f, 8.5f, Radial{12.f, 12.f, 11.f, rgb(0x5A5048), rgb(0x282230)});
            const float bones[6][4] = {{3.f, 17.f, 12.f, 20.f}, {21.f, 17.f, 12.f, 21.f}, {4.f, 12.f, 11.f, 18.f},
                                       {20.f, 11.f, 13.f, 18.f}, {6.f, 8.f, 9.f, 15.f},   {18.f, 7.f, 15.f, 15.f}};
            for (int k = 0; k < level * 2; ++k) {
                const float* b = bones[k];
                p.line(b[0], b[1], b[2], b[3], 2.f, solid(dark(bone, 0.12f)));
                p.circle(b[0], b[1], 1.7f, solid(bone));
                p.circle(b[2], b[3], 1.7f, solid(bone));
            }
            p.ellipse(12.f, 10.f, 5.6f, 5.2f, Radial{11.f, 8.f, 7.f, light(bone, 0.5f), dark(bone, 0.25f)});
            p.rect(9.5f, 13.f, 14.5f, 16.5f, solid(dark(bone, 0.1f)));
            p.circle(9.8f, 10.5f, 1.7f, solid(dark(col, 0.1f)));
            p.circle(14.2f, 10.5f, 1.7f, solid(dark(col, 0.1f)));
            p.rect(11.6f, 13.6f, 12.4f, 16.5f, solid(rgb(0x302838)));
            break;
        }
        case 1: {  // A hut of logs with a dark doorway; a banner per level.
            p.roundRect(1.5f, 4.f, 22.5f, 23.f, 2.f, VGrad{4.f, 23.f, light(kWood, 0.1f), dark(kWood, 0.45f)});
            for (int k = 1; k < 5; ++k) p.rect(2.f, 4.f + float(k) * 3.8f, 22.f, 4.8f + float(k) * 3.8f, solid(dark(kWood, 0.6f)));
            p.triangle(0.f, 10.f, 24.f, 10.f, 12.f, 0.f, VGrad{0.f, 10.f, light(col, 0.15f), dark(col, 0.35f)});
            p.rect(0.5f, 9.f, 23.5f, 10.6f, solid(dark(col, 0.55f)));
            p.roundRect(8.f, 12.f, 16.f, 23.5f, 2.f, VGrad{12.f, 23.f, rgb(0x0C0810), rgb(0x38241C)});
            p.circle(10.4f, 16.f, 0.9f, solid(rgb(0xFFE060)));
            p.circle(13.6f, 16.f, 0.9f, solid(rgb(0xFFE060)));
            for (int k = 0; k < level; ++k) p.circle(7.f + float(k) * 5.f, 7.4f, 1.3f, solid(rgb(0xFFE890)));
            break;
        }
        default: {  // A pit of fire in a ring of stones.
            p.circle(12.f, 12.f, 11.5f, Radial{12.f, 12.f, 11.5f, rgb(0x70667A), rgb(0x3A3444)});
            for (int k = 0; k < 10; ++k) {
                const float a = float(k) * kPi / 5.f;
                const float x = 12.f + std::cos(a) * 9.6f, y = 12.f + std::sin(a) * 9.6f;
                p.circle(x, y, 2.7f, round(x - 0.5f, y - 0.5f, 3.f, rgb(0x8A8094)));
            }
            const float r = 4.6f + float(level) * 1.1f;
            p.circle(12.f, 12.f, r, Radial{12.f, 12.f, r, rgb(0xFFF8B0), col});
            for (int k = 0; k < 5; ++k) {
                const float a = float(k) * 1.257f + 0.4f;
                p.triangle(12.f + std::cos(a - 0.4f) * r * 0.5f, 12.f + std::sin(a - 0.4f) * r * 0.5f,
                           12.f + std::cos(a + 0.4f) * r * 0.5f, 12.f + std::sin(a + 0.4f) * r * 0.5f,
                           12.f + std::cos(a) * r * 1.1f, 12.f + std::sin(a) * r * 1.1f, solid(rgb(0xFFD050)));
            }
            break;
        }
    }
}

void key(const Pen& p) {
    const RGBA gold = rgb(0xF4C838);
    p.ring(7.5f, 12.f, 3.6f, 3.6f, 2.4f, VGrad{7.f, 17.f, light(gold, 0.45f), dark(gold, 0.3f)});
    p.line(11.5f, 12.f, 20.f, 12.f, 2.2f, VGrad{11.f, 13.5f, light(gold, 0.4f), dark(gold, 0.25f)});
    p.rect(16.f, 12.f, 17.6f, 16.f, solid(dark(gold, 0.15f)));
    p.rect(19.f, 12.f, 20.8f, 16.8f, solid(dark(gold, 0.15f)));
}

void potion(const Pen& p) {
    const RGBA glass = rgb(0x4898FF);
    p.circle(12.f, 14.5f, 6.4f, Radial{10.f, 12.f, 9.f, light(glass, 0.7f), dark(glass, 0.35f)});
    p.rect(10.f, 4.8f, 14.f, 9.5f, HGrad{10.f, 14.f, light(glass, 0.6f), dark(glass, 0.2f)});
    p.roundRect(9.f, 2.8f, 15.f, 5.6f, 1.f, solid(kWood));
    p.ellipse(9.5f, 12.4f, 1.4f, 2.2f, solid(rgb(0xFFFFFF, 0.85f)));
    p.circle(14.f, 16.5f, 1.f, solid(rgb(0xC8F0FF, 0.8f)));
}

void treasure(const Pen& p) {
    const RGBA gold = rgb(0xFFD040), box = rgb(0x9A5A28);
    p.roundRect(3.f, 11.f, 21.f, 21.f, 1.5f, VGrad{11.f, 21.f, light(box, 0.12f), dark(box, 0.35f)});
    p.roundRect(3.f, 3.f, 21.f, 9.f, 2.5f, VGrad{3.f, 9.f, light(box, 0.05f), dark(box, 0.5f)});
    for (int k = 0; k < 6; ++k) {
        const float x = 5.5f + float(k) * 2.6f, y = 10.f + (k % 2 ? 1.2f : 0.f);
        p.circle(x, y, 2.1f, Radial{x - 0.6f, y - 0.6f, 2.6f, light(gold, 0.7f), dark(gold, 0.15f)});
    }
    p.rect(3.f, 14.4f, 21.f, 15.8f, solid(rgb(0xC89838)));
    p.roundRect(10.4f, 13.2f, 13.6f, 17.4f, 0.8f, solid(light(gold, 0.3f)));
    p.rect(11.6f, 14.8f, 12.4f, 16.6f, solid(rgb(0x382010)));
}

void food(const Pen& p, int which) {
    p.ellipse(12.f, 14.f, 10.5f, 7.5f, Radial{11.f, 12.f, 11.f, rgb(0xFFFFFF), rgb(0x9CA4B8)});
    p.ellipse(12.f, 13.6f, 7.8f, 5.2f, solid(rgb(0xC8CEDC)));
    if (which == 0) {  // a leg of meat
        p.line(14.f, 11.f, 19.5f, 7.f, 2.2f, solid(rgb(0xF4ECD8)));
        p.circle(19.6f, 6.4f, 1.6f, solid(rgb(0xF4ECD8)));
        p.ellipse(10.5f, 12.5f, 5.8f, 4.4f, Radial{9.f, 11.f, 7.f, rgb(0xE89858), rgb(0x8C3C1C)}, -0.5f);
    } else if (which == 1) {  // cheese and an apple
        p.triangle(5.f, 14.f, 15.f, 15.f, 13.f, 8.f, VGrad{8.f, 15.f, rgb(0xFFE878), rgb(0xE0A030)});
        p.circle(10.f, 13.f, 0.9f, solid(rgb(0xC08820)));
        p.circle(12.6f, 11.6f, 0.8f, solid(rgb(0xC08820)));
        p.circle(16.5f, 12.5f, 3.f, Radial{15.6f, 11.5f, 4.f, rgb(0xFF9080), rgb(0xB01C24)});
        p.line(16.6f, 9.8f, 17.4f, 8.f, 1.f, solid(kWood));
    } else {  // a loaf
        p.ellipse(12.f, 11.8f, 7.4f, 4.4f, Radial{10.f, 10.f, 9.f, rgb(0xF4C880), rgb(0x9C5C24)});
        for (int k = -1; k <= 1; ++k)
            p.line(11.f + float(k) * 3.6f, 9.6f, 13.f + float(k) * 3.6f, 12.6f, 1.1f, solid(rgb(0xFFE8B8)));
    }
}

void door(const Pen& p, int joins) {
    const bool upright = (joins & (2 | 8)) && !(joins & (1 | 4));
    // Drawn lying east-west; an upright one is the same turned round.
    const Pen q = upright ? p.sub(24.f, 0.f, 1.f, kPi * 0.5f) : p;
    q.rect(0.f, 17.f, 24.f, 20.f, solid(rgb(0x000000, 0.35f)));
    q.rect(0.f, 6.f, 24.f, 18.f, VGrad{6.f, 18.f, rgb(0xB87838), rgb(0x6C3E1C)});
    for (int k = 1; k < 4; ++k) q.rect(float(k) * 6.f - 0.5f, 6.f, float(k) * 6.f + 0.5f, 18.f, solid(rgb(0x4A2A14)));
    q.rect(0.f, 7.4f, 24.f, 9.2f, solid(kSteelDark));
    q.rect(0.f, 14.6f, 24.f, 16.4f, solid(kSteelDark));
    for (int k = 0; k < 4; ++k) {
        q.circle(3.f + float(k) * 6.f, 8.3f, 0.8f, solid(kSteel));
        q.circle(3.f + float(k) * 6.f, 15.5f, 0.8f, solid(kSteel));
    }
    q.circle(12.f, 12.f, 3.2f, Radial{11.f, 11.f, 4.f, rgb(0xFFE890), rgb(0xB07C18)});
    q.circle(12.f, 11.4f, 1.1f, solid(rgb(0x20140C)));
    q.rect(11.5f, 11.5f, 12.5f, 14.f, solid(rgb(0x20140C)));
}

void glow(const Pen& p) {
    p.fill(0.f, 0.f, 1.f, 1.f, [](float, float) { return true; },
           [](float x, float y) {
               const float d = std::hypot(x - 0.5f, y - 0.5f) * 2.f;
               const float a = clamp01(1.f - d);
               return RGBA{1.f, 1.f, 1.f, a * a};
           });
}

void shadow(const Pen& p) {
    p.fill(0.f, 0.f, 1.f, 1.f, [](float, float) { return true; },
           [](float x, float y) {
               const float d = std::hypot(x - 0.5f, y - 0.5f) * 2.f;
               return RGBA{0.f, 0.f, 0.f, 0.5f * clamp01((1.f - d) * 2.2f)};
           });
}

void panel(const Pen& p) {
    p.roundRect(0.f, 0.f, 24.f, 24.f, 4.f, solid(rgb(0x7C88A4)));
    p.roundRect(1.f, 1.f, 23.f, 23.f, 3.f, solid(rgb(0x1A1C2C)));
    p.roundRect(2.f, 2.f, 22.f, 22.f, 2.f, VGrad{2.f, 22.f, rgb(0x343A54), rgb(0x20243A)});
}

// ---------------------------------------------------------------- the dungeon

namespace {

struct Stone {
    uint32_t floor, wall, face, exit;
};
const Stone kStones[kThemeCount] = {
    {0x5A5C6C, 0x8A90A8, 0x4A4E66, 0x60C8FF},  // slate
    {0x6E6048, 0xB09468, 0x64502E, 0xFFD070},  // sandstone
    {0x4C5C50, 0x7A987C, 0x3C5444, 0x80FFB0},  // mossy
    {0x604C50, 0xA47070, 0x5A3238, 0xFF9080},  // red brick
};

}  // namespace

void dungeon(uint32_t* px, int cols, int rows, const uint8_t* cells, int theme) {
    constexpr int T = kTilePx, kFace = 9;  // walls show this much of their near side
    const Stone& st = kStones[theme % kThemeCount];
    const RGBA floorC = rgb(st.floor), wallC = rgb(st.wall), faceC = rgb(st.face), exitC = rgb(st.exit);
    auto cell = [&](int c, int r) -> int {
        return c < 0 || r < 0 || c >= cols || r >= rows ? int(kWallCell) : int(cells[size_t(r) * size_t(cols) + size_t(c)]);
    };
    auto wall = [&](int c, int r) { return cell(c, r) == kWallCell; };
    const int W = cols * T;
    for (int gy = 0; gy < rows * T; ++gy)
        for (int gx = 0; gx < W; ++gx) {
            const int c = gx / T, r = gy / T, x = gx % T, y = gy % T;
            const float grain = 0.94f + 0.12f * hash01(gx, gy) + 0.10f * (soft(float(gx) / 19.f, float(gy) / 19.f, theme) - 0.5f);
            uint32_t& out = px[size_t(gy) * size_t(W) + size_t(gx)];
            if (wall(c, r)) {
                const bool below = !wall(c, r + 1);
                if (below && y >= T - kFace) {  // the near side, in courses of brick
                    const int fy = y - (T - kFace), course = fy / 4;
                    const int bx = gx + (course % 2) * 4;
                    const bool mortar = fy % 4 == 3 || bx % 8 == 0;
                    const float k = (0.85f + 0.3f * hash01(bx / 8, r * 4 + course, 7)) * (1.05f - 0.05f * float(fy));
                    out = argb(faceC, (mortar ? 0.62f : k) * grain);
                    continue;
                }
                // The top: big blocks with worn seams and a lit edge.
                const int row = gy / 12, bx = gx + (row % 2) * 12;
                const bool seam = gy % 12 == 0 || bx % 24 == 0;
                float k = 0.90f + 0.16f * hash01(bx / 24, row, 3);
                if (seam) k *= 0.80f;
                const int bottom = below ? T - kFace - 1 : T - 1;
                if (!wall(c, r - 1) && y < 2) k *= y == 0 ? 1.30f : 1.12f;
                if (!wall(c - 1, r) && x < 2) k *= x == 0 ? 1.25f : 1.10f;
                if (!wall(c + 1, r) && x >= T - 2) k *= x == T - 1 ? 0.62f : 0.82f;
                if (below && y >= bottom - 1) k *= y == bottom ? 1.28f : 1.08f;
                out = argb(wallC, k * grain);
                continue;
            }
            // Light comes from the top left: walls throw a shadow the other way.
            float shade = 1.f;
            for (int d = 1; d <= 7; ++d)
                if (wall((gx - d + T) / T - 1, (gy - d + T) / T - 1)) {
                    shade = 0.48f + 0.05f * float(d);
                    break;
                }
            if (cell(c, r) == kExitCell) {  // a stair going down across the whole block of exits
                int c0 = c, c1 = c, r0 = r, r1 = r;
                while (cell(c0 - 1, r) == kExitCell) --c0;
                while (cell(c1 + 1, r) == kExitCell) ++c1;
                while (cell(c, r0 - 1) == kExitCell) --r0;
                while (cell(c, r1 + 1) == kExitCell) ++r1;
                const int w = (c1 - c0 + 1) * T, h = (r1 - r0 + 1) * T, ex = gx - c0 * T, ey = gy - r0 * T;
                const int rim = std::min({ex, ey, w - 1 - ex, h - 1 - ey});
                if (rim < 2) {
                    out = argb(exitC, rim == 0 ? 0.95f : 0.6f);
                } else {
                    const float v = float(ey) / float(h) * 6.f;
                    const float step = std::floor(v), within = v - step;
                    const float k = (1.f - step * 0.15f) * (within < 0.16f ? 1.35f : 1.f - 0.25f * within);
                    out = argb(mix(floorC, exitC, 0.45f), k * grain);
                }
                continue;
            }
            // Flagstones, cut differently from tile to tile.
            const uint32_t cut = hash(c, r, 11) % 6;
            const int sx = cut == 1 || cut == 3 ? 12 : T, sy = cut == 2 || cut == 3 ? 12 : T;
            const bool seam = x % sx == 0 || y % sy == 0;
            const bool lip = x % sx == 1 || y % sy == 1;
            float k = 0.90f + 0.16f * hash01(gx / sx * 3 + c, gy / sy * 5 + r, 5);
            if (seam) k *= 0.66f;
            else if (lip) k *= 1.09f;
            const uint32_t crack = hash(c, r, 23);
            if ((crack >> 8) % 17 == 0) {  // here and there a crack, each one different
                const int along = crack & 1 ? x : y, across = crack & 1 ? y : x;
                const int from = 2 + int(crack >> 4 & 7), to = from + 7 + int(crack >> 12 & 7);
                const float line = 12.f + (soft(float(along) / 3.5f, float(c * 31 + r), 24) - 0.5f) * 11.f +
                                   float(along - 12) * (hash01(c, r, 25) - 0.5f) * 1.4f;
                if (along >= from && along < std::min(to, 23) && std::fabs(float(across) - line) < 0.8f) k *= 0.66f;
            }
            out = argb(floorC, k * grain * shade);
        }
}

void slab(uint32_t* px, int w, int h) {
    const RGBA c = rgb(0x2A2C3C);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float k = 0.90f + 0.12f * hash01(x, y, 40) + 0.35f * (soft(float(x) / 23.f, float(y) / 23.f, 41) - 0.5f);
            if (x < 3) k *= x == 0 ? 0.3f : (x == 1 ? 2.3f : 1.4f);
            if (y % 120 == 0) k *= 0.7f;
            px[size_t(y) * size_t(w) + size_t(x)] = argb(c, k);
        }
}

// ---------------------------------------------------------------- lettering

void logo(const Pen& p, const char* text) {
    const RGBA top = rgb(0xF4F8FF), mid = rgb(0x8C9AB4), low = rgb(0x3C4660), glint = rgb(0xD4E0F4);
    const int n = int(std::strlen(text));
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < n; ++i) {
            const char* const* rows = font::glyph(text[i]);
            if (!rows) continue;
            for (int y = 0; y < font::kGlyphH; ++y)
                for (int x = 0; x < font::kGlyphW; ++x) {
                    if (rows[y][x] != '#') continue;
                    const float ux = float(i * font::kAdvance + x), uy = float(y);
                    if (pass == 0) {
                        p.rect(ux + 0.35f, uy + 0.45f, ux + 1.4f, uy + 1.5f, solid(rgb(0x08080F, 0.85f)));
                        continue;
                    }
                    // Polished plate: bright sky above, dark horizon, light again below.
                    p.rect(ux, uy, ux + 1.02f, uy + 1.02f, [=](float, float v) {
                        const float t = v / 7.f;
                        if (t < 0.5f) return mix(top, mid, t * 2.f);
                        return mix(low, glint, (t - 0.5f) * 2.f);
                    });
                    if (hash(i * 7 + x, y, 9) % 9 == 0) p.circle(ux + 0.5f, uy + 0.5f, 0.2f, solid(rgb(0x20263A, 0.8f)));
                }
        }
}

void icon(const Pen& p, bool background) {
    if (background) {
        p.roundRect(0.02f, 0.02f, 0.98f, 0.98f, 0.18f, solid(rgb(0x1C1018)));
        p.roundRect(0.05f, 0.05f, 0.95f, 0.95f, 0.15f, Radial{0.5f, 0.4f, 0.75f, rgb(0xC83C34), rgb(0x4C1420)});
    }
    const RGBA hi = rgb(0xF0F4FC), lo = rgb(0x5C6880), edge = rgb(0x1C2030);
    auto plate = [&](float x0, float y0, float x1, float y1, float r) {
        p.roundRect(x0 - 0.018f, y0 - 0.018f, x1 + 0.018f, y1 + 0.018f, r + 0.018f, solid(edge));
        p.roundRect(x0, y0, x1, y1, r, VGrad{y0, y1, hi, lo});
    };
    // A raised fist: cuff, back of the hand, four fingers and the thumb.
    plate(0.30f, 0.70f, 0.72f, 0.88f, 0.03f);
    plate(0.27f, 0.42f, 0.75f, 0.70f, 0.07f);
    for (int k = 0; k < 4; ++k) {
        const float x = 0.255f + float(k) * 0.128f, top = k == 0 || k == 3 ? 0.20f : 0.16f;
        plate(x, top, x + 0.112f, 0.34f, 0.04f);
        plate(x, 0.335f, x + 0.112f, 0.46f, 0.03f);
    }
    plate(0.20f, 0.47f, 0.52f, 0.59f, 0.055f);
    for (int k = 0; k < 3; ++k) {
        const float x = 0.38f + float(k) * 0.13f;
        p.circle(x, 0.79f, 0.028f, solid(rgb(0xF4C838)));
    }
}

}  // namespace glove::art
