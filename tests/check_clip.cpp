/*
 * Playcat Sprite - tests/check_clip.cpp
 *
 * Host assertion program (no Arduino / ESP32 / u8g2 required). Compiles the
 * real library sources and walks through the acceptance cases of design doc
 * section 11.4 plus animation/sprite semantics:
 *
 *   - aligned and unaligned draws (X and Y not multiples of 8)
 *   - off-screen positions (top-left and bottom-right overflow)
 *   - non-multiple-of-8 sprite widths
 *   - all five draw modes verified pixel by pixel against an independent
 *     reference composition
 *   - guard bytes around the frame buffer prove there is no out-of-range
 *     access for every case above
 *   - multi-frame assets select the correct frame
 *   - layout/mode mismatch is rejected without touching the buffer
 *
 * Build (from the repository root):
 *   g++ -std=c++17 -Wall -Wextra -O2 -Isrc ^
 *       tests/check_clip.cpp src/SpriteComposer.cpp ^
 *       src/Animation.cpp -o check_clip.exe
 */

#include "SpriteComposer.h"
#include "Animation.h"
#include "Sprite.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include <functional>

static int g_checks = 0;
static bool g_blitFailed = false;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);              \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* verifyBlit returns void and reports through g_blitFailed. */
#define VERIFYBLIT(...)                                                      \
    do {                                                                     \
        verifyBlit(__VA_ARGS__);                                             \
        if (g_blitFailed) return 1;                                          \
    } while (0)

/* ------------------------------------------------------------------ */
/* Frame buffer with guard bytes on both ends                        */
/* ------------------------------------------------------------------ */

static const uint16_t SCR_W = 128;
static const uint16_t SCR_H = 64;
static const size_t GUARD = 16;
static const uint8_t GUARD_VALUE = 0xC3;

struct TestBuffer {
    std::vector<uint8_t> storage;
    FrameBuffer fb{};

    void init() {
        const size_t n = static_cast<size_t>(SCR_W) * (SCR_H / 8);
        storage.assign(n + 2 * GUARD, 0);
        fb.width = SCR_W;
        fb.height = SCR_H;
        fb.stride = SCR_W;
        fb.bytes = storage.data() + GUARD;
        fillGuards();
    }

    void fillGuards() {
        for (size_t i = 0; i < GUARD; ++i) {
            storage[i] = GUARD_VALUE;
            storage[storage.size() - 1 - i] = GUARD_VALUE;
        }
    }

    bool guardsIntact() const {
        for (size_t i = 0; i < GUARD; ++i) {
            if (storage[i] != GUARD_VALUE) return false;
            if (storage[storage.size() - 1 - i] != GUARD_VALUE) return false;
        }
        return true;
    }
};

/* ------------------------------------------------------------------ */
/* Deterministic test patterns and programmatic assets               */
/* ------------------------------------------------------------------ */

static uint8_t srcPattern(int sx, int sy, int frame) {
    return static_cast<uint8_t>(
        ((sx * sx * 3 + sy * sy * 5 + sx * sy * 7 + frame * 13 + 11) & 15) < 8);
}

static uint8_t maskPattern(int sx, int sy, int frame) {
    /* ~75% of the bits set; zero bits exercise the "preserve destination"
     * path of mask composition. */
    return static_cast<uint8_t>(((sx + sy * 3 + frame) & 3) != 0);
}

struct RawAsset {
    std::vector<uint8_t> bmp;
    std::vector<uint8_t> msk;
    SpriteAsset asset{};
};

static void fillPlane(uint8_t* dst, int w, int h, int frames,
                      uint8_t (*pattern)(int, int, int), int frameOffset = 0) {
    const int bpr = (w + 7) / 8;
    for (int f = 0; f < frames; ++f) {
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                if (pattern(x, y, frameOffset + f)) {
                    dst[f * bpr * h + y * bpr + (x >> 3)] |=
                        static_cast<uint8_t>(1u << (x & 7));
                }
            }
        }
    }
}

static RawAsset makeAsset(int w, int h, int frames, AssetLayout layout,
                          uint16_t frameDuration = 120) {
    RawAsset ra;
    const int frameSize = ((w + 7) / 8) * h;

    switch (layout) {
    case ASSET_PLAIN:
        ra.bmp.assign(static_cast<size_t>(frames) * frameSize, 0);
        fillPlane(ra.bmp.data(), w, h, frames, srcPattern);
        ra.asset.mask = nullptr;
        break;
    case ASSET_EXTERNAL_MASK:
        ra.bmp.assign(static_cast<size_t>(frames) * frameSize, 0);
        ra.msk.assign(static_cast<size_t>(frames) * frameSize, 0);
        fillPlane(ra.bmp.data(), w, h, frames, srcPattern);
        fillPlane(ra.msk.data(), w, h, frames, maskPattern);
        ra.asset.mask = ra.msk.data();
        break;
    case ASSET_PLUS_MASK: {
        /* Interleaved: [frame0 bmp | frame0 mask | frame1 bmp | ...] */
        ra.bmp.assign(static_cast<size_t>(frames) * frameSize * 2, 0);
        for (int f = 0; f < frames; ++f) {
            fillPlane(ra.bmp.data() + f * frameSize * 2, w, h, 1, srcPattern, f);
            fillPlane(ra.bmp.data() + f * frameSize * 2 + frameSize, w, h, 1,
                      maskPattern, f);
        }
        ra.asset.mask = ra.bmp.data();
        break;
    }
    }

    ra.asset.width = static_cast<uint8_t>(w);
    ra.asset.height = static_cast<uint8_t>(h);
    ra.asset.frameCount = static_cast<uint8_t>(frames);
    ra.asset.layout = layout;
    ra.asset.bitmap = ra.bmp.data();
    ra.asset.frameDuration = frameDuration;
    return ra;
}

/* ------------------------------------------------------------------ */
/* Independent per-pixel reference composition                       */
/* ------------------------------------------------------------------ */

static uint8_t expectedPixel(uint8_t base, int sx, int sy, int frame,
                             SpriteMode mode) {
    const uint8_t s = srcPattern(sx, sy, frame);
    switch (mode) {
    case SPRITE_OVERWRITE: return s;
    case SPRITE_SELF_MASKED: return static_cast<uint8_t>(base | s);
    case SPRITE_ERASE: return static_cast<uint8_t>(base & static_cast<uint8_t>(~s) & 1);
    case SPRITE_EXTERNAL_MASK:
    case SPRITE_PLUS_MASK: {
        const uint8_t m = maskPattern(sx, sy, frame);
        return static_cast<uint8_t>((base & static_cast<uint8_t>(~m) & 1) | (s & m));
    }
    }
    return base;
}

/* Draw into t and verify every screen pixel, then the guard bytes.
 * flip mirrors the reference source coordinates before composing. */
static void verifyBlit(TestBuffer& t, const RawAsset& ra, uint8_t frame,
                       SpriteMode mode, int x, int y,
                       const std::function<uint8_t(int, int)>& base,
                       SpriteFlip flip = SPRITE_FLIP_NONE) {
    g_blitFailed = false;
    const int w = ra.asset.width;
    const int h = ra.asset.height;

    t.init();
    for (int py = 0; py < SCR_H; ++py) {
        for (int px = 0; px < SCR_W; ++px) {
            t.fb.setPixel(px, py, base(px, py));
        }
    }
    const bool accepted = blitClipped(t.fb, static_cast<int16_t>(x),
                                      static_cast<int16_t>(y), ra.asset, frame,
                                      mode, flip);
    ++g_checks;
    if (!accepted) {
        std::printf("FAIL: blit rejected (mode=%d pos=(%d,%d) line %d)\n",
                    static_cast<int>(mode), x, y, __LINE__);
        g_blitFailed = true;
        return;
    }

    for (int py = 0; py < SCR_H; ++py) {
        for (int px = 0; px < SCR_W; ++px) {
            const int sx = px - x;
            const int sy = py - y;
            const uint8_t got = t.fb.getPixel(static_cast<uint16_t>(px),
                                              static_cast<uint16_t>(py));
            uint8_t want;
            if (sx >= 0 && sx < w && sy >= 0 && sy < h) {
                /* Mirror the reference lookup to match the flip. */
                const int rsx =
                    (flip == SPRITE_FLIP_H || flip == SPRITE_FLIP_HV) ? w - 1 - sx : sx;
                const int rsy =
                    (flip == SPRITE_FLIP_V || flip == SPRITE_FLIP_HV) ? h - 1 - sy : sy;
                want = expectedPixel(base(px, py), rsx, rsy, frame, mode);
            } else {
                want = base(px, py);
            }
            ++g_checks;
            if (got != want) {
                std::printf(
                    "FAIL: pixel (%d,%d) mode=%d pos=(%d,%d): got %u want %u\n",
                    px, py, static_cast<int>(mode), x, y, got, want);
                g_blitFailed = true;
                return;
            }
        }
    }
    ++g_checks;
    if (!t.guardsIntact()) {
        std::printf("FAIL: guard bytes overwritten (line %d)\n", __LINE__);
        g_blitFailed = true;
    }
}

static uint8_t baseZero(int, int) { return 0; }
static uint8_t baseChecker(int px, int py) { return static_cast<uint8_t>((px ^ py) & 1); }

/* ------------------------------------------------------------------ */
/* Mock renderer for Sprite integration                              */
/* ------------------------------------------------------------------ */

struct MockRenderer : public SpriteRenderer {
    int calls = 0;
    int16_t lx = 0, ly = 0;
    const SpriteAsset* la = nullptr;
    uint8_t lf = 0;
    SpriteMode lm = SPRITE_OVERWRITE;
    SpriteFlip lflip = SPRITE_FLIP_NONE;

    void draw(int16_t x, int16_t y, const SpriteAsset& asset, uint8_t frame,
              SpriteMode mode, SpriteFlip flip) override {
        ++calls;
        lx = x; ly = y; la = &asset; lf = frame; lm = mode; lflip = flip;
    }
};

/* ------------------------------------------------------------------ */
/* Tests                                                             */
/* ------------------------------------------------------------------ */

static int testBlit() {
    TestBuffer t;

    /* 11.4 case 1: aligned at origin */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 0, 0, baseZero);
    }
    /* 11.4 case 2: fully unaligned */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 5, 13, baseZero);
    }
    /* 11.4 case 3: top-left overflow, negative coordinates */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, -10, -3, baseZero);
    }
    /* 11.4 case 4: bottom-right overflow */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 121, 60, baseZero);
    }
    /* 11.4 case 5: non-multiple-of-8 width, on and off screen */
    {
        RawAsset ra = makeAsset(12, 10, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 3, 11, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, -1, -2, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 120, 58, baseChecker);
    }
    /* Modes against a checkerboard background */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_SELF_MASKED, 7, 5, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_ERASE, 7, 5, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 7, 5, baseChecker);
    }
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_EXTERNAL_MASK);
    VERIFYBLIT(t, ra, 0, SPRITE_EXTERNAL_MASK, 9, 2, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_EXTERNAL_MASK, -7, 33, baseChecker);
    }
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLUS_MASK);
    VERIFYBLIT(t, ra, 0, SPRITE_PLUS_MASK, 30, 25, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_PLUS_MASK, 119, -1, baseChecker);
    }
    /* Multi-frame: every mode must pick the requested frame's pattern */
    {
        RawAsset ra = makeAsset(16, 16, 3, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 2, SPRITE_OVERWRITE, 40, 9, baseZero);
        RawAsset rm = makeAsset(16, 16, 3, ASSET_PLUS_MASK);
    VERIFYBLIT(t, rm, 1, SPRITE_PLUS_MASK, 64, 40, baseChecker);
    }
    /* Degenerate sizes at the extreme corners */
    {
        RawAsset ra = makeAsset(1, 1, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 0, 0, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 127, 63, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 127, 0, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 0, 63, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, -1, -1, baseChecker);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 128, 64, baseChecker); /* fully out */
    }
    /* Sprites larger than the screen */
    {
        RawAsset ra = makeAsset(32, 32, 1, ASSET_PLAIN);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, 100, 40, baseZero);
    VERIFYBLIT(t, ra, 0, SPRITE_OVERWRITE, -20, -20, baseZero);
    }

    /* Mode/layout mismatch is rejected, buffer untouched */
    {
        TestBuffer tb;
        tb.init();
        RawAsset plain = makeAsset(16, 16, 2, ASSET_PLAIN);
        RawAsset ext = makeAsset(16, 16, 2, ASSET_EXTERNAL_MASK);
        RawAsset plus = makeAsset(16, 16, 2, ASSET_PLUS_MASK);

        std::vector<uint8_t> before(tb.fb.bytes,
                                    tb.fb.bytes + SCR_W * (SCR_H / 8));

        CHECK(!blitClipped(tb.fb, 10, 10, plain.asset, 0, SPRITE_EXTERNAL_MASK),
              "EXTERNAL_MASK mode must reject PLAIN asset");
        CHECK(!blitClipped(tb.fb, 10, 10, plain.asset, 0, SPRITE_PLUS_MASK),
              "PLUS_MASK mode must reject PLAIN asset");
        CHECK(!blitClipped(tb.fb, 10, 10, ext.asset, 0, SPRITE_PLUS_MASK),
              "PLUS_MASK mode must reject EXTERNAL_MASK asset");
        CHECK(!blitClipped(tb.fb, 10, 10, plus.asset, 0, SPRITE_EXTERNAL_MASK),
              "EXTERNAL_MASK mode must reject PLUS_MASK asset");
        CHECK(!blitClipped(tb.fb, 10, 10, plain.asset, 5, SPRITE_OVERWRITE),
              "out-of-range frame must be rejected");
        CHECK(!blitClipped(tb.fb, 10, 10, plain.asset, 2, SPRITE_OVERWRITE),
              "frame == frameCount must be rejected");

        std::vector<uint8_t> after(tb.fb.bytes,
                                   tb.fb.bytes + SCR_W * (SCR_H / 8));
        CHECK(before == after, "rejected blits must not touch the buffer");
        CHECK(tb.guardsIntact(), "guards intact after rejects");

        /* Mask modes accept matching layouts with plain modes too */
        CHECK(blitClipped(tb.fb, 0, 0, plus.asset, 0, SPRITE_OVERWRITE),
              "OVERWRITE accepts PLUS_MASK asset");
    }
    std::printf("blit checks done (%d assertions)\n", g_checks);
    return 0;
}

static int testFlip() {
    TestBuffer t;

    /* All four flips x all three layout families, on and off screen.
     * verifyBlit's reference mirrors BOTH bitmap and mask lookups, so a
     * mask that is not flipped in register with its bitmap fails here. */
    {
        RawAsset plain = makeAsset(16, 16, 2, ASSET_PLAIN);
        VERIFYBLIT(t, plain, 0, SPRITE_OVERWRITE, 20, 10, baseZero, SPRITE_FLIP_H);
        VERIFYBLIT(t, plain, 1, SPRITE_SELF_MASKED, 20, 10, baseChecker, SPRITE_FLIP_V);
        VERIFYBLIT(t, plain, 0, SPRITE_ERASE, -6, 7, baseChecker, SPRITE_FLIP_HV);
        VERIFYBLIT(t, plain, 1, SPRITE_OVERWRITE, 118, 55, baseChecker, SPRITE_FLIP_H);
    }
    {
        RawAsset ext = makeAsset(12, 10, 2, ASSET_EXTERNAL_MASK);
        VERIFYBLIT(t, ext, 0, SPRITE_EXTERNAL_MASK, 30, 20, baseChecker, SPRITE_FLIP_H);
        VERIFYBLIT(t, ext, 1, SPRITE_EXTERNAL_MASK, -4, -3, baseChecker, SPRITE_FLIP_V);
        VERIFYBLIT(t, ext, 0, SPRITE_EXTERNAL_MASK, 119, 58, baseChecker, SPRITE_FLIP_HV);
    }
    {
        RawAsset plus = makeAsset(12, 10, 2, ASSET_PLUS_MASK);
        VERIFYBLIT(t, plus, 1, SPRITE_PLUS_MASK, 8, 30, baseChecker, SPRITE_FLIP_H);
        VERIFYBLIT(t, plus, 0, SPRITE_PLUS_MASK, 60, -5, baseChecker, SPRITE_FLIP_HV);
    }
    /* Odd (non-symmetric) sizes: flip must map exactly, no off-by-one */
    {
        RawAsset odd = makeAsset(13, 11, 1, ASSET_PLAIN);
        VERIFYBLIT(t, odd, 0, SPRITE_OVERWRITE, 5, 13, baseChecker, SPRITE_FLIP_H);
        VERIFYBLIT(t, odd, 0, SPRITE_OVERWRITE, 5, 13, baseChecker, SPRITE_FLIP_V);
        VERIFYBLIT(t, odd, 0, SPRITE_OVERWRITE, 5, 13, baseChecker, SPRITE_FLIP_HV);
    }
    /* Involution check: blit(H) at (px,py) must equal blit(NONE) at the
     * mirrored column. (Note: blitting H twice does NOT restore the
     * original - each call reads the raw asset - so the assert compares
     * pixels pairwise instead of stacking draws.) */
    {
        RawAsset ra = makeAsset(16, 16, 1, ASSET_PLAIN);
        TestBuffer a, b;
        a.init();
        b.init();
        blitClipped(a.fb, 40, 20, ra.asset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_NONE);
        blitClipped(b.fb, 40, 20, ra.asset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_H);
        for (int sy = 0; sy < 16; ++sy) {
            for (int sx = 0; sx < 16; ++sx) {
                ++g_checks;
                if (a.fb.getPixel(40 + sx, 20 + sy) !=
                    b.fb.getPixel(40 + (15 - sx), 20 + sy)) {
                    std::printf("FAIL: H flip is not an involution at (%d,%d)\n",
                                sx, sy);
                    return 1;
                }
            }
        }
        /* V flip: vertical mirror, pairwise */
        b.init();
        blitClipped(b.fb, 40, 20, ra.asset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_V);
        for (int sy = 0; sy < 16; ++sy) {
            for (int sx = 0; sx < 16; ++sx) {
                ++g_checks;
                if (a.fb.getPixel(40 + sx, 20 + sy) !=
                    b.fb.getPixel(40 + sx, 20 + (15 - sy))) {
                    std::printf("FAIL: V flip is not an involution at (%d,%d)\n",
                                sx, sy);
                    return 1;
                }
            }
        }
    }
    std::printf("flip checks done (%d assertions)\n", g_checks);
    return 0;
}

static int testStress() {
    /* Deterministic pseudo-random sweep of positions, sizes and modes. */
    TestBuffer t;
    const SpriteMode modes[] = {SPRITE_OVERWRITE, SPRITE_SELF_MASKED,
                                SPRITE_ERASE, SPRITE_EXTERNAL_MASK,
                                SPRITE_PLUS_MASK};
    const AssetLayout layouts[] = {ASSET_PLAIN, ASSET_EXTERNAL_MASK,
                                   ASSET_PLUS_MASK};
    uint32_t seed = 0x12345678u;
    auto lcg = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return seed;
    };

    for (int i = 0; i < 60; ++i) {
        const int mi = static_cast<int>(lcg() % 5);
        const int li = (mi >= 3) ? (mi == 3 ? 1 : 2)
                                 : static_cast<int>(lcg() % 3);
        const int w = 1 + static_cast<int>(lcg() % 33);
        const int h = 1 + static_cast<int>(lcg() % 33);
        const int frames = 1 + static_cast<int>(lcg() % 3);
        const int frame = static_cast<int>(lcg() % frames);
        const int x = static_cast<int>(lcg() % 209) - 40;
        const int y = static_cast<int>(lcg() % 145) - 40;
        const bool checker = (lcg() & 1) != 0;

        RawAsset ra = makeAsset(w, h, frames, layouts[li]);
    VERIFYBLIT(t, ra, static_cast<uint8_t>(frame), modes[mi], x, y,
                   checker ? baseChecker : baseZero);
    }
    std::printf("stress checks done (%d assertions)\n", g_checks);
    return 0;
}

static int testAnimation() {
    Animation a;

    /* Single-frame asset never plays (guards the divide-free update) */
    a.begin(1, 100);
    a.play();
    CHECK(!a.isPlaying(), "single-frame animation does not play");
    a.update(1000);
    CHECK(a.getFrame() == 0, "single-frame animation stays at frame 0");

    /* Basic advance, loop wrap-around */
    a.begin(4, 100);
    a.setLoop(true);
    CHECK(!a.isPlaying(), "starts paused");
    a.update(1000); /* paused: no movement */
    CHECK(a.getFrame() == 0, "paused animation does not advance");
    a.play();
    CHECK(a.isPlaying(), "playing after play()");
    a.update(250);
    CHECK(a.getFrame() == 2, "250ms at 100ms/frame -> frame 2");
    a.update(50);
    CHECK(a.getFrame() == 3, "carry-over 50 + 50 -> frame 3");
    a.update(100);
    CHECK(a.getFrame() == 0, "loop wraps to frame 0");

    /* Huge dt fast-forward does not hang and lands on the right frame */
    a.update(100000);
    /* 100000 % (100*4) = 0 -> frame stays, no crash; just ensure bounded */
    CHECK(a.isPlaying(), "still playing after huge dt");
    a.update(95);
    a.update(10); /* 95+10 = 105 -> one frame */
    CHECK(a.getFrame() == 1, "fast-forward keeps correct phase");

    /* Non-loop finishes at the last frame */
    a.reset();
    a.setLoop(false);
    a.play();
    a.update(400);
    CHECK(a.getFrame() == 3, "non-loop stops at last frame");
    CHECK(!a.isPlaying(), "non-loop not playing after finish");
    CHECK(a.isFinished(), "non-loop finished flag set");

    /* play() after a non-loop finish replays from frame 0 */
    a.play();
    CHECK(a.isPlaying() && !a.isFinished(), "play() after finish restarts");
    CHECK(a.getFrame() == 0, "play() after finish rewinds to frame 0");
    a.update(99);
    CHECK(a.getFrame() == 0, "replay starts with no carried time");
    a.update(1);
    CHECK(a.getFrame() == 1, "replay advances normally");
    a.update(1000);
    CHECK(a.getFrame() == 3 && a.isFinished(), "replayed run finishes at last frame again");
    CHECK(!a.isPlaying(), "replayed run stops playing again");

    /* Pause holds the frame; play resumes */
    a.reset();
    a.setLoop(true);
    a.play();
    a.update(150);
    a.pause();
    CHECK(a.getFrame() == 1, "paused at frame 1");
    a.update(500);
    CHECK(a.getFrame() == 1, "pause blocks update");
    a.play();
    a.update(100);
    CHECK(a.getFrame() == 2, "resume continues from held frame");

    /* stop rewinds */
    a.stop();
    CHECK(a.getFrame() == 0 && !a.isPlaying(), "stop rewinds to frame 0");

    /* setFrameRate clamp: 0 is promoted to 1 */
    a.begin(2, 0);
    CHECK(a.getFrameDuration() == 1, "frameDuration clamped to >= 1");
    a.setFrameRate(0);
    CHECK(a.getFrameDuration() == 1, "setFrameRate(0) clamped to 1");

    /* setFrame jumps and clears elapsed */
    a.begin(3, 100);
    a.setLoop(true);
    a.play();
    a.update(150);
    CHECK(a.getFrame() == 1, "advanced to frame 1");
    a.setFrame(2);
    CHECK(a.getFrame() == 2, "setFrame jumps");
    a.update(50);
    CHECK(a.getFrame() == 2, "setFrame cleared the elapsed carry");

    std::printf("animation checks done (%d assertions)\n", g_checks);
    return 0;
}

static int testSprite() {
    RawAsset ra = makeAsset(16, 16, 4, ASSET_PLUS_MASK);
    Sprite s;
    MockRenderer r;

    /* Hidden by default? No: visible, but assetless draw is a no-op. */
    s.draw(r);
    CHECK(r.calls == 0, "sprite without asset does not draw");

    s.setAsset(&ra.asset);
    CHECK(s.getAsset() == &ra.asset, "asset adopted");
    CHECK(!s.isPlaying(), "setAsset resets animation");
    CHECK(s.getFrame() == 0, "starts at frame 0");
    CHECK(s.getMode() == SPRITE_OVERWRITE, "default mode OVERWRITE");

    s.setPosition(10, 20);
    s.setMode(SPRITE_PLUS_MASK);
    s.setVisible(true);

    s.draw(r);
    CHECK(r.calls == 1, "draw forwards to renderer");
    CHECK(r.lx == 10 && r.ly == 20, "position forwarded");
    CHECK(r.la == &ra.asset && r.lf == 0 && r.lm == SPRITE_PLUS_MASK,
          "asset/frame/mode forwarded");
    CHECK(r.lflip == SPRITE_FLIP_NONE, "flip defaults to NONE");

    /* setFlip reaches the renderer and composes with the mode */
    s.setFlip(SPRITE_FLIP_H);
    s.draw(r);
    CHECK(r.lflip == SPRITE_FLIP_H, "flip forwarded to renderer");
    s.setFlip(SPRITE_FLIP_HV);

    /* Animation advances and the frame reaches the renderer */
    s.play();
    s.update(300); /* asset default 120ms -> 2 advances -> frame 2 */
    CHECK(s.getFrame() == 2, "sprite animation advanced");
    s.draw(r);
    CHECK(r.lf == 2, "renderer sees animated frame");

    /* Visibility gate */
    const int callsBefore = r.calls;
    s.setVisible(false);
    s.draw(r);
    CHECK(r.calls == callsBefore, "hidden sprite does not draw");
    s.setVisible(true);

    /* setFrame pauses the animation */
    s.setFrame(1);
    CHECK(!s.isPlaying(), "setFrame pauses animation");
    s.update(1000);
    CHECK(s.getFrame() == 1, "paused sprite does not advance");

    /* Custom frame rate override */
    s.setAnimation(1); /* clamped to 1ms */
    s.play();
    s.update(1);
    CHECK(s.getFrame() == 2, "custom 1ms frame rate advances");

    /* Non-loop finish propagates */
    s.setLoop(false);
    s.stop();
    s.play();
    s.update(10000);
    CHECK(s.isFinished(), "sprite reports finished");

    /* play() after the finish replays the sprite from frame 0 */
    s.play();
    CHECK(s.getFrame() == 0 && s.isPlaying() && !s.isFinished(),
          "sprite play() after finish rewinds and restarts");
    s.update(1); /* frame interval is still the 1ms set above */
    CHECK(s.getFrame() == 1, "sprite replay advances normally");

    std::printf("sprite checks done (%d assertions)\n", g_checks);
    return 0;
}

int main() {
    if (testBlit() != 0) return 1;
    if (testFlip() != 0) return 1;
    if (testStress() != 0) return 1;
    if (testAnimation() != 0) return 1;
    if (testSprite() != 0) return 1;
    std::printf("ALL CHECKS PASSED (%d checks)\n", g_checks);
    return 0;
}
