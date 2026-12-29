/*
 * Playcat Sprite - tests/buffer_switch.cpp
 *
 * Regression test: cppsrc/U8g2lib.h's begin() must set up the FULL buffer
 * (u8g2_SetupBuffer_SDL_128x64), because PlaycatSprite composes directly
 * into the tile buffer.
 *
 * History: begin() used to select SDL_128x64_4 (tile_buf_height = 3, a
 * half buffer). The demo page then re-setup the buffer mid-run - which
 * silently recreated the SDL window (u8g2 setup functions trigger
 * U8X8_MSG_DISPLAY_SETUP_MEMORY -> u8g_sdl_init -> SDL_CreateWindow), so a
 * second window popped up. The fix is a full buffer from the start and no
 * runtime switching; this test pins that contract.
 *
 * Expected output: exactly ONE "bits-per-pixel" banner (one SDL window).
 */

#include <PlaycatSprite.h>
#include "U8g2lib.h"
#include "u8g2.h"

#include <cstdio>

static const uint8_t diamondBitmap[8] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};
static const SpriteAsset diamondAsset = {
    8, 8, 1, ASSET_PLAIN, diamondBitmap, nullptr, 120,
};

static uint8_t bufPixel(U8G2& u, uint16_t x, uint16_t y) {
    const u8g2_t* g = u.getU8g2();
    const uint16_t stride = u8g2_GetBufferTileWidth(g) * 8;
    return (((const uint8_t*)u8g2_GetBufferPtr(g))[(y >> 3) * stride + x] >>
            (y & 7)) &
           1;
}

int main() {
    int fail = 0;

    /* 1. begin() must give a full buffer directly (no runtime switching) */
    U8G2 u8g2;
    u8g2.begin();
    U8g2SpriteRenderer renderer(u8g2);
    if (!renderer.hasFullBuffer()) {
        std::printf("FAIL: begin() must set up the full buffer\n");
        ++fail;
    }

    /* 2. clearBuffer + blit + pixel checks (diamond at (10,5)) */
    u8g2.clearBuffer();
    renderer.draw(10, 5, diamondAsset, 0, SPRITE_OVERWRITE);
    if (bufPixel(u8g2, 13, 6) != 1) {
        std::printf("FAIL: blit did not reach the buffer\n");
        ++fail;
    }
    if (bufPixel(u8g2, 10, 5) != 0) {
        std::printf("FAIL: background pixel unexpectedly lit\n");
        ++fail;
    }

    /* 3. sendBuffer must not crash (single window, SDL path) */
    u8g2.sendBuffer();

    if (fail == 0) std::printf("BUFFER TEST PASSED (single SDL window)\n");
    return fail == 0 ? 0 : 1;
}
