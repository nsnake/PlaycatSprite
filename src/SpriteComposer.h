#pragma once
/*
 * Playcat Sprite - SpriteComposer.h
 *
 * Core of the library: pixel composition and the clipped blit.
 *
 * FrameBuffer models the u8g2 "vertical top lsb" full-buffer layout
 * (see u8g2_ll_hvline_vertical_top_lsb.c):
 *   - one byte = 8 vertically stacked pixels of one column
 *   - bit0 (LSB) is the topmost pixel of the byte
 *   - byte(x, page) lives at bytes[page * stride + x], stride = display width
 *
 * The blit is a per-destination-byte gather (design doc 11.2): for every
 * covered screen byte, the 8 source bits are collected one by one from the
 * row-major XBM asset, then composed with the destination byte according to
 * the draw mode. Because every bit is addressed individually, clipping at
 * any screen edge (including negative coordinates) falls out naturally and
 * no out-of-range access is possible once the loop bounds are clamped.
 */

#include "SpriteAsset.h"
#include "BitmapReader.h"

/* Draw modes, mirroring the Arduboy2 Sprites semantics. */
enum SpriteMode : uint8_t {
    SPRITE_OVERWRITE,      /* D = S                        */
    SPRITE_SELF_MASKED,    /* D = D OR S                   */
    SPRITE_ERASE,          /* D = D AND NOT S              */
    SPRITE_EXTERNAL_MASK,  /* D = (D AND NOT M) OR (S AND M) */
    SPRITE_PLUS_MASK       /* same formula, interleaved storage */
};

/* Flip transforms applied while gathering source bits (design doc 6.6).
 * Bit-level addressing means a flip is just a source-coordinate mapping:
 *   H : sx -> w-1-sx   (mirror left-right)
 *   V : sy -> h-1-sy   (mirror top-bottom)
 *   HV : both (180-degree rotation)
 * Modes and flips compose freely (mask data flips together with bitmap). */
enum SpriteFlip : uint8_t {
    SPRITE_FLIP_NONE,
    SPRITE_FLIP_H,
    SPRITE_FLIP_V,
    SPRITE_FLIP_HV
};

/* Target of the blit. Wraps a raw buffer without owning it.
 * Default member init: a default-built FrameBuffer is a safe empty buffer
 * that blitClipped() rejects, instead of carrying indeterminate fields. */
struct FrameBuffer {
    uint16_t width = 0;       /* pixels                     */
    uint16_t height = 0;      /* pixels                     */
    uint16_t stride = 0;      /* bytes per page == width    */
    uint8_t* bytes = nullptr; /* width * ((height+7)/8) bytes */

    uint16_t pageCount() const { return static_cast<uint16_t>((height + 7u) >> 3); }

    void clear(uint8_t value = 0) {
        const uint32_t n = static_cast<uint32_t>(stride) * pageCount();
        for (uint32_t i = 0; i < n; ++i) bytes[i] = value;
    }

    uint8_t getPixel(uint16_t x, uint16_t y) const {
        return (bytes[(y >> 3) * stride + x] >> (y & 7)) & 1;
    }

    void setPixel(uint16_t x, uint16_t y, uint8_t v) {
        uint8_t& b = bytes[(y >> 3) * stride + x];
        const uint8_t mask = static_cast<uint8_t>(1u << (y & 7));
        if (v) b |= mask; else b &= static_cast<uint8_t>(~mask);
    }
};

/*
 * Compose one destination byte.
 *
 *   d     current destination byte
 *   s     gathered source bits (bits outside the sprite rect are 0)
 *   m     gathered mask bits (mode dependent, see below)
 *   rect  bits of this destination byte that lie inside the sprite rectangle
 *   mode  draw mode
 *
 * OVERWRITE uses rect as the effective mask so pixels outside the w*h
 * rectangle are preserved. SELF_MASKED / ERASE rely on s being 0 outside
 * the rectangle. EXTERNAL/PLUS_MASK use the gathered mask, which is 0
 * outside the rectangle for the same reason.
 */
uint8_t compose(uint8_t d, uint8_t s, uint8_t m, uint8_t rect, SpriteMode mode);

/*
 * Check that a draw mode can be applied to an asset layout
 * (design doc section 4, layout compatibility table).
 * Returns false for e.g. SPRITE_PLUS_MASK on ASSET_PLAIN.
 */
bool layoutCompatible(SpriteMode mode, const SpriteAsset& asset);

/*
 * Blit one frame of an asset into the frame buffer at (x, y).
 * Coordinates may be negative or off-screen; clipping is applied.
 * Returns false only for rejected arguments (invalid or null frame buffer,
 * layout mismatch, null bitmap, frame out of range). Fully off-screen
 * positions are a no-op and return true.
 */
bool blitClipped(
    FrameBuffer& fb,
    int16_t x,
    int16_t y,
    const SpriteAsset& asset,
    uint8_t frame,
    SpriteMode mode,
    SpriteFlip flip = SPRITE_FLIP_NONE
);
