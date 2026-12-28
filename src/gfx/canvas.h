#pragma once

// A tiny anti-aliased software rasterizer. All game art (heroes, monsters,
// things to pick up, the logo, the app icon) is drawn procedurally with it at
// the size it is shown, so the game ships with no image files.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace glove {

struct RGBA {
    float r, g, b, a;
};

inline RGBA rgb(uint32_t hex, float alpha = 1.f) {
    return RGBA{float((hex >> 16) & 255) / 255.f, float((hex >> 8) & 255) / 255.f, float(hex & 255) / 255.f, alpha};
}

inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

inline RGBA mix(RGBA a, RGBA b, float t) {
    return RGBA{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

class Canvas {
public:
    Canvas(int w, int h) : w_(w), h_(h), px_(size_t(w) * size_t(h), RGBA{0, 0, 0, 0}) {}

    int width() const { return w_; }
    int height() const { return h_; }

    // Source-over blend of a straight-alpha colour with partial coverage.
    void blend(int x, int y, const RGBA& c, float coverage) {
        const float a = c.a * coverage;
        if (a <= 0.f) return;
        RGBA& d = px_[size_t(y) * size_t(w_) + size_t(x)];
        const float ia = 1.f - a;
        d.r = c.r * a + d.r * ia;
        d.g = c.g * a + d.g * ia;
        d.b = c.b * a + d.b * ia;
        d.a = a + d.a * ia;
    }

    // Puts a one-pixel line of this colour around everything drawn so far, which
    // keeps small sprites readable on a busy floor.
    void outline(const RGBA& c);

    // Straight-alpha RGBA bytes (R, G, B, A order in memory).
    std::vector<uint8_t> toRGBA8() const;

private:
    int w_, h_;
    std::vector<RGBA> px_;  // premultiplied
};

// Shape tests in unit space.
inline bool inCircle(float x, float y, float cx, float cy, float r) {
    const float dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
}

inline bool inEllipse(float x, float y, float cx, float cy, float rx, float ry, float rot = 0.f) {
    float dx = x - cx, dy = y - cy;
    if (rot != 0.f) {
        const float c = std::cos(rot), s = std::sin(rot);
        const float tx = dx * c + dy * s;
        dy = -dx * s + dy * c;
        dx = tx;
    }
    dx /= rx;
    dy /= ry;
    return dx * dx + dy * dy <= 1.f;
}

inline bool inRoundRect(float x, float y, float x0, float y0, float x1, float y1, float r) {
    if (x < x0 || x > x1 || y < y0 || y > y1) return false;
    const float cx = std::clamp(x, x0 + r, x1 - r);
    const float cy = std::clamp(y, y0 + r, y1 - r);
    return inCircle(x, y, cx, cy, r);
}

// Paints: colour as a function of unit-space position.
struct Solid {
    RGBA c;
    RGBA operator()(float, float) const { return c; }
};
struct VGrad {
    float y0, y1;
    RGBA a, b;
    RGBA operator()(float, float y) const { return mix(a, b, clamp01((y - y0) / (y1 - y0))); }
};
struct HGrad {
    float x0, x1;
    RGBA a, b;
    RGBA operator()(float x, float) const { return mix(a, b, clamp01((x - x0) / (x1 - x0))); }
};
struct Radial {
    float cx, cy, r;
    RGBA a, b;
    RGBA operator()(float x, float y) const {
        const float dx = x - cx, dy = y - cy;
        return mix(a, b, clamp01(std::sqrt(dx * dx + dy * dy) / r));
    }
};
inline Solid solid(RGBA c) { return Solid{c}; }

// Draws into a canvas through a coordinate system of its own:
//   pixel = origin + turn(unit) * scale
// A Pen made with Pen(canvas) maps the unit square onto the whole canvas.
class Pen {
public:
    explicit Pen(Canvas& c) : Pen(c, 0.f, 0.f, float(c.width())) {}
    Pen(Canvas& c, float ox, float oy, float scale, float angle = 0.f)
        : c_(&c), ox_(ox), oy_(oy), s_(scale), cos_(std::cos(angle)), sin_(std::sin(angle)), angle_(angle) {}

    // A pen with its origin at (x, y) in this pen's space, scaled and turned.
    Pen sub(float x, float y, float scale, float angle = 0.f) const {
        return Pen(*c_, ox_ + (x * cos_ - y * sin_) * s_, oy_ + (x * sin_ + y * cos_) * s_, s_ * scale, angle_ + angle);
    }

    // Fills every pixel of the box (given in this pen's space) whose 4x4
    // subsamples satisfy `inside`, weighted by coverage.
    template <class Inside, class Paint>
    void fill(float ux0, float uy0, float ux1, float uy1, Inside inside, Paint paint) const {
        constexpr int ss = 4;
        float px0 = 1e9f, py0 = 1e9f, px1 = -1e9f, py1 = -1e9f;
        for (int k = 0; k < 4; ++k) {
            const float ux = k & 1 ? ux1 : ux0, uy = k & 2 ? uy1 : uy0;
            const float px = ox_ + (ux * cos_ - uy * sin_) * s_, py = oy_ + (ux * sin_ + uy * cos_) * s_;
            px0 = std::min(px0, px);
            px1 = std::max(px1, px);
            py0 = std::min(py0, py);
            py1 = std::max(py1, py);
        }
        const int x0 = std::max(0, int(std::floor(px0))), y0 = std::max(0, int(std::floor(py0)));
        const int x1 = std::min(c_->width(), int(std::ceil(px1))), y1 = std::min(c_->height(), int(std::ceil(py1)));
        const float inv = 1.f / s_;
        auto toUnit = [&](float px, float py, float& ux, float& uy) {
            const float dx = (px - ox_) * inv, dy = (py - oy_) * inv;
            ux = dx * cos_ + dy * sin_;
            uy = -dx * sin_ + dy * cos_;
        };
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                int n = 0;
                float ux = 0.f, uy = 0.f;
                for (int sy = 0; sy < ss; ++sy)
                    for (int sx = 0; sx < ss; ++sx) {
                        toUnit(float(x) + (float(sx) + 0.5f) / ss, float(y) + (float(sy) + 0.5f) / ss, ux, uy);
                        if (inside(ux, uy)) ++n;
                    }
                if (!n) continue;
                toUnit(float(x) + 0.5f, float(y) + 0.5f, ux, uy);
                c_->blend(x, y, paint(ux, uy), float(n) / float(ss * ss));
            }
        }
    }

    template <class Paint>
    void rect(float x0, float y0, float x1, float y1, Paint p) const {
        fill(x0, y0, x1, y1, [=](float x, float y) { return x >= x0 && x < x1 && y >= y0 && y < y1; }, p);
    }
    template <class Paint>
    void circle(float cx, float cy, float r, Paint p) const {
        fill(cx - r, cy - r, cx + r, cy + r, [=](float x, float y) { return inCircle(x, y, cx, cy, r); }, p);
    }
    template <class Paint>
    void ellipse(float cx, float cy, float rx, float ry, Paint p, float rot = 0.f) const {
        const float m = std::max(rx, ry);
        fill(cx - m, cy - m, cx + m, cy + m, [=](float x, float y) { return inEllipse(x, y, cx, cy, rx, ry, rot); }, p);
    }
    template <class Paint>
    void ring(float cx, float cy, float rx, float ry, float thick, Paint p) const {
        fill(cx - rx - thick, cy - ry - thick, cx + rx + thick, cy + ry + thick,
             [=](float x, float y) {
                 return inEllipse(x, y, cx, cy, rx + thick * 0.5f, ry + thick * 0.5f) &&
                        !inEllipse(x, y, cx, cy, rx - thick * 0.5f, ry - thick * 0.5f);
             },
             p);
    }
    template <class Paint>
    void roundRect(float x0, float y0, float x1, float y1, float r, Paint p) const {
        fill(x0, y0, x1, y1, [=](float x, float y) { return inRoundRect(x, y, x0, y0, x1, y1, r); }, p);
    }
    // A thick line with round ends.
    template <class Paint>
    void line(float x0, float y0, float x1, float y1, float thick, Paint p) const {
        const float r = thick * 0.5f, dx = x1 - x0, dy = y1 - y0, len2 = std::max(1e-6f, dx * dx + dy * dy);
        fill(std::min(x0, x1) - r, std::min(y0, y1) - r, std::max(x0, x1) + r, std::max(y0, y1) + r,
             [=](float x, float y) {
                 const float t = clamp01(((x - x0) * dx + (y - y0) * dy) / len2);
                 return inCircle(x, y, x0 + dx * t, y0 + dy * t, r);
             },
             p);
    }
    template <class Paint>
    void triangle(float ax, float ay, float bx, float by, float cx, float cy, Paint p) const {
        fill(std::min({ax, bx, cx}), std::min({ay, by, cy}), std::max({ax, bx, cx}), std::max({ay, by, cy}),
             [=](float x, float y) {
                 const float d0 = (bx - ax) * (y - ay) - (by - ay) * (x - ax);
                 const float d1 = (cx - bx) * (y - by) - (cy - by) * (x - bx);
                 const float d2 = (ax - cx) * (y - cy) - (ay - cy) * (x - cx);
                 return (d0 >= 0.f && d1 >= 0.f && d2 >= 0.f) || (d0 <= 0.f && d1 <= 0.f && d2 <= 0.f);
             },
             p);
    }

private:
    Canvas* c_;
    float ox_, oy_, s_, cos_, sin_, angle_;
};

}  // namespace glove
