/*
 * Playcat Sprite - Animation.cpp
 */

#include "Animation.h"

void Animation::update(uint32_t dt) {
    if (!playing || count <= 1) return;

    elapsed += dt;

    /* Fast-forward guard for huge dt in loop mode: the while-loop below
     * would otherwise iterate dt/duration times. 64-bit intermediate avoids
     * overflow of duration * count. */
    if (looping) {
        const uint64_t cycle = static_cast<uint64_t>(duration) * count;
        if (elapsed >= cycle) elapsed = static_cast<uint32_t>(elapsed % cycle);
    }

    while (elapsed >= duration) {
        elapsed -= duration;

        if (currentFrame + 1 < count) {
            ++currentFrame;
        } else if (looping) {
            currentFrame = 0;
        } else {
            currentFrame = count - 1;
            playing = false;
            finished = true;
            elapsed = 0;
            break;
        }
    }
}
