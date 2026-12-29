/*
 * Playcat Sprite - SpriteDrawModes example
 *
 * Demonstrates all five draw modes (design doc section 6) against a
 * checkerboard background. Press the button (or just wait) to cycle modes.
 *
 *  OVERWRITE     : rectangle overwrite, pixels outside w*h keep their value
 *  SELF_MASKED   : D |= S, only adds lit pixels
 *  ERASE         : D &= ~S, clears the lit pixels of the sprite
 *  EXTERNAL_MASK : D = (D & ~M) | (S & M) with a separate mask array
 *  PLUS_MASK     : same formula, bitmap+mask interleaved in one array
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* 8x8 diamond, bit pattern shared by the mask modes. */
const uint8_t PROGMEM diamondBitmap[] = {
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
};

/* Mask for EXTERNAL_MASK: the top half of the diamond may draw, the bottom
 * half is a "hole" that preserves the background. */
const uint8_t PROGMEM diamondMask[] = {
    0x00, 0x18, 0x3C, 0x7E, 0x00, 0x00, 0x00, 0x00,
};

/* PLUS_MASK: one array, per frame [bitmap | mask]. Mask allows the top
 * half only, same as the external example. */
const uint8_t PROGMEM diamondPlusMask[] = {
    /* frame 0 bitmap */
    0x00, 0x18, 0x3C, 0x7E, 0xFF, 0x7E, 0x3C, 0x18,
    /* frame 0 mask */
    0x00, 0x18, 0x3C, 0x7E, 0x00, 0x00, 0x00, 0x00,
};

const SpriteAsset plainAsset = {
    8, 8, 1, ASSET_PLAIN, diamondBitmap, nullptr, 120,
};

const SpriteAsset externalMaskAsset = {
    8, 8, 1, ASSET_EXTERNAL_MASK, diamondBitmap, diamondMask, 120,
};

const SpriteAsset plusMaskAsset = {
    8, 8, 1, ASSET_PLUS_MASK, diamondPlusMask, diamondPlusMask, 120,
};

static const char* const MODE_NAMES[] = {
    "OVERWRITE ", "SELF-MASK ", "ERASE     ", "EXT-MASK  ", "PLUS-MASK ",
};

static const SpriteMode MODES[] = {
    SPRITE_OVERWRITE, SPRITE_SELF_MASKED, SPRITE_ERASE,
    SPRITE_EXTERNAL_MASK, SPRITE_PLUS_MASK,
};

uint8_t modeIndex = 0;
uint32_t lastSwitch = 0;

static void drawCheckerboard() {
    for (uint8_t y = 0; y < u8g2.getDisplayHeight(); y += 4) {
        for (uint8_t x = 0; x < u8g2.getDisplayWidth(); x += 4) {
            if (((x ^ y) & 4) == 0) u8g2.drawBox(x, y, 4, 4);
        }
    }
}

void setup() {
    u8g2.begin();
}

void loop() {
    const uint32_t now = millis();
    if (now - lastSwitch > 2000) { /* cycle every 2 s */
        lastSwitch = now;
        modeIndex = (modeIndex + 1) % 5;
    }

    u8g2.clearBuffer();
    drawCheckerboard();

    const SpriteAsset* asset = &plainAsset;
    if (MODES[modeIndex] == SPRITE_EXTERNAL_MASK) asset = &externalMaskAsset;
    if (MODES[modeIndex] == SPRITE_PLUS_MASK) asset = &plusMaskAsset;

    /* Draw directly through the renderer; the Sprite class would also work. */
    renderer.draw(60, 28, *asset, 0, MODES[modeIndex]);

    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(4, 12, MODE_NAMES[modeIndex]);
    u8g2.sendBuffer();
    delay(20);
}
