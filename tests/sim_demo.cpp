/*
 * Playcat Sprite - tests/sim_demo.cpp
 *
 * Simulator integration test + visual demo. Unlike check_clip.cpp this
 * program compiles the REAL U8g2SpriteRenderer (which had never been
 * compiled before) and runs against the real u8g2 SDL simulator stack,
 * catching any mismatch between the renderer's buffer wrapping and the
 * actual u8g2 full-buffer layout.
 *
 * Two modes:
 *   sim_demo.exe            -> self-test only, exits with a report
 *   sim_demo.exe --demo N   -> N frames of animated demo (default 240)
 *                              with sprites crossing all four screen edges
 *
 * Buffer notes (verified against the U8g2 SDL-simulator csrc linked here):
 *   u8g2_SetupBuffer_SDL_128x64_4 (the C++ wrapper's default begin()) uses
 *   tile_buf_height = 3 -> 24 pixel rows -> NOT a full buffer. The renderer
 *   draws into it window-wise: only the tile rows covered by the current
 *   picture-loop pass (tile_curr_row) are touched. The full-buffer setup
 *   u8g2_SetupBuffer_SDL_128x64 uses tile_buf_height = 8 and is used here
 *   explicitly for most checks; begin() is never called.
 */

#include <PlaycatSprite.h>

#include "U8g2lib.h"
#include "u8g2.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <thread>
#include <chrono>

static int g_fail = 0;

#define SIM_CHECK(cond, msg)                                                  \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::printf("FAIL: %s (line %d)\n", msg, __LINE__);               \
            ++g_fail;                                                         \
        }                                                                     \
    } while (0)

/* ------------------------------------------------------------------ */
/* Test assets (same row-major LSB-first XBM as the Arduino examples) */
/* ------------------------------------------------------------------ */

static const uint8_t diamondBitmap[8] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};
static const uint8_t diamondMask[8] = {
    /* row 1 has bit2 set although the bitmap has not: creates a
     * mask=1 / source=0 pixel for the "clears to black" assertion */
    0x00, 0x1C, 0x3C, 0x7E, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t diamondPlusMask[16] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,  /* frame 0 bitmap */
    0x00, 0x1C, 0x3C, 0x7E, 0x00, 0x00, 0x00, 0x00,  /* frame 0 mask   */
};
static const uint8_t pulseBitmap[16] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,  /* frame 0 */
    0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18, 0x00,  /* frame 1 */
};
/* 8x8 L-shape (non-symmetric) for flip assertions: column x=0 fully lit
 * plus the bottom row. LSB-first: 0x01 = leftmost pixel. */
static const uint8_t lShapeBitmap[8] = {
    0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0xFF,
};
static const SpriteAsset lShapeAsset = {
    8, 8, 1, ASSET_PLAIN, lShapeBitmap, nullptr, 120,
};

static const SpriteAsset diamondAsset = {
    8, 8, 1, ASSET_PLAIN, diamondBitmap, nullptr, 120,
};
static const SpriteAsset externalMaskAsset = {
    8, 8, 1, ASSET_EXTERNAL_MASK, diamondBitmap, diamondMask, 120,
};
static const SpriteAsset plusMaskAsset = {
    8, 8, 1, ASSET_PLUS_MASK, diamondPlusMask, diamondPlusMask, 120,
};
static const SpriteAsset pulseAsset = {
    8, 8, 2, ASSET_PLAIN, pulseBitmap, nullptr, 120,
};

/* ------------------------------------------------------------------ */
/* Buffer access helpers (read pixels straight from the u8g2 tile buf) */
/* ------------------------------------------------------------------ */

static uint8_t bufPixel(U8G2& u, uint16_t x, uint16_t y) {
    const u8g2_t* g = u.getU8g2();
    const uint16_t stride = u8g2_GetBufferTileWidth(g) * 8;
    const uint8_t* bytes = (const uint8_t*)u8g2_GetBufferPtr(g);
    return (bytes[(y >> 3) * stride + x] >> (y & 7)) & 1;
}

static bool bufAllZero(U8G2& u) {
    const u8g2_t* g = u.getU8g2();
    const size_t n = (size_t)u8g2_GetBufferTileWidth(g) * 8 *
                     u8g2_GetBufferTileHeight(g);
    const uint8_t* bytes = (const uint8_t*)u8g2_GetBufferPtr(g);
    for (size_t i = 0; i < n; ++i) {
        if (bytes[i] != 0) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Self-test                                                         */
/* ------------------------------------------------------------------ */

static int selfTest() {
    U8G2 u8g2; /* default-constructed, no setup yet */
    u8g2_SetupBuffer_SDL_128x64(u8g2.getU8g2(), &u8g2_cb_r0);
    u8g2.initDisplay();
    u8g2.setPowerSave(0);

    U8g2SpriteRenderer renderer(u8g2);

    /* --- full buffer detection -------------------------------------- */
    SIM_CHECK(u8g2.getDisplayWidth() == 128, "display width 128");
    SIM_CHECK(u8g2.getDisplayHeight() == 64, "display height 64");
    SIM_CHECK(renderer.hasFullBuffer(), "SDL_128x64 is detected as full buffer");

    /* --- OVERWRITE into an empty buffer ----------------------------- */
    u8g2.clearBuffer();
    SIM_CHECK(bufAllZero(u8g2), "cleared buffer reads as zero");

    renderer.draw(10, 5, diamondAsset, 0, SPRITE_OVERWRITE);
    /* diamond rows: 0x00 0x18 0x3C 0x7E 0xFF 0x7E 0x3C 0x18 */
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 0, "diamond (0,0) is background");
    SIM_CHECK(bufPixel(u8g2, 13, 6) == 1, "diamond row1 bit3 (0x18) drawn");
    SIM_CHECK(bufPixel(u8g2, 17, 9) == 1, "diamond row4 bit7 (0xFF) drawn");
    SIM_CHECK(bufPixel(u8g2, 9, 9) == 0, "left of the rect untouched");
    SIM_CHECK(bufPixel(u8g2, 12, 6) == 0, "diamond row1 bit2 (0x18) is background");
    SIM_CHECK(bufPixel(u8g2, 0, 63) == 0, "far corner untouched");

    /* --- SELF_MASKED ORs onto an existing pixel ---------------------- */
    u8g2.clearBuffer();
    u8g2.drawPixel(12, 6); /* background pixel inside the future sprite */
    u8g2.drawPixel(12, 0); /* background pixel outside the sprite rect */
    renderer.draw(10, 5, diamondAsset, 0, SPRITE_SELF_MASKED);
    SIM_CHECK(bufPixel(u8g2, 12, 0) == 1, "outside pixel kept (OR is local)");

    /* --- ERASE clears only sprite pixels ----------------------------- */
    u8g2.clearBuffer();
    u8g2.drawBox(8, 3, 14, 14); /* solid block behind the diamond */
    renderer.draw(10, 5, diamondAsset, 0, SPRITE_ERASE);
    /* diamond bit (0,0) is 0 in the source -> keep; bit (3,1) is 1 -> erase */
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "erase kept pixel where source bit 0");
    SIM_CHECK(bufPixel(u8g2, 13, 6) == 0, "erase cleared pixel where source bit 1");
    SIM_CHECK(bufPixel(u8g2, 8, 3) == 1, "erase left pixels outside the rect");

    /* --- EXTERNAL_MASK: mask holes preserve the background ----------- */
    u8g2.clearBuffer();
    u8g2.drawBox(8, 3, 14, 14);
    renderer.draw(10, 5, externalMaskAsset, 0, SPRITE_EXTERNAL_MASK);
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "mask 0 + source 0 -> keep background");
    SIM_CHECK(bufPixel(u8g2, 10, 9) == 1,
              "mask 0 + source 1 -> hole keeps the background");
    SIM_CHECK(bufPixel(u8g2, 13, 6) == 1, "mask 1 + source 1 -> draws");
    SIM_CHECK(bufPixel(u8g2, 12, 6) == 0,
              "mask 1 + source 0 -> clears the background to black");

    /* --- PLUS_MASK gives the same result as EXTERNAL_MASK ----------- */
    u8g2.clearBuffer();
    u8g2.drawBox(8, 3, 14, 14);
    renderer.draw(10, 5, plusMaskAsset, 0, SPRITE_PLUS_MASK);
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "plus: mask 0 + source 0 -> keep");
    SIM_CHECK(bufPixel(u8g2, 10, 9) == 1, "plus: mask 0 + source 1 -> hole keeps bg");
    SIM_CHECK(bufPixel(u8g2, 13, 6) == 1, "plus: mask 1 + source 1 -> draws");
    SIM_CHECK(bufPixel(u8g2, 12, 6) == 0, "plus: mask 1 + source 0 -> clears");

    /* --- negative coordinates clip cleanly --------------------------- */
    u8g2.clearBuffer();
    renderer.draw(-4, -2, diamondAsset, 0, SPRITE_OVERWRITE);
    /* screen (0,0) maps to sprite bit (4,2) of row 0x3C -> bit4 = 1 */
    SIM_CHECK(bufPixel(u8g2, 0, 0) == 1, "negative pos: visible part drawn");
    /* screen (2,0) maps to sprite bit (6,2) of row 0x3C -> bit6 = 0 */
    SIM_CHECK(bufPixel(u8g2, 2, 0) == 0, "negative pos: background bit stays clear");

    /* --- flips: L-shape mirrored through the renderer ---------------- */
    u8g2.clearBuffer();
    renderer.draw(10, 5, lShapeAsset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_NONE);
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "L-shape column x=0 lit");
    SIM_CHECK(bufPixel(u8g2, 17, 5) == 0, "L-shape column x=7 dark");
    SIM_CHECK(bufPixel(u8g2, 10, 12) == 1, "L-shape bottom row lit");

    u8g2.clearBuffer();
    renderer.draw(10, 5, lShapeAsset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_H);
    SIM_CHECK(bufPixel(u8g2, 17, 5) == 1, "flip H: column mirrored to x=7");
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 0, "flip H: original column now dark");
    SIM_CHECK(bufPixel(u8g2, 17, 12) == 1, "flip H: bottom row still full");

    u8g2.clearBuffer();
    renderer.draw(10, 5, lShapeAsset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_V);
    SIM_CHECK(bufPixel(u8g2, 10, 12) == 1, "flip V: bottom row mirrored to top");
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "flip V: top pixel comes from old bottom");
    SIM_CHECK(bufPixel(u8g2, 10, 13) == 0, "flip V: bottom row now dark");

    u8g2.clearBuffer();
    renderer.draw(10, 5, lShapeAsset, 0, SPRITE_OVERWRITE, SPRITE_FLIP_HV);
    SIM_CHECK(bufPixel(u8g2, 17, 12) == 1, "flip HV: source (0,0) mirrored to (7,7)");
    SIM_CHECK(bufPixel(u8g2, 10, 12) == 0, "flip HV: dark source (7,0) mirrored to (0,7)");
    SIM_CHECK(bufPixel(u8g2, 10, 5) == 1, "flip HV: source (7,7) mirrored to (0,0)");

    /* --- half-buffer setup draws only the current window ------------- */
    {
        U8G2 half; /* the C++ wrapper's begin() would use exactly this setup */
        u8g2_SetupBuffer_SDL_128x64_4(half.getU8g2(), &u8g2_cb_r0);
        half.initDisplay();
        half.setPowerSave(0);
        U8g2SpriteRenderer halfRenderer(half);
        SIM_CHECK(!halfRenderer.hasFullBuffer(),
                  "SDL_128x64_4 (tile_buf_height=3) is not a full buffer");
        SIM_CHECK(halfRenderer.needsPictureLoop(),
                  "SDL_128x64_4 must need the picture loop");
        /* Window covers rows 0..23 (tile_curr_row=0 after setup): a
         * sprite at y=40 is entirely below it and must not be drawn. */
        half.clearBuffer();
        halfRenderer.draw(10, 40, diamondAsset, 0, SPRITE_OVERWRITE);
        SIM_CHECK(bufAllZero(half),
                  "sprite below the current window must not be drawn");
        /* A sprite inside the window draws normally (page-local pixels
         * are readable with the same addressing as the full buffer). */
        half.clearBuffer();
        halfRenderer.draw(10, 5, diamondAsset, 0, SPRITE_OVERWRITE);
        SIM_CHECK(bufPixel(half, 13, 6) == 1,
                  "half buffer: sprite inside the window is drawn");
        SIM_CHECK(bufPixel(half, 17, 9) == 1,
                  "half buffer: row4 bit7 drawn");
    }

    if (g_fail == 0) std::printf("SIM SELF-TEST PASSED\n");
    else std::printf("SIM SELF-TEST FAILED (%d)\n", g_fail);
    return g_fail;
}

/* ------------------------------------------------------------------ */
/* Animated demo                                                     */
/* ------------------------------------------------------------------ */

static int demo(int frames) {
    U8G2 u8g2;
    u8g2_SetupBuffer_SDL_128x64(u8g2.getU8g2(), &u8g2_cb_r0);
    u8g2.initDisplay();
    u8g2.setPowerSave(0);

    U8g2SpriteRenderer renderer(u8g2);

    /* A: pulsing diamond crossing the left/right edges (clip test) */
    Sprite walker;
    walker.setAsset(&pulseAsset);
    walker.setMode(SPRITE_SELF_MASKED);
    walker.setAnimation(120);
    walker.play();

    /* B: plus-mask diamond bouncing on the bottom edge */
    Sprite bouncer;
    bouncer.setAsset(&plusMaskAsset);
    bouncer.setMode(SPRITE_PLUS_MASK);
    bouncer.setPosition(90, 54);

    /* C: overwrite diamond pinned at the bottom-right corner */
    Sprite corner;
    corner.setAsset(&diamondAsset);
    corner.setMode(SPRITE_OVERWRITE);
    corner.setPosition(121, 60);

    const uint32_t dt = 20; /* ms per frame */
    for (int i = 0; i < frames; ++i) {
        /* move walker across the screen, including off-screen phases */
        const int x = ((i * 3) % 200) - 40; /* -40 .. 159 */
        walker.setPosition(x, 8);

        /* bounce bouncer vertically */
        const int y = 40 + ((i / 8) % 2 == 0 ? i % 14 : -(i % 14));
        bouncer.setPosition(90, y);

        walker.update(dt);
        bouncer.update(dt);

        u8g2.clearBuffer();
        u8g2.setFont(u8g2_font_5x7_tf);
        u8g2.drawStr(0, 7, "Playcat Sprite - sim demo");
        u8g2.drawFrame(0, 10, 128, 54);
        u8g2.drawHLine(0, 32, 128);

        walker.draw(renderer);
        bouncer.draw(renderer);
        corner.draw(renderer);

        u8g2.sendBuffer();

        std::this_thread::sleep_for(std::chrono::milliseconds(dt));
    }
    std::printf("demo finished after %d frames\n", frames);
    return 0;
}

int main(int argc, char** argv) {
    int frames = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo") == 0) {
            frames = 240;
            if (i + 1 < argc) frames = std::atoi(argv[++i]);
            if (frames <= 0) frames = 240;
        }
    }
    if (frames > 0) return demo(frames);
    return selfTest() == 0 ? 0 : 1;
}
