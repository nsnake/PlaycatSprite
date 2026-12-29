/*
 * Playcat Sprite - StaticSprite example
 *
 * Draws an 8x8 diamond at a fixed position with SPRITE_OVERWRITE.
 *
 * Wiring: any U8g2 "F" (full buffer) construction works. SSD1306 128x64
 * I2C is used here.
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* 8x8 diamond, row-major XBM, LSB = leftmost pixel (see design doc 3.1). */
const uint8_t PROGMEM diamondBitmap[] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};

const SpriteAsset diamond = {
    8,               /* width         */
    8,               /* height        */
    1,               /* frameCount    */
    ASSET_PLAIN,     /* layout        */
    diamondBitmap,   /* bitmap        */
    nullptr,         /* mask          */
    120              /* frameDuration */
};

Sprite sprite;

void setup() {
    u8g2.begin();

    sprite.setAsset(&diamond);
    sprite.setPosition(60, 28);       /* center of a 128x64 screen */
    sprite.setMode(SPRITE_OVERWRITE);
}

void loop() {
    u8g2.clearBuffer();
    sprite.draw(renderer);
    u8g2.sendBuffer();
    delay(100);
}
