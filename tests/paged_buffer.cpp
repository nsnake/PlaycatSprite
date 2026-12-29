/*
 * Playcat Sprite - tests/paged_buffer.cpp
 *
 * Host test for page/half-buffer ("1"/"2") support in U8g2SpriteRenderer.
 * A minimal U8g2 stub (tests/stub/U8g2lib.h) stands in for the real
 * library; the test simulates u8g2's picture loop by advancing
 * tile_curr_row by tile_buf_height per pass and refilling the window
 * with the corresponding slice of a background pattern each pass (what
 * u8g2's own draw procedures would produce for that page).
 *
 * For every case the page-by-page assembled image must be byte-identical
 * to drawing the same sprite into a full frame buffer in one blit.
 * Sentinel tails/guards around the simulated tile buffer prove the
 * adapter never writes outside the current window (the old full-buffer
 * assumption would have overrun a "_1_" buffer immediately).
 *
 * Covers: tile heights 1, 2, 3 and full; display heights that are and
 * are not multiples of 8 (last-window clamping); negative/off-screen
 * positions; sprites crossing page boundaries; all five modes and all
 * flips; plain/external/plus layouts; hasFullBuffer/needsPictureLoop.
 *
 * Build (from the repository root):
 *   g++ -std=c++11 -Wall -Wextra -O2 -Isrc -Itests/stub \
 *       tests/paged_buffer.cpp src/U8g2SpriteRenderer.cpp \
 *       src/SpriteComposer.cpp src/Animation.cpp -o paged_buffer
 */

#include "U8g2SpriteRenderer.h"
#include "Sprite.h"

#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);              \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

/* Deterministic LCG so failures reproduce exactly. */
static uint32_t g_seed = 0x1BADB002u;
static uint32_t rnd() {
    g_seed = g_seed * 1664525u + 1013904223u;
    return (g_seed >> 16) & 0x7FFFu;
}

/* ------------------------------------------------------------------ */
/* Asset construction (mirrors the layouts in SpriteAsset.h)          */
/* ------------------------------------------------------------------ */

struct TestAsset {
    std::vector<uint8_t> bmp;
    std::vector<uint8_t> msk;
    std::vector<uint8_t> plus;
    SpriteAsset asset{};
};

static void buildAsset(TestAsset& t, AssetLayout layout, uint8_t w, uint8_t h,
                       uint8_t frames) {
    const int bpr = (w + 7) / 8;
    const int fsize = bpr * h;
    t.bmp.assign(static_cast<size_t>(frames * fsize), 0);
    t.msk.assign(static_cast<size_t>(frames * fsize), 0);
    for (size_t i = 0; i < t.bmp.size(); ++i) t.bmp[i] = (uint8_t)rnd();
    for (size_t i = 0; i < t.msk.size(); ++i) t.msk[i] = (uint8_t)rnd();
    t.plus.assign(static_cast<size_t>(frames * 2 * fsize), 0);
    for (int f = 0; f < frames; ++f) { /* [frame bmp | frame mask] pairs */
        std::memcpy(&t.plus[f * 2 * fsize], &t.bmp[f * fsize], fsize);
        std::memcpy(&t.plus[f * 2 * fsize + fsize], &t.msk[f * fsize], fsize);
    }
    t.asset.width = w;
    t.asset.height = h;
    t.asset.frameCount = frames;
    t.asset.layout = layout;
    t.asset.frameDuration = 120;
    switch (layout) {
    case ASSET_PLAIN:
        t.asset.bitmap = t.bmp.data();
        t.asset.mask = nullptr;
        break;
    case ASSET_EXTERNAL_MASK:
        t.asset.bitmap = t.bmp.data();
        t.asset.mask = t.msk.data();
        break;
    case ASSET_PLUS_MASK:
        t.asset.bitmap = t.plus.data();
        t.asset.mask = t.plus.data(); /* ignored for PLUS, per library docs */
        break;
    }
}

/* ------------------------------------------------------------------ */
/* One paged-vs-full comparison                                       */
/* ------------------------------------------------------------------ */

static const size_t GUARD = 16;
static const uint8_t GUARD_VALUE = 0xC3;
static const uint8_t TAIL_VALUE = 0x5A;

struct Geo {
    uint16_t w, h;
    uint8_t tileH;
};

static void runCase(const Geo& g, int16_t x, int16_t y, TestAsset& t,
                    SpriteMode mode, SpriteFlip flip, uint8_t frame) {
    const uint16_t W = g.w, H = g.h;
    const uint16_t stride = W;
    const uint16_t tileRows = (uint16_t)((H + 7) / 8);
    const size_t fullBytes = (size_t)stride * tileRows;

    /* Background pattern (what u8g2 draw* would produce per page). */
    std::vector<uint8_t> bg(fullBytes);
    for (size_t i = 0; i < fullBytes; ++i) bg[i] = (uint8_t)rnd();

    /* Reference: one full-buffer blit. */
    std::vector<uint8_t> ref = bg;
    FrameBuffer full{};
    full.width = W;
    full.height = H;
    full.stride = stride;
    full.bytes = ref.data();
    const bool refOk = blitClipped(full, x, y, t.asset, frame, mode, flip);
    CHECK(refOk, "reference blit unexpectedly rejected");

    /* Paged: simulate the picture loop through the real renderer. */
    U8G2 stub;
    stub.u8g2.disp_width = W;
    stub.u8g2.disp_height = H;
    stub.u8g2.tile_width = (uint16_t)(W / 8);
    stub.u8g2.tile_buf_height = g.tileH;
    U8g2SpriteRenderer renderer(stub);

    const size_t winCap = (size_t)stride * g.tileH;
    std::vector<uint8_t> winStore(winCap + 2 * GUARD, GUARD_VALUE);
    uint8_t* win = winStore.data() + GUARD;
    stub.u8g2.tile_buf_ptr = win;

    std::vector<uint8_t> assembled = bg;
    for (uint16_t curr = 0; curr < tileRows; curr += g.tileH) {
        const uint16_t winTop = (uint16_t)(curr * 8);
        uint16_t winH = (uint16_t)(g.tileH * 8);
        if (winH > H - winTop) winH = (uint16_t)(H - winTop);
        const size_t winBytes = (size_t)((winH + 7) / 8) * stride;

        /* Refill window with this page's background; tail sentinel
         * beyond the window must survive the draw untouched. */
        std::memset(win, TAIL_VALUE, winCap);
        std::memcpy(win, &assembled[(size_t)curr * stride], winBytes);

        stub.u8g2.tile_curr_row = (uint8_t)curr; /* firstPage/nextPage */
        renderer.draw(x, y, t.asset, frame, mode, flip);

        std::memcpy(&assembled[(size_t)curr * stride], win, winBytes);

        bool tailOk = true;
        for (size_t i = winBytes; i < winCap; ++i) {
            if (win[i] != TAIL_VALUE) tailOk = false;
        }
        ++g_checks;
        if (!tailOk) {
            ++g_failures;
            std::printf("FAIL: write outside page window "
                        "(W=%u H=%u tileH=%u curr=%u winTop=%u)\n",
                        W, H, g.tileH, curr, winTop);
        }
        bool guardsOk = true;
        for (size_t i = 0; i < GUARD; ++i) {
            if (winStore[i] != GUARD_VALUE ||
                winStore[winStore.size() - 1 - i] != GUARD_VALUE) {
                guardsOk = false;
            }
        }
        ++g_checks;
        if (!guardsOk) {
            ++g_failures;
            std::printf("FAIL: guard bytes overwritten "
                        "(W=%u H=%u tileH=%u curr=%u)\n", W, H, g.tileH, curr);
        }
    }

    ++g_checks;
    if (std::memcmp(ref.data(), assembled.data(), fullBytes) != 0) {
        ++g_failures;
        std::printf("FAIL: paged != full (W=%u H=%u tileH=%u x=%d y=%d "
                    "w=%u h=%u frames=%u frame=%u mode=%d flip=%d layout=%d)\n",
                    W, H, g.tileH, x, y, t.asset.width, t.asset.height,
                    t.asset.frameCount, frame, (int)mode, (int)flip,
                    (int)t.asset.layout);
    }
}

/* ------------------------------------------------------------------ */

static void testBufferQueries() {
    U8G2 stub;
    stub.u8g2.disp_width = 128;
    stub.u8g2.disp_height = 64;
    U8g2SpriteRenderer r(stub);

    stub.u8g2.tile_buf_height = 8; /* "_F_" */
    CHECK(r.hasFullBuffer(), "_F_ (tileH=8 on 64 rows) must be full");
    CHECK(!r.needsPictureLoop(), "_F_ must not need the picture loop");

    stub.u8g2.tile_buf_height = 1; /* "_1_" */
    CHECK(!r.hasFullBuffer(), "_1_ (tileH=1) must not be full");
    CHECK(r.needsPictureLoop(), "_1_ must need the picture loop");

    stub.u8g2.tile_buf_height = 3; /* half buffer, 24 of 64 rows */
    CHECK(!r.hasFullBuffer(), "tileH=3 on 64 rows must not be full");
    CHECK(r.needsPictureLoop(), "tileH=3 must need the picture loop");

    stub.u8g2.disp_height = 24;
    stub.u8g2.tile_buf_height = 3; /* exactly covers 24 rows */
    CHECK(r.hasFullBuffer(), "tileH=3 on 24 rows must be full");
    CHECK(!r.needsPictureLoop(), "tileH=3 on 24 rows must not need loop");
}

static void testCurrRowPastEnd() {
    /* tile_curr_row left at/after the last row (e.g. right after a
     * finished picture loop): draw must be a harmless no-op. */
    U8G2 stub;
    stub.u8g2.disp_width = 32;
    stub.u8g2.disp_height = 64;
    stub.u8g2.tile_width = 4;
    stub.u8g2.tile_buf_height = 1;
    stub.u8g2.tile_curr_row = 8; /* one past the last tile row */
    U8g2SpriteRenderer r(stub);

    std::vector<uint8_t> buf(32 + 2 * GUARD, GUARD_VALUE);
    uint8_t* win = buf.data() + GUARD;
    std::memset(win, TAIL_VALUE, 32);
    stub.u8g2.tile_buf_ptr = win;

    TestAsset t;
    buildAsset(t, ASSET_PLAIN, 8, 8, 1);
    r.draw(0, 0, t.asset, 0, SPRITE_OVERWRITE);
    bool untouched = true;
    for (size_t i = 0; i < 32; ++i) untouched = untouched && (win[i] == TAIL_VALUE);
    for (size_t i = 0; i < GUARD; ++i) {
        untouched = untouched && buf[i] == GUARD_VALUE &&
                    buf[buf.size() - 1 - i] == GUARD_VALUE;
    }
    CHECK(untouched, "draw with tile_curr_row past the end touched memory");
}

static void testSpriteLevel() {
    /* Sprite::draw through the paged renderer, sprite crossing a page
     * boundary (y=28, h=16 spans pages 3..5 in an "_1_" 128x64 setup). */
    static const uint8_t bmp[32] = {
        0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81,
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
        0x00, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x00,
        0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55,
    };
    const SpriteAsset asset = {8, 16, 2, ASSET_PLAIN, bmp, nullptr, 120};

    Sprite sprite;
    sprite.setAsset(&asset);
    sprite.setPosition(60, 28);
    sprite.setMode(SPRITE_SELF_MASKED);
    sprite.setFrame(1);

    U8G2 stub;
    stub.u8g2.disp_width = 128;
    stub.u8g2.disp_height = 64;
    stub.u8g2.tile_width = 16;
    stub.u8g2.tile_buf_height = 1;
    U8g2SpriteRenderer renderer(stub);

    std::vector<uint8_t> ref(128 * 8, 0), assembled(128 * 8, 0);
    FrameBuffer full{};
    full.width = 128; full.height = 64; full.stride = 128; full.bytes = ref.data();
    CHECK(blitClipped(full, 60, 28, asset, 1, SPRITE_SELF_MASKED),
          "sprite-level reference blit rejected");

    std::vector<uint8_t> win(128);
    stub.u8g2.tile_buf_ptr = win.data();
    /* Full picture loop over the 8 pages of the "_1_" setup. */
    for (uint16_t curr = 0; curr < 8; ++curr) {
        std::memset(win.data(), 0, win.size());
        stub.u8g2.tile_curr_row = (uint8_t)curr;
        sprite.draw(renderer);
        std::memcpy(&assembled[(size_t)curr * 128], win.data(), 128);
    }
    CHECK(std::memcmp(ref.data(), assembled.data(), ref.size()) == 0,
          "Sprite-level paged draw != full draw");
}

int main() {
    testBufferQueries();
    testCurrRowPastEnd();
    testSpriteLevel();

    static const Geo geos[] = {
        {32, 24, 1}, {32, 24, 2}, {32, 24, 3}, {32, 24, 4}, /* 4 > 3 tile rows: full */
        {24, 33, 1}, {24, 33, 2}, {24, 33, 4},              /* 33: last window = 1 row */
        {24, 27, 2}, {24, 27, 3},                           /* 27: odd height */
        {128, 64, 1}, {128, 64, 2}, {128, 64, 3}, {128, 64, 8},
    };
    static const int TRIALS_PER_GEO = 120;

    for (size_t gi = 0; gi < sizeof(geos) / sizeof(geos[0]); ++gi) {
        const Geo& g = geos[gi];
        for (int trial = 0; trial < TRIALS_PER_GEO; ++trial) {
            TestAsset t;
            const uint8_t w = (uint8_t)(1 + rnd() % 20);
            const uint8_t h = (uint8_t)(1 + rnd() % 20);
            const uint8_t frames = (uint8_t)(1 + rnd() % 3);
            const AssetLayout layout = (AssetLayout)(rnd() % 3);
            buildAsset(t, layout, w, h, frames);

            SpriteMode mode;
            if (layout == ASSET_EXTERNAL_MASK && trial % 3 == 0) {
                mode = SPRITE_EXTERNAL_MASK;
            } else if (layout == ASSET_PLUS_MASK && trial % 3 == 1) {
                mode = SPRITE_PLUS_MASK;
            } else {
                mode = (SpriteMode)(rnd() % 3); /* OVERWRITE/SELF_MASKED/ERASE */
            }
            const SpriteFlip flip = (SpriteFlip)(rnd() % 4);
            const int16_t x = (int16_t)((int)(rnd() % (g.w + w)) - (int)w + 1);
            const int16_t y = (int16_t)((int)(rnd() % (g.h + h)) - (int)h + 1);
            const uint8_t frame = (uint8_t)(rnd() % frames);
            runCase(g, x, y, t, mode, flip, frame);
        }
    }

    std::printf("%s (%d checks, %d failures)\n",
                g_failures == 0 ? "PAGED BUFFER TESTS PASSED" : "PAGED BUFFER TESTS FAILED",
                g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
