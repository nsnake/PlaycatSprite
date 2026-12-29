/*
 * Playcat Sprite - PagedBufferSprite example
 *
 * Same 2-frame pulsing diamond as SpriteAnimation, but on a page-buffer
 * ("_1_") U8g2 setup: the tile buffer then holds only one page
 * (128 bytes for 128x64 instead of 1024), which is what makes this
 * library usable on very small-RAM boards such as the Arduino UNO.
 *
 * Page mode changes the frame contract, not the sprite code:
 *   - All drawing happens inside u8g2's picture loop and is repeated
 *     once per page; the renderer clips the sprite to the current page.
 *   - State updates (sprite.update, moving the position) must run ONCE
 *     per loop() pass, BEFORE firstPage() - anything inside the loop
 *     body runs once per page and would tear the image.
 *
 * The diamond is placed at y=28, so it crosses the page boundary at
 * y=32 (marked by the dotted line) and is split across two passes.
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

/* "_1_" = one-page buffer. ("_2_" works the same with 4 passes.) */
U8G2_SSD1306_128X64_NONAME_1_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* Two frames of an 8x8 diamond, stored consecutively. */
const uint8_t PROGMEM pulseBitmap[] = {
    /* frame 0 */
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
    /* frame 1 (shifted up) */
    0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18, 0x00,
};

const SpriteAsset pulse = {
    8,
    8,
    2,               /* frameCount */
    ASSET_PLAIN,
    pulseBitmap,
    nullptr,
    150              /* ms per frame */
};

Sprite sprite;

void setup() {
    u8g2.begin();

    /* Sanity check for the frame contract this sketch relies on:
     * an "_F_" build would make this false (one-shot sendBuffer). */
    if (!renderer.needsPictureLoop()) {
        /* Not the page setup this example demonstrates - the picture
         * loop below still works, it just runs a single pass. */
    }

    sprite.setAsset(&pulse);
    sprite.setPosition(60, 28);             /* crosses the y=32 page edge */
    sprite.setMode(SPRITE_SELF_MASKED);     /* transparent over the text */
    sprite.play();                          /* looping by default */
}

void loop() {
    static uint32_t lastMs = 0;
    static int16_t vx = 1;                  /* horizontal step per pass */
    const uint32_t now = millis();
    const uint32_t dt = lastMs == 0 ? 0 : now - lastMs;
    lastMs = now;

    /* --- State changes: exactly once per frame, outside the loop --- */
    sprite.update(dt);                      /* advance the animation */
    int16_t nx = sprite.getX() + vx;
    if (nx < 0 || nx > 120) {               /* bounce inside the screen */
        vx = (int16_t)-vx;
        nx = sprite.getX() + vx;
    }
    sprite.setPosition(nx, 28);

    /* --- Picture loop: redraw everything for every page --- */
    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x10_tf);
        u8g2.drawStr(4, 12, "Playcat Sprite (1-page)");
        u8g2.drawHLine(0, 32, 128);         /* page boundary marker */

        sprite.draw(renderer);              /* clipped to the current page */
    } while (u8g2.nextPage());

    delay(10); /* any loop period; the animation stays at 150 ms/frame */
}
