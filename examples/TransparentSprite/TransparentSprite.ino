/*
 * Playcat Sprite - TransparentSprite example
 *
 * SPRITE_SELF_MASKED: D = D OR S. Only adds lit pixels; the dark parts of
 * the sprite leave the background untouched. Ideal for characters drawn on
 * top of a background image.
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* 8x8 diamond, row-major XBM, LSB = leftmost pixel (design doc 3.1). */
const uint8_t PROGMEM diamondBitmap[] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};

const SpriteAsset diamond = {
    8, 8, 1, ASSET_PLAIN, diamondBitmap, nullptr, 120,
};

void setup() {
    u8g2.begin();
}

void loop() {
    u8g2.clearBuffer();

    /* Background: dotted field the diamond floats over. */
    for (uint8_t y = 0; y < u8g2.getDisplayHeight(); y += 3) {
        for (uint8_t x = (y / 3) & 1; x < u8g2.getDisplayWidth(); x += 3) {
            u8g2.drawPixel(x, y);
        }
    }

    /* SELF_MASKED: background dots show through the sprite's dark pixels. */
    renderer.draw(40, 20, diamond, 0, SPRITE_SELF_MASKED);

    /* For comparison, OVERWRITE stamps an opaque 8x8 rectangle. */
    renderer.draw(80, 20, diamond, 0, SPRITE_OVERWRITE);

    u8g2.setFont(u8g2_font_5x7_tf);
    u8g2.drawStr(0, 10, "masked    overwrite");
    u8g2.sendBuffer();
    delay(200);
}
