#pragma once
/*
 * Playcat Sprite - U8g2SpriteRenderer.h
 *
 * Bridges the platform-neutral blit to the u8g2 full buffer ("F" setups).
 * The u8g2 internal buffer layout is wrapped inside this class; the rest of
 * the library never sees it (design doc section 12).
 */

#include "SpriteRenderer.h"

#if defined(ARDUINO)
#include <U8g2lib.h>
#else
#include "U8g2lib.h"
#endif

class U8g2SpriteRenderer : public SpriteRenderer {
public:
    explicit U8g2SpriteRenderer(U8G2& display) : gfx(display) {}

    void draw(
        int16_t x,
        int16_t y,
        const SpriteAsset& asset,
        uint8_t frame,
        SpriteMode mode,
        SpriteFlip flip = SPRITE_FLIP_NONE
    ) override;

    /* True when the u8g2 instance uses a full buffer covering the whole
     * display (required: the blit composes directly into the buffer). */
    bool hasFullBuffer() const;

private:
    U8G2& gfx;
};
