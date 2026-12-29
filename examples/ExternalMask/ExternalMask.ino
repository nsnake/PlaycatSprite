/*
 * Playcat Sprite - ExternalMask example
 *
 * SPRITE_EXTERNAL_MASK: D = (D AND NOT M) OR (S AND M), with the mask stored
 * as a separate array (design doc 5.1). Mask bit = 1 allows the destination
 * to be modified (drawing, including clearing to black); mask bit = 0
 * preserves whatever is already on screen.
 *
 * Here the mask is a wider "shadow" shape: pixels inside the mask but
 * outside the sprite rectangle get cleared to black, and pixels outside
 * the mask survive - this shows that EXTERNAL_MASK can both draw and erase
 * in one pass, unlike SELF_MASKED.
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* 12x8 arrow shape, rows of 2 bytes each (row padded to byte boundary).
 * LSB-first: bit k of a row byte is pixel x = k. */
const uint8_t PROGMEM arrowBitmap[] = {
    0x10, 0x00, /* ....#....... (x4)          */
    0x18, 0x00, /* ...##....... (x3,x4)       */
    0x1C, 0x00, /* ..###....... (x2..x4)       */
    0x1E, 0x00, /* .####....... (x1..x4)       */
    0x1C, 0x00, /* ..###.......               */
    0x18, 0x00, /* ...##.......                */
    0x10, 0x00, /* ....#.......                */
    0x00, 0x00, /* ............                */
};

/* Mask = arrow shape but one pixel wider on each side (x0..x5):
 * mask=1 outside the sprite shape clears those pixels to black, so a
 * black rim appears when drawn over a busy background. */
const uint8_t PROGMEM arrowMask[] = {
    0x38, 0x00, /* x3..x5 */
    0x3C, 0x00, /* x2..x5 */
    0x3E, 0x00, /* x1..x5 */
    0x3F, 0x00, /* x0..x5 */
    0x3E, 0x00,
    0x3C, 0x00,
    0x38, 0x00,
    0x00, 0x00,
};

const SpriteAsset arrow = {
    12, 8, 1, ASSET_EXTERNAL_MASK, arrowBitmap, arrowMask, 120,
};

void setup() {
    u8g2.begin();
}

void loop() {
    u8g2.clearBuffer();

    /* Busy background: stripes. */
    for (uint8_t x = 0; x < u8g2.getDisplayWidth(); x += 2) {
        u8g2.drawVLine(x, 0, u8g2.getDisplayHeight());
    }

    /* The mask cuts a clean silhouette out of the stripes. */
    renderer.draw(58, 28, arrow, 0, SPRITE_EXTERNAL_MASK);

    u8g2.sendBuffer();
    delay(200);
}
