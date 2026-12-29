/*
 * Playcat Sprite - SpriteComposer.cpp
 *
 * Implementation of the per-destination-byte gather blit (design doc 11.2)
 * and the mode-dependent bit composition (design doc section 10).
 */

#include "SpriteComposer.h"

uint8_t compose(uint8_t d, uint8_t s, uint8_t m, uint8_t rect, SpriteMode mode) {
    switch (mode) {
    case SPRITE_OVERWRITE:
        /* Rectangle overwrite: pixels outside the w*h rect keep their value. */
        return static_cast<uint8_t>((d & static_cast<uint8_t>(~rect)) | (s & rect));
    case SPRITE_SELF_MASKED:
        /* s is already zero outside the rectangle. */
        return static_cast<uint8_t>(d | s);
    case SPRITE_ERASE:
        return static_cast<uint8_t>(d & static_cast<uint8_t>(~s));
    case SPRITE_EXTERNAL_MASK:
    case SPRITE_PLUS_MASK:
        return static_cast<uint8_t>((d & static_cast<uint8_t>(~m)) | (s & m));
    }
    return d;
}

bool layoutCompatible(SpriteMode mode, const SpriteAsset& asset) {
    switch (mode) {
    case SPRITE_EXTERNAL_MASK:
        return asset.layout == ASSET_EXTERNAL_MASK && asset.bitmap != nullptr
               && asset.mask != nullptr;
    case SPRITE_PLUS_MASK:
        return asset.layout == ASSET_PLUS_MASK && asset.bitmap != nullptr;
    default:
        /* OVERWRITE / SELF_MASKED / ERASE work with any layout; a mask
         * plane, if present, is simply ignored. */
        return asset.bitmap != nullptr;
    }
}

bool blitClipped(
    FrameBuffer& fb,
    int16_t x,
    int16_t y,
    const SpriteAsset& asset,
    uint8_t frame,
    SpriteMode mode,
    SpriteFlip flip
) {
    if (!layoutCompatible(mode, asset)) return false;
    if (fb.bytes == nullptr || fb.width == 0 || fb.height == 0 || fb.stride == 0) return false;
    if (asset.width == 0 || asset.height == 0 || asset.frameCount == 0) return false;
    if (frame >= asset.frameCount) return false;

    /* Resolve the planes for this frame. */
    const uint8_t* bm = nullptr;
    const uint8_t* mk = nullptr;
    resolveAssetPlanes(asset, frame, &bm, &mk);

    const uint16_t bpr = spriteBytesPerRow(asset.width); /* bytes per source row */
    const bool needMask = (mode == SPRITE_EXTERNAL_MASK || mode == SPRITE_PLUS_MASK);

    /* Fast reject: fully outside the screen (a no-op, but still "valid"). */
    const int16_t w = static_cast<int16_t>(asset.width);
    const int16_t h = static_cast<int16_t>(asset.height);

    /* Flip source-coordinate mapping (design doc 6.6). Applied to both
     * bitmap and mask so they stay registered. */
    const bool flipH = (flip == SPRITE_FLIP_H || flip == SPRITE_FLIP_HV);
    const bool flipV = (flip == SPRITE_FLIP_V || flip == SPRITE_FLIP_HV);
    if (x + w <= 0 || x >= static_cast<int16_t>(fb.width)) return true;
    if (y + h <= 0 || y >= static_cast<int16_t>(fb.height)) return true;

    /* Column (== destination byte) and page ranges after clipping.
     * Column clipping is byte-granular because one byte is one column. */
    const int16_t col0 = (x < 0) ? 0 : x;
    const int16_t col1 = (x + w - 1 > static_cast<int16_t>(fb.width) - 1)
                             ? static_cast<int16_t>(fb.width) - 1
                             : static_cast<int16_t>(x + w - 1);

    const int16_t pageMax = static_cast<int16_t>(fb.pageCount()) - 1;
    const int16_t page0 = (y < 0) ? 0 : static_cast<int16_t>(y >> 3);
    const int16_t lastRow = static_cast<int16_t>(y + h - 1); /* >= 0 here */
    const int16_t page1 = (lastRow >> 3 > pageMax) ? pageMax : static_cast<int16_t>(lastRow >> 3);

    for (int16_t page = page0; page <= page1; ++page) {
        const int16_t pageTop = static_cast<int16_t>(page << 3);

        /* Bits of this destination byte that lie inside the sprite rect. */
        uint8_t rect = 0;
        for (uint8_t b = 0; b < 8; ++b) {
            const int16_t sy = static_cast<int16_t>(pageTop + b) - y;
            if (sy >= 0 && sy < h) rect |= static_cast<uint8_t>(1u << b);
        }
        if (rect == 0) continue; /* cannot happen with clamped bounds, kept as a guard */

        uint8_t* dstRow = fb.bytes + static_cast<uint32_t>(page) * fb.stride;

        for (int16_t px = col0; px <= col1; ++px) {
            const int16_t sxRaw = px - x; /* source column, inside [0, w) */
            const int16_t sx = flipH ? static_cast<int16_t>(w - 1 - sxRaw) : sxRaw;

            /* Gather the 8 source / mask bits for this destination byte. */
            uint8_t s = 0;
            uint8_t m = 0;
            for (uint8_t b = 0; b < 8; ++b) {
                if ((rect & (1u << b)) == 0) continue;
                const int16_t syRaw = static_cast<int16_t>(pageTop + b) - y;
                const int16_t sy =
                    flipV ? static_cast<int16_t>(h - 1 - syRaw) : syRaw;

                const uint8_t srcByte =
                    READ_ASSET_BYTE(bm + static_cast<uint32_t>(sy) * bpr + (sx >> 3));
                if ((srcByte >> (sx & 7)) & 1) s |= static_cast<uint8_t>(1u << b);

                if (needMask) {
                    const uint8_t mkByte =
                        READ_ASSET_BYTE(mk + static_cast<uint32_t>(sy) * bpr + (sx >> 3));
                    if ((mkByte >> (sx & 7)) & 1) m |= static_cast<uint8_t>(1u << b);
                }
            }

            dstRow[px] = compose(dstRow[px], s, m, rect, mode);
        }
    }
    return true;
}
