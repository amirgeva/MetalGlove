#include "gfx/canvas.h"

namespace glove {

void Canvas::outline(const RGBA& c) {
    const std::vector<RGBA> old = px_;
    auto alpha = [&](int x, int y) {
        return x < 0 || y < 0 || x >= w_ || y >= h_ ? 0.f : old[size_t(y) * size_t(w_) + size_t(x)].a;
    };
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x) {
            const float own = alpha(x, y);
            const float next = std::max({alpha(x - 1, y), alpha(x + 1, y), alpha(x, y - 1), alpha(x, y + 1)});
            const float a = c.a * clamp01(next * 1.5f - 0.4f) * (1.f - own);
            if (a <= 0.f) continue;
            RGBA& d = px_[size_t(y) * size_t(w_) + size_t(x)];  // goes underneath, premultiplied
            d.r += c.r * a;
            d.g += c.g * a;
            d.b += c.b * a;
            d.a += a;
        }
}

std::vector<uint8_t> Canvas::toRGBA8() const {
    std::vector<uint8_t> out(px_.size() * 4);
    for (size_t i = 0; i < px_.size(); ++i) {
        const RGBA& p = px_[i];
        uint8_t* o = &out[i * 4];
        if (p.a <= 0.f) {
            o[0] = o[1] = o[2] = o[3] = 0;
            continue;
        }
        const float inv = 1.f / p.a;
        o[0] = uint8_t(std::lround(clamp01(p.r * inv) * 255.f));
        o[1] = uint8_t(std::lround(clamp01(p.g * inv) * 255.f));
        o[2] = uint8_t(std::lround(clamp01(p.b * inv) * 255.f));
        o[3] = uint8_t(std::lround(clamp01(p.a) * 255.f));
    }
    return out;
}

}  // namespace glove
