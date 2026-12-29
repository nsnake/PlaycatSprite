#pragma once
/*
 * Playcat Sprite - SpriteAsset.h
 *
 * Static description of a sprite resource: dimensions, frame count,
 * storage layout (PLAIN / EXTERNAL_MASK / PLUS_MASK) and data pointers.
 *
 * Bitmap data layout (XBM, row-major, LSB-first):
 *   - One byte holds 8 horizontally adjacent pixels of one row.
 *   - bit0 (LSB) is the leftmost pixel of the 8-pixel group.
 *   - Each row is independently padded to a byte boundary.
 *   - Frames are stored consecutively: frame N starts at N * frameSize.
 *
 * Mask data uses the same layout; Mask == nullptr means "no mask plane".
 */

#include <stdint.h>

/* How bitmap and mask data are arranged in memory. */
enum AssetLayout : uint8_t {
    ASSET_PLAIN,          /* bitmap only                                */
    ASSET_EXTERNAL_MASK,  /* bitmap + separate mask array                */
    ASSET_PLUS_MASK       /* bitmap and mask interleaved per frame in one array */
};

/* Number of bytes per source row (row padded to byte boundary). */
constexpr uint16_t spriteBytesPerRow(uint8_t width) {
    return static_cast<uint16_t>((static_cast<uint16_t>(width) + 7u) >> 3);
}

/* Size in bytes of one frame (bitmap plane only). */
constexpr uint16_t spriteFrameSize(uint8_t width, uint8_t height) {
    return static_cast<uint16_t>(spriteBytesPerRow(width) * height);
}

struct SpriteAsset {
    uint8_t width;
    uint8_t height;

    uint8_t frameCount;

    AssetLayout layout;

    const uint8_t* bitmap;   /* PROGMEM on AVR/ESP; plain memory on host */
    const uint8_t* mask;     /* optional; == bitmap for ASSET_PLUS_MASK  */

    uint16_t frameDuration;  /* default animation frame interval in ms */
};

/*
 * Resolve the plane pointers for a given frame.
 *
 * Precondition: asset.bitmap != nullptr. blitClipped() enforces this via
 * layoutCompatible(); calling this directly with a null bitmap is
 * undefined behavior (pointer arithmetic on null).
 *
 * PLAIN:          bitmap + frame * frameSize,                    mask untouched
 * EXTERNAL_MASK:  bitmap + frame * frameSize, mask + frame * frameSize
 * PLUS_MASK:      bitmap + frame * frameSize * 2, mask = bitmap + frameSize
 */
inline void resolveAssetPlanes(
    const SpriteAsset& asset,
    uint8_t frame,
    const uint8_t** outBitmap,
    const uint8_t** outMask
) {
    const uint16_t frameSize = spriteFrameSize(asset.width, asset.height);

    if (asset.layout == ASSET_PLUS_MASK) {
        const uint32_t stride = static_cast<uint32_t>(frameSize) * 2u;
        const uint8_t* base = asset.bitmap + static_cast<uint32_t>(frame) * stride;
        *outBitmap = base;
        *outMask = base + frameSize;
        return;
    }

    const uint8_t* base = asset.bitmap + static_cast<uint32_t>(frame) * frameSize;
    *outBitmap = base;

    if (asset.layout == ASSET_EXTERNAL_MASK) {
        *outMask = asset.mask + static_cast<uint32_t>(frame) * frameSize;
    } else {
        *outMask = nullptr;
    }
}
