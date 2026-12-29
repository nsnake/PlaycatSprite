#pragma once
/*
 * Playcat Sprite - U8g2SpriteRenderer.h
 *
 * Bridges the platform-neutral blit to the u8g2 tile buffer.
 * Works with full-buffer ("F") setups as well as page/half-buffer
 * ("1"/"2") setups: in page mode the blit is clipped to the tile rows
 * the current buffer window covers, so draw() must be called inside
 * u8g2's picture loop (firstPage()/nextPage()) once per page.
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
     * display. Full-buffer setups draw with the one-shot sequence
     * (clearBuffer/draw/sendBuffer); the others need the picture loop.
     * Kept for compatibility: it no longer gates draw(). */
    bool hasFullBuffer() const;

    /* True when draw() must run inside the firstPage()/nextPage() loop
     * (page/half buffer). Always false for full-buffer setups. */
    bool needsPictureLoop() const { return !hasFullBuffer(); }

private:
    U8G2& gfx;
};
