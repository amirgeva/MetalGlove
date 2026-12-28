// Assets, and drawing the game on its 640 x 360 screen.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/game.h"
#include "gfx/canvas.h"
#include "gfx/font.h"

#ifndef GLOVE_VERSION
#define GLOVE_VERSION "DEV"
#endif

namespace glove {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kLogoCell = 6;       // menu logo: screen pixels per font pixel
constexpr int kSmallLogoCell = 3;  // the one on the panel
constexpr int kPanelMid = kPanelX + kPanelW / 2 + 1;
constexpr int kViewMid = kViewW / 2;

const SDL_Color kLabel = rgba(150, 160, 190);
const SDL_Color kValue = rgba(240, 244, 255);
const SDL_Color kAccent = rgba(255, 214, 90);
const SDL_Color kDim = rgba(104, 112, 142);
const SDL_Color kWarn = rgba(255, 96, 84);
const SDL_Color kWhite = rgba(255, 255, 255);

SDL_Color withAlpha(SDL_Color c, float a) {
    c.a = Uint8(std::lround(clamp01(a) * float(c.a)));
    return c;
}

std::string padded(int value, int digits) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%0*d", digits, std::max(0, value));
    return buf;
}

int walkPose(float walked) { return int(walked / 6.f) % art::kWalkFrames; }

}  // namespace

// ---------------------------------------------------------------- assets

SDL_Texture* Game::makeTexture(const Canvas& canvas) {
    const std::vector<uint8_t> px = canvas.toRGBA8();
    SDL_Texture* t =
        SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, canvas.width(), canvas.height());
    if (!t) return nullptr;
    SDL_UpdateTexture(t, nullptr, px.data(), canvas.width() * 4);
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    return t;
}

void Game::setWindowIcon() {
    Canvas c(64, 64);
    art::icon(Pen(c), true);
    std::vector<uint8_t> px = c.toRGBA8();
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), 64, 64, 32, 64 * 4, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        SDL_SetWindowIcon(window_, s);
        SDL_FreeSurface(s);
    }
}

// A sheet of sprites: poses across, the eight directions down.
template <class Draw>
SDL_Texture* Game::bakeSheet(Draw draw) {
    constexpr int cell = art::kCell;
    Canvas sheet(cell * art::kPoses, cell * 8);
    for (int d = 0; d < 8; ++d)
        for (int pose = 0; pose < art::kPoses; ++pose)
            draw(Pen(sheet, (float(pose) + 0.5f) * cell, (float(d) + 0.5f) * cell, 1.f, float(d) * kPi * 0.25f), pose);
    sheet.outline(rgb(0x0C0A14, 0.9f));
    return makeTexture(sheet);
}

void Game::createAssets() {
    // Everything is drawn at its final size on the 640 x 360 screen, and the
    // screen is scaled up with nearest-neighbour filtering.
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    screen_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kScreenW, kScreenH);

    {  // Font atlas: one 6x7 cell per ASCII code, white pixels.
        const int w = 128 * font::kAdvance, h = font::kGlyphH;
        std::vector<uint32_t> px(size_t(w) * size_t(h), 0);
        for (int ch = 0; ch < 128; ++ch) {
            const char* const* rows = font::glyph(char(ch));
            if (!rows) continue;
            for (int y = 0; y < font::kGlyphH; ++y)
                for (int x = 0; x < font::kGlyphW; ++x)
                    if (rows[y][x] == '#') px[size_t(y * w + ch * font::kAdvance + x)] = 0xFFFFFFFFu;
        }
        font_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h);
        if (font_) {
            SDL_UpdateTexture(font_, nullptr, px.data(), w * 4);
            SDL_SetTextureBlendMode(font_, SDL_BLENDMODE_BLEND);
        }
    }

    auto bake = [&](int w, int h, auto draw) {
        Canvas c(w, h);
        draw(c);
        return makeTexture(c);
    };
    // Things that lie on the floor, with a dark line round them.
    auto tile = [&](auto draw) {
        return bake(kTile, kTile, [&](Canvas& c) {
            draw(Pen(c, 0.f, 0.f, 1.f));
            c.outline(rgb(0x0C0A14, 0.9f));
        });
    };
    for (int h = 0; h < kHeroCount; ++h) heroes_[h] = bakeSheet([h](const Pen& p, int pose) { art::hero(p, h, pose); });
    for (int k = 0; k < kMonsterKinds; ++k)
        for (int l = 0; l < 3; ++l) {
            if (MonsterKind(k) == MonsterKind::Reaper && l > 0) break;
            monsters_[k][l] = bakeSheet([k, l](const Pen& p, int pose) { art::monster(p, k, l + 1, pose); });
        }
    for (int s = 0; s <= kHeroCount; ++s)
        shots_[s] = bake(kTile * 8, kTile, [s](Canvas& c) {
            for (int d = 0; d < 8; ++d) {
                const Pen p(c, (float(d) + 0.5f) * kTile, 0.5f * kTile, 1.f, float(d) * kPi * 0.25f);
                if (s < kHeroCount) art::heroShot(p, s);
                else art::fireball(p);
            }
            c.outline(rgb(0x0C0A14, 0.8f));
        });
    for (int k = 0; k < 3; ++k)
        for (int l = 0; l < 3; ++l) generators_[k][l] = tile([k, l](const Pen& p) { art::generator(p, k, l + 1); });
    for (int f = 0; f < art::kFoods; ++f) foods_[f] = tile([f](const Pen& p) { art::food(p, f); });
    key_ = tile([](const Pen& p) { art::key(p); });
    potion_ = tile([](const Pen& p) { art::potion(p); });
    treasure_ = tile([](const Pen& p) { art::treasure(p); });
    doors_[0] = bake(kTile, kTile, [](Canvas& c) { art::door(Pen(c, 0.f, 0.f, 1.f), 1 | 4); });
    doors_[1] = bake(kTile, kTile, [](Canvas& c) { art::door(Pen(c, 0.f, 0.f, 1.f), 2 | 8); });
    shadow_ = bake(24, 24, [](Canvas& c) { art::shadow(Pen(c)); });
    panel_ = bake(24, 24, [](Canvas& c) { art::panel(Pen(c, 0.f, 0.f, 1.f)); });
    logo_ = bake(11 * font::kAdvance * kLogoCell, 8 * kLogoCell, [](Canvas& c) {
        art::logo(Pen(c, 0.f, 0.f, float(kLogoCell)), "METAL GLOVE");
    });
    const char* const words[2] = {"METAL", "GLOVE"};
    for (int i = 0; i < 2; ++i)
        smallLogo_[i] = bake(5 * font::kAdvance * kSmallLogoCell, 8 * kSmallLogoCell, [&](Canvas& c) {
            art::logo(Pen(c, 0.f, 0.f, float(kSmallLogoCell)), words[i]);
        });
    // The glow is scaled to many sizes: smooth filtering suits it.
    glow_ = bake(32, 32, [](Canvas& c) { art::glow(Pen(c)); });
    if (glow_) {
        SDL_SetTextureBlendMode(glow_, SDL_BLENDMODE_ADD);
        SDL_SetTextureScaleMode(glow_, SDL_ScaleModeLinear);
    }
    slab_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, kPanelW, kScreenH);
    if (slab_) {
        std::vector<uint32_t> px(size_t(kPanelW) * size_t(kScreenH));
        art::slab(px.data(), kPanelW, kScreenH);
        SDL_UpdateTexture(slab_, nullptr, px.data(), kPanelW * 4);
    }
    dungeonLevel_ = -1;
}

void Game::destroyAssets() {
    auto kill = [](SDL_Texture*& t) {
        if (t) SDL_DestroyTexture(t);
        t = nullptr;
    };
    kill(screen_);
    kill(font_);
    for (auto& t : heroes_) kill(t);
    for (auto& kind : monsters_)
        for (auto& t : kind) kill(t);
    for (auto& t : shots_) kill(t);
    for (auto& kind : generators_)
        for (auto& t : kind) kill(t);
    for (auto& t : foods_) kill(t);
    kill(key_);
    kill(potion_);
    kill(treasure_);
    for (auto& t : doors_) kill(t);
    kill(glow_);
    kill(shadow_);
    kill(panel_);
    kill(slab_);
    kill(logo_);
    for (auto& t : smallLogo_) kill(t);
    kill(dungeon_);
    dungeonLevel_ = -1;
}

// The floor and walls never change, so a level is drawn once.
void Game::ensureDungeon(const World& w) {
    if (dungeon_ && dungeonLevel_ == w.level()) return;
    if (dungeon_) SDL_DestroyTexture(dungeon_);
    dungeonW_ = w.cols() * kTile;
    dungeonH_ = w.rows() * kTile;
    dungeon_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, dungeonW_, dungeonH_);
    if (!dungeon_) return;
    std::vector<uint8_t> cells(size_t(w.cols()) * size_t(w.rows()));
    for (int y = 0; y < w.rows(); ++y)
        for (int x = 0; x < w.cols(); ++x) {
            const Tile t = w.tile(x, y);
            cells[size_t(y) * size_t(w.cols()) + size_t(x)] =
                t == Tile::Wall ? art::kWallCell : (t == Tile::Exit ? art::kExitCell : art::kFloorCell);
        }
    std::vector<uint32_t> px(size_t(dungeonW_) * size_t(dungeonH_));
    art::dungeon(px.data(), w.cols(), w.rows(), cells.data(), w.level() % art::kThemeCount);
    SDL_UpdateTexture(dungeon_, nullptr, px.data(), dungeonW_ * 4);
    dungeonLevel_ = w.level();
}

// ---------------------------------------------------------------- window mapping

SDL_Rect Game::screenRect() const {
    int ow = kScreenW, oh = kScreenH;
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const float fit = std::min(float(ow) / float(kScreenW), float(oh) / float(kScreenH));
    // Whole-pixel scaling keeps the pixels square, unless that wastes much of the window.
    const float s = fit >= 1.f && std::floor(fit) >= fit * 0.85f ? std::floor(fit) : fit;
    const int w = int(float(kScreenW) * s), h = int(float(kScreenH) * s);
    return SDL_Rect{(ow - w) / 2, (oh - h) / 2, w, h};
}

bool Game::toScreen(int wx, int wy, float& sx, float& sy) const {
    int ww = 1, wh = 1, ow = 1, oh = 1;
    SDL_GetWindowSize(window_, &ww, &wh);
    SDL_GetRendererOutputSize(renderer_, &ow, &oh);
    const float px = float(wx) * float(ow) / float(std::max(1, ww));
    const float py = float(wy) * float(oh) / float(std::max(1, wh));
    const SDL_Rect r = screenRect();
    sx = (px - float(r.x)) * float(kScreenW) / float(std::max(1, r.w));
    sy = (py - float(r.y)) * float(kScreenH) / float(std::max(1, r.h));
    return sx >= 0.f && sy >= 0.f && sx < float(kScreenW) && sy < float(kScreenH);
}

SDL_Rect Game::itemRect(int index) const { return SDL_Rect{kViewMid - 130, 82 + index * 22, 260, 20}; }

SDL_Rect Game::pauseRect(int index) const { return SDL_Rect{kViewMid - 90, 172 + index * 26, 180, 22}; }

std::string Game::itemText(Item item) const {
    switch (item) {
        case Item::Play: return "PLAY";
        case Item::Players: return "PLAYERS < " + std::to_string(settings_.players) + " >";
        case Item::Hero1:
            return std::string(settings_.players > 1 ? "HERO 1 < " : "HERO < ") + heroDef(Hero(settings_.hero[0])).name + " >";
        case Item::Hero2: return std::string("HERO 2 < ") + heroDef(Hero(settings_.hero[1])).name + " >";
        case Item::Level: return "LEVEL < " + std::to_string(settings_.startLevel + 1) + " >";
        case Item::Sound: return std::string("SOUND < ") + (settings_.muted ? "OFF" : "ON") + " >";
        case Item::Screen: return std::string("SCREEN < ") + (settings_.fullscreen ? "FULL" : "WINDOW") + " >";
        case Item::Quit: return "QUIT";
    }
    return {};
}

// ---------------------------------------------------------------- text and shapes

int Game::textWidth(const std::string& s, int scale) const {
    return s.empty() ? 0 : int(s.size()) * font::kAdvance * scale - scale;
}

void Game::drawText(const std::string& s, int x, int y, int scale, SDL_Color color, int align, bool shadow) {
    const int w = textWidth(s, scale);
    if (align == 0) x -= w / 2;
    else if (align > 0) x -= w;
    const int off = std::max(1, scale / 2);
    if (shadow) drawTextRaw(s, x + off, y + off, scale, rgba(4, 5, 12, Uint8(float(color.a) * 0.8f)));
    drawTextRaw(s, x, y, scale, color);
}

void Game::drawTextRaw(const std::string& s, int x, int y, int scale, SDL_Color color) {
    if (!font_) return;
    SDL_SetTextureColorMod(font_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(font_, color.a);
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (ch >= 'a' && ch <= 'z') ch = static_cast<unsigned char>(ch - 'a' + 'A');
        if (ch >= 128 || ch == ' ') continue;
        const SDL_Rect src{int(ch) * font::kAdvance, 0, font::kGlyphW, font::kGlyphH};
        const SDL_Rect dst{x + int(i) * font::kAdvance * scale, y, font::kGlyphW * scale, font::kGlyphH * scale};
        SDL_RenderCopy(renderer_, font_, &src, &dst);
    }
}

void Game::fillRect(float x, float y, float w, float h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    const SDL_FRect r{x, y, w, h};
    SDL_RenderFillRectF(renderer_, &r);
}

void Game::drawPanel(int x, int y, int w, int h) {
    if (!panel_) return;
    const int s = 8, S = 24;
    const int corner = std::min(s, std::min(w, h) / 2);
    const int sx[4] = {0, s, S - s, S}, dx[4] = {x, x + corner, x + w - corner, x + w};
    const int sy[4] = {0, s, S - s, S}, dy[4] = {y, y + corner, y + h - corner, y + h};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            const SDL_Rect src{sx[i], sy[j], sx[i + 1] - sx[i], sy[j + 1] - sy[j]};
            const SDL_Rect dst{dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j]};
            SDL_RenderCopy(renderer_, panel_, &src, &dst);
        }
}

void Game::dimView(Uint8 alpha) { fillRect(0.f, 0.f, float(kViewW), float(kViewH), rgba(6, 6, 14, alpha)); }

void Game::drawTile(SDL_Texture* t, int x, int y, int size) {
    if (!t) return;
    const SDL_Rect d{x, y, size, size};
    SDL_RenderCopy(renderer_, t, nullptr, &d);
}

void Game::drawGlow(float x, float y, float size, SDL_Color c) {
    if (!glow_) return;
    SDL_SetTextureColorMod(glow_, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(glow_, c.a);
    const SDL_FRect d{x - size * 0.5f, y - size * 0.5f, size, size};
    SDL_RenderCopyF(renderer_, glow_, nullptr, &d);
}

void Game::drawSprite(SDL_Texture* sheet, float x, float y, int dir, int pose, float flash, SDL_Color tint) {
    if (!sheet) return;
    constexpr int cell = art::kCell;
    const int sx = int(std::lround(x)), sy = int(std::lround(y));
    if (shadow_) {
        const SDL_Rect d{sx - 12, sy - 10, 26, 26};
        SDL_RenderCopy(renderer_, shadow_, nullptr, &d);
    }
    const SDL_Rect src{pose * cell, dir * cell, cell, cell}, dst{sx - cell / 2, sy - cell / 2, cell, cell};
    SDL_SetTextureColorMod(sheet, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(sheet, tint.a);
    SDL_RenderCopy(renderer_, sheet, &src, &dst);
    if (flash > 0.f) {  // added on top of itself: a bright flash in its own shape
        SDL_SetTextureBlendMode(sheet, SDL_BLENDMODE_ADD);
        SDL_SetTextureAlphaMod(sheet, Uint8(255.f * clamp01(flash)));
        SDL_RenderCopy(renderer_, sheet, &src, &dst);
        SDL_RenderCopy(renderer_, sheet, &src, &dst);
        SDL_SetTextureBlendMode(sheet, SDL_BLENDMODE_BLEND);
    }
}

// ---------------------------------------------------------------- frame

void Game::renderFrame() {
    SDL_SetRenderTarget(renderer_, screen_);
    SDL_SetRenderDrawColor(renderer_, 8, 8, 14, 255);
    SDL_RenderClear(renderer_);
    const World* w = scene_ == Scene::Menu ? demo_.get() : world_.get();
    const SDL_Rect view{0, 0, kViewW, kViewH};
    if (w) {
        SDL_RenderSetClipRect(renderer_, &view);
        renderWorld(*w);
        renderEffects();
        if (scene_ == Scene::Play) renderBanner(*w);
        SDL_RenderSetClipRect(renderer_, nullptr);
    }
    renderPanel(scene_ == Scene::Play ? w : nullptr);
    if (scene_ == Scene::Menu) renderMenu();
    else if (paused_) renderPause();
}

void Game::present() {
    SDL_SetRenderTarget(renderer_, nullptr);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    const SDL_Rect dst = screenRect();
    SDL_RenderCopy(renderer_, screen_, nullptr, &dst);
    SDL_RenderPresent(renderer_);
}

void Game::renderWorld(const World& w) {
    ensureDungeon(w);
    const int ox = -int(std::lround(w.viewX())) + int(shakeX_), oy = -int(std::lround(w.viewY())) + int(shakeY_);
    if (dungeon_) {
        const SDL_Rect dst{ox, oy, dungeonW_, dungeonH_};
        SDL_RenderCopy(renderer_, dungeon_, nullptr, &dst);
    }

    // What lies on the floor.
    const int c0 = std::max(0, -ox / kTile - 1), c1 = std::min(w.cols() - 1, (kViewW - ox) / kTile + 1);
    const int r0 = std::max(0, -oy / kTile - 1), r1 = std::min(w.rows() - 1, (kViewH - oy) / kTile + 1);
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
            const int x = ox + c * kTile, y = oy + r * kTile;
            const float cx = float(x) + kTile * 0.5f, cy = float(y) + kTile * 0.5f;
            const Tile t = w.tile(c, r);
            if (t == Tile::Door) {
                auto joins = [&](int tx, int ty) { return w.tile(tx, ty) == Tile::Door || w.tile(tx, ty) == Tile::Wall; };
                const bool flat = joins(c - 1, r) && joins(c + 1, r);
                drawTile(doors_[flat ? 0 : 1], x, y);
            } else if (t == Tile::Exit) {
                const float pulse = 0.5f + 0.5f * std::sin(time_ * 3.f);
                drawGlow(cx, cy, 46.f, rgba(150, 210, 255, Uint8(60.f + 50.f * pulse)));
            }
            const float bob = 0.5f + 0.5f * std::sin(time_ * 4.f + float(c * 3 + r * 5));
            switch (w.item(c, r)) {
                case glove::Item::Food: drawTile(foods_[(c * 7 + r * 3) % art::kFoods], x, y); break;
                case glove::Item::Key:
                    drawGlow(cx, cy, 34.f, rgba(255, 210, 90, Uint8(50.f + 60.f * bob)));
                    drawTile(key_, x, y);
                    break;
                case glove::Item::Potion:
                    drawGlow(cx, cy, 36.f, rgba(90, 160, 255, Uint8(60.f + 70.f * bob)));
                    drawTile(potion_, x, y);
                    break;
                case glove::Item::Treasure: drawTile(treasure_, x, y); break;
                case glove::Item::None: break;
            }
        }

    for (const Generator& g : w.generators()) {
        if (g.level <= 0) continue;
        const int x = ox + g.tx * kTile, y = oy + g.ty * kTile;
        if (x < -kTile || y < -kTile || x > kViewW || y > kViewH) continue;
        SDL_Texture* t = generators_[int(g.kind)][std::clamp(g.level, 1, 3) - 1];
        if (g.kind == MonsterKind::Demon) {
            const float flicker = 0.8f + 0.2f * std::sin(time_ * 13.f + float(g.tx));
            drawGlow(float(x) + 12.f, float(y) + 12.f, 64.f, rgba(255, 120, 50, Uint8(110.f * flicker)));
        }
        fillRect(float(x) + 3.f, float(y) + 4.f, 24.f, 23.f, rgba(0, 0, 0, 70));
        drawTile(t, x, y);
        if (g.flash > 0.f && t) {
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_ADD);
            SDL_SetTextureAlphaMod(t, Uint8(255.f * g.flash));
            drawTile(t, x, y);
            SDL_SetTextureAlphaMod(t, 255);
            SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
        }
    }

    for (const Monster& m : w.monsters()) {
        const float x = float(ox) + m.x, y = float(oy) + m.y;
        if (x < -24.f || y < -24.f || x > kViewW + 24.f || y > kViewH + 24.f) continue;
        const bool reaper = m.kind == MonsterKind::Reaper;
        const bool acting = m.attackT > 0.35f || (m.kind == MonsterKind::Demon && m.pauseT > 0.f && m.shootT > 1.f);
        SDL_Color tint = kWhite;
        if (reaper) {
            drawGlow(x, y, 62.f, rgba(150, 30, 60, Uint8(110.f + 60.f * std::sin(time_ * 6.f))));
            tint.a = 235;
        } else if (m.kind == MonsterKind::Ghost) {
            tint.a = 225;
        }
        const float walked = m.kind == MonsterKind::Ghost ? time_ * 40.f + float(m.id * 5) : m.walk + float(m.id * 7 % 24);
        drawSprite(monsters_[int(m.kind)][reaper ? 0 : std::clamp(m.level, 1, 3) - 1], x, y, m.dir,
                   acting ? art::kWalkFrames : walkPose(walked), m.flash, tint);
    }

    for (int i = 0; i < w.playerCount(); ++i) {
        const Player& p = w.player(i);
        if (p.state != PlayerState::Alive) continue;
        const float x = float(ox) + p.x, y = float(oy) + p.y;
        drawGlow(x, y, 54.f, withAlpha(toColor(art::heroColor(int(p.hero))), 0.34f));
        const SDL_Color tint = p.hurtT > 0.f ? rgba(255, 110, 100) : kWhite;
        drawSprite(heroes_[int(p.hero)], x, y, p.dir, p.attackT > 0.f ? art::kWalkFrames : walkPose(p.walk),
                   p.hurtT > 0.f ? 0.4f : 0.f, tint);
    }

    for (const Shot& s : w.shots()) {
        const float x = float(ox) + s.x, y = float(oy) + s.y;
        const int kind = s.owner < 0 ? kHeroCount : int(w.player(s.owner).hero);
        if (kind == kHeroCount) drawGlow(x, y, 34.f, rgba(255, 130, 50, 190));
        else if (kind == int(Hero::Wizard)) drawGlow(x, y, 38.f, rgba(80, 160, 255, 200));
        // Axes tumble; the rest fly straight.
        const int frame = kind == int(Hero::Warrior) ? int(s.t * 28.f) & 7 : s.dir;
        const SDL_Rect src{frame * kTile, 0, kTile, kTile};
        const SDL_Rect dst{int(std::lround(x)) - kTile / 2, int(std::lround(y)) - kTile / 2, kTile, kTile};
        if (shots_[kind]) SDL_RenderCopy(renderer_, shots_[kind], &src, &dst);
    }
}

void Game::renderEffects() {
    const World* w = scene_ == Scene::Menu ? demo_.get() : world_.get();
    if (!w) return;
    const float ox = -std::round(w->viewX()) + shakeX_, oy = -std::round(w->viewY()) + shakeY_;
    std::vector<SDL_Vertex> v;
    v.reserve(bits_.size() * 3);
    for (const Bit& b : bits_) {
        const SDL_Color c = withAlpha(b.color, b.life / (b.maxLife * 0.4f));
        for (int k = 0; k < 3; ++k) {
            const float a = b.rot + float(k) * 2.2f + (k == 2 ? 0.4f : 0.f), r = b.size * (k == 1 ? 0.65f : 1.f);
            v.push_back(SDL_Vertex{SDL_FPoint{ox + b.x + std::cos(a) * r, oy + b.y + std::sin(a) * r}, c, SDL_FPoint{0.f, 0.f}});
        }
    }
    // Spells: a ring that opens out to the edges of the view.
    for (const Wave& wave : waves_) {
        const float t = wave.t / 0.7f, r1 = 20.f + 420.f * t, r0 = std::max(0.f, r1 - 34.f * (1.f - t) - 4.f);
        const SDL_Color outer = withAlpha(wave.color, 0.85f * (1.f - t)), inner = withAlpha(wave.color, 0.f);
        constexpr int n = 56;
        for (int k = 0; k < n; ++k) {
            const float a0 = 2.f * kPi * float(k) / n, a1 = 2.f * kPi * float(k + 1) / n;
            auto at = [&](float a, float r, SDL_Color c) {
                return SDL_Vertex{SDL_FPoint{ox + wave.x + std::cos(a) * r, oy + wave.y + std::sin(a) * r}, c, SDL_FPoint{0.f, 0.f}};
            };
            for (const SDL_Vertex& q : {at(a0, r1, outer), at(a1, r1, outer), at(a0, r0, inner), at(a0, r0, inner),
                                        at(a1, r1, outer), at(a1, r0, inner)})
                v.push_back(q);
        }
    }
    if (!v.empty()) SDL_RenderGeometry(renderer_, nullptr, v.data(), int(v.size()), nullptr, 0);
    for (const Spark& s : sparks_) drawGlow(ox + s.x, oy + s.y, s.size, withAlpha(s.color, s.life / s.maxLife));
    if (flash_ > 0.f) fillRect(0.f, 0.f, kViewW, kViewH, withAlpha(flashColor_, std::min(0.8f, flash_)));
    for (const Floater& f : floaters_) {
        const float a = f.t < 0.8f ? 1.f : 1.f - (f.t - 0.8f) / 0.4f;
        drawText(f.text, int(std::lround(ox + f.x)), int(std::lround(oy + f.y)), 1, withAlpha(f.color, a), 0);
    }
}

// ---------------------------------------------------------------- the side panel

void Game::renderPanel(const World* w) {
    if (slab_) {
        const SDL_Rect d{kPanelX, 0, kPanelW, kScreenH};
        SDL_RenderCopy(renderer_, slab_, nullptr, &d);
    }
    for (int i = 0; i < 2; ++i) {
        if (!smallLogo_[i]) continue;
        const int lw = 5 * font::kAdvance * kSmallLogoCell, lh = 8 * kSmallLogoCell;
        const SDL_Rect d{kPanelMid - lw / 2 + 1, 10 + i * 25, lw, lh};
        SDL_RenderCopy(renderer_, smallLogo_[i], nullptr, &d);
    }
    if (!w) {
        drawText("HIGH SCORE", kPanelMid, 72, 1, kLabel, 0);
        drawText(padded(settings_.hiscore, 6), kPanelMid, 82, 2, kValue, 0);
        const bool two = settings_.players > 1;
        const char* const one[] = {"W A S D", "SPACE OR F", "E OR Q"};
        const char* const other[] = {GLOVE_ARROW_UP GLOVE_ARROW_DOWN GLOVE_ARROW_LEFT GLOVE_ARROW_RIGHT, "R CTRL OR /", "ENTER OR ."};
        const char* const what[] = {"MOVE", "SHOOT", "MAGIC"};
        int y = 112;
        for (int side = 0; side < 2; ++side) {
            if (two) drawText("PLAYER " + std::to_string(side + 1), kPanelMid, y, 1, toColor(art::heroColor(settings_.hero[side])), 0);
            else drawText(side == 0 ? "KEYS" : "OR", kPanelMid, y, 1, kAccent, 0);
            for (int k = 0; k < 3; ++k) {
                drawText(what[k], kPanelX + 12, y + 14 + k * 12, 1, kLabel);
                drawText(side == 0 ? one[k] : other[k], kScreenW - 8, y + 14 + k * 12, 1, kValue, 1);
            }
            y += 62;
        }
        const char* const rest[3][2] = {{"PAUSE", "ESC"}, {"SOUND", "M"}, {"SCREEN", "F11"}};
        for (int k = 0; k < 3; ++k) {
            drawText(rest[k][0], kPanelX + 12, y + 4 + k * 12, 1, kLabel);
            drawText(rest[k][1], kScreenW - 8, y + 4 + k * 12, 1, kValue, 1);
        }
        drawText("V" GLOVE_VERSION, kPanelMid, 346, 1, kDim, 0, false);
        return;
    }
    drawText("LEVEL " + std::to_string(w->level() + 1), kPanelMid, 66, 2, kValue, 0);
    drawText(w->def().name, kPanelMid, 84, 1, kAccent, 0);
    for (int i = 0; i < w->playerCount(); ++i) renderPlayerBox(*w, i, 98 + i * 92);

    // Keys are shared.
    const int y = 290;
    drawText("KEYS", kPanelX + 12, y + 5, 1, kLabel);
    const int shown = std::min(w->keys(), 5);
    for (int i = 0; i < shown; ++i) drawTile(key_, kPanelX + 40 + i * 15, y, 18);
    if (w->keys() > shown) drawText("+", kPanelX + 40 + shown * 15 + 2, y + 5, 1, kAccent);
    if (!w->keys()) drawText("NONE", kScreenW - 8, y + 5, 1, kDim, 1);
    drawText("HIGH", kPanelX + 12, 318, 1, kLabel);
    int high = settings_.hiscore;
    for (int i = 0; i < w->playerCount(); ++i) high = std::max(high, w->player(i).score);
    drawText(padded(high, 6), kScreenW - 8, 318, 1, kValue, 1);
    drawText("ESC PAUSE", kPanelMid, 340, 1, kDim, 0, false);
}

void Game::renderPlayerBox(const World& w, int player, int y) {
    const Player& p = w.player(player);
    const SDL_Color own = toColor(art::heroColor(int(p.hero)));
    const int x = kPanelX + 7, right = kScreenW - 5;
    drawPanel(x, y, right - x, 88);
    fillRect(float(x + 3), float(y + 3), float(right - x - 6), 13.f, withAlpha(own, 0.35f));
    drawText(heroDef(p.hero).name, x + 7, y + 6, 1, own);
    drawText("SCORE", x + 7, y + 22, 1, kLabel);
    drawText(padded(p.score, 6), right - 7, y + 22, 1, kValue, 1);
    if (p.state == PlayerState::Dead) {
        drawText("FALLEN", (x + right) / 2, y + 42, 2, kWarn, 0);
    } else if (p.state == PlayerState::Exited) {
        drawText("OUT", (x + right) / 2, y + 42, 2, rgba(140, 240, 150), 0);
    } else {
        const bool low = p.health < kLowHealth;
        const bool blink = low && std::fmod(time_, 0.5f) < 0.25f;
        drawText("HEALTH", x + 7, y + 36, 1, low ? kWarn : kLabel);
        drawText(std::to_string(int(std::ceil(p.health))), right - 7, y + 36, 3, low ? (blink ? kValue : kWarn) : kValue, 1);
    }
    for (int i = 0; i < p.potions; ++i) drawTile(potion_, x + 5 + i * 13, y + 64, 18);
    if (!p.potions) drawText("NO POTIONS", x + 7, y + 71, 1, kDim, -1, false);
}

// ---------------------------------------------------------------- over the view

void Game::renderBanner(const World& w) {
    const int cx = kViewMid;
    if (messageT_ > 0.f && w.phase() != Phase::GameOver) {
        const float a = std::min(1.f, messageT_ * 2.f);
        const int tw = textWidth(message_, 1);
        fillRect(float(cx - tw / 2 - 8), 331.f, float(tw + 16), 17.f, rgba(8, 8, 18, Uint8(190.f * a)));
        drawText(message_, cx, 336, 1, withAlpha(messageColor_, a), 0);
    }
    if (w.phase() == Phase::Play && w.levelTime() < 2.4f) {
        const float a = clamp01((2.4f - w.levelTime()) * 2.f);
        fillRect(0.f, 128.f, float(kViewW), 52.f, rgba(8, 8, 18, Uint8(150.f * a)));
        drawText("LEVEL " + std::to_string(w.level() + 1), cx, 135, 3, withAlpha(kValue, a), 0);
        drawText(w.def().name, cx, 164, 1, withAlpha(kAccent, a), 0);
    } else if (w.phase() == Phase::Clear) {
        const float t = w.phaseTime();
        dimView(Uint8(std::min(1.f, t * 0.8f) * 230.f));
        drawText("DEEPER...", cx, 160, 3, withAlpha(kAccent, t * 2.f), 0);
    } else if (w.phase() == Phase::GameOver) {
        dimView(Uint8(std::min(1.f, w.phaseTime()) * 160.f));
        drawPanel(cx - 150, 104, 300, 146);
        drawText("GAME OVER", cx, 118, 4, kWarn, 0);
        drawText("FELL ON LEVEL " + std::to_string(w.level() + 1) + " - " + w.def().name, cx, 154, 1, kLabel, 0);
        for (int i = 0; i < w.playerCount(); ++i) {
            const Player& p = w.player(i);
            drawText(heroDef(p.hero).name, cx - 110, 172 + i * 18, 2, toColor(art::heroColor(int(p.hero))));
            drawText(padded(p.score, 6), cx + 110, 172 + i * 18, 2, kValue, 1);
        }
        const bool blink = std::fmod(time_, 1.f) < 0.65f;
        if (newHigh_ && blink) drawText("NEW HIGH SCORE!", cx, 214, 1, kAccent, 0);
        if (w.phaseTime() > 1.2f) drawText("SPACE OR CLICK TO CONTINUE", cx, 232, 1, kLabel, 0);
    }
}

void Game::renderMenu() {
    dimView(170);
    if (logo_) {
        int lw = 0, lh = 0;
        SDL_QueryTexture(logo_, nullptr, nullptr, &lw, &lh);
        const SDL_Rect d{kViewMid - lw / 2 + 3, 20, lw, lh};
        SDL_RenderCopy(renderer_, logo_, nullptr, &d);
    }
    const std::vector<Item> items = menuItems();
    for (int i = 0; i < int(items.size()); ++i) {
        const SDL_Rect r = itemRect(i);
        const bool sel = i == menuSel_;
        if (sel) drawPanel(r.x, r.y, r.w, r.h);
        drawText(itemText(items[size_t(i)]), kViewMid, r.y + 3, 2, sel ? kAccent : kValue, 0);
    }
    const int w = 200, y = 268;
    if (settings_.players == 1) {
        renderHeroCard(0, kViewMid - w / 2, y, w);
    } else {
        renderHeroCard(0, kViewMid - w - 8, y, w);
        renderHeroCard(1, kViewMid + 8, y, w);
    }
}

// The hero at twice the size, and what they are good at.
void Game::renderHeroCard(int player, int x, int y, int w) {
    const int hero = settings_.hero[player];
    const HeroDef& def = heroDef(Hero(hero));
    const SDL_Color own = toColor(art::heroColor(hero));
    drawPanel(x, y, w, 84);
    drawGlow(float(x + 42), float(y + 44), 90.f, withAlpha(own, 0.5f));
    if (heroes_[hero]) {
        constexpr int cell = art::kCell;
        const int dir = int(time_ * 1.5f) & 7;
        const SDL_Rect src{walkPose(time_ * 40.f) * cell, dir * cell, cell, cell};
        const SDL_Rect dst{x + 42 - cell, y + 44 - cell, cell * 2, cell * 2};
        SDL_SetTextureColorMod(heroes_[hero], 255, 255, 255);
        SDL_SetTextureAlphaMod(heroes_[hero], 255);
        SDL_RenderCopy(renderer_, heroes_[hero], &src, &dst);
    }
    drawText(def.name, x + 88, y + 8, 1, own);
    const char* const names[5] = {"SPEED", "ARMOUR", "SHOTS", "FIGHT", "MAGIC"};
    for (int k = 0; k < 5; ++k) {
        const int by = y + 21 + k * 11;
        drawText(names[k], x + 88, by, 1, kLabel, -1, false);
        for (int b = 0; b < 5; ++b)
            fillRect(float(x + 130 + b * 12), float(by), 10.f, 6.f, b < def.bars[k] ? own : rgba(50, 54, 78));
    }
}

void Game::renderPause() {
    dimView(160);
    drawText("PAUSED", kViewMid, 134, 3, kValue, 0);
    const char* const labels[2] = {"RESUME", "QUIT TO MENU"};
    for (int i = 0; i < 2; ++i) {
        const SDL_Rect r = pauseRect(i);
        if (i == pauseSel_) drawPanel(r.x, r.y, r.w, r.h);
        drawText(labels[i], kViewMid, r.y + 4, 2, i == pauseSel_ ? kAccent : kValue, 0);
    }
}

}  // namespace glove
