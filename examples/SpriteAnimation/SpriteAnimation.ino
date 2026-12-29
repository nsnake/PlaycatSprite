/*
 * Playcat Sprite - SpriteAnimation example
 *
 * A 2-frame 8x8 diamond "pulsing" animation, driven by a fixed-timestep
 * main loop. The animation speed (asset frameDuration, here 150 ms) is
 * independent of the loop period.
 */

#include <U8g2lib.h>
#include <Wire.h>
#include <PlaycatSprite.h>

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
U8g2SpriteRenderer renderer(u8g2);

/* Two frames of an 8x8 diamond, stored consecutively (design doc 3.3). */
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

    sprite.setAsset(&pulse);
    sprite.setPosition(60, 28);
    sprite.setMode(SPRITE_SELF_MASKED); /* transparent over the text */
    sprite.play();                      /* looping by default */
}

void loop() {
    static uint32_t lastMs = 0;
    const uint32_t now = millis();
    const uint32_t dt = lastMs == 0 ? 0 : now - lastMs;
    lastMs = now;

    u8g2.clearBuffer();

    u8g2.setFont(u8g2_font_6x10_tf);
    u8g2.drawStr(4, 12, "Playcat Sprite");
    u8g2.drawFrame(58, 26, 12, 12);

    sprite.update(dt); /* advance the animation */
    sprite.draw(renderer);

    u8g2.sendBuffer();
    delay(10); /* any loop period; the animation stays at 150 ms/frame */
}
