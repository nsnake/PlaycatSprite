#pragma once
/*
 * Playcat Sprite - Animation.h
 *
 * Frame controller. Accumulates elapsed time and advances the current
 * frame, independent of the main loop refresh rate (design doc section 7).
 *
 * Hard constraints (design doc 7):
 *   - frameDuration is clamped to >= 1 ms (0 would hang the update loop).
 *   - Time bookkeeping is 32-bit so a long main-loop stall cannot wrap.
 */

#include <stdint.h>

class Animation {
public:
    /* Configure after (re)assigning an asset. duration is clamped to >= 1;
     * a zero frameCount is clamped to 1 (a single still frame). */
    void begin(uint8_t frameCount, uint32_t frameDuration) {
        count = (frameCount > 0) ? frameCount : 1;
        setFrameRate(frameDuration);
        reset();
    }

    /* Frame interval in ms. Clamped to >= 1 to avoid a divide-free infinite
     * loop in update() ("elapsed >= 0" would always hold). */
    void setFrameRate(uint32_t interval) {
        duration = (interval < 1) ? 1 : interval;
    }

    uint32_t getFrameDuration() const { return duration; }

    void setLoop(bool loop) { looping = loop; }

    /* Start playing. Resumes a pause in place (carry-over kept). After a
     * non-looping run has finished, restarts from frame 0. */
    void play() {
        if (count > 1) {
            if (finished) {
                currentFrame = 0;
                elapsed = 0;
            }
            playing = true;
            finished = false;
        }
    }

    void pause() { playing = false; }

    /* Stop and rewind to frame 0. */
    void stop() { reset(); }

    void reset() {
        playing = false;
        finished = false;
        currentFrame = 0;
        elapsed = 0;
    }

    /* Jump to a specific frame (clamped); also clears the carry-over time. */
    void setFrame(uint8_t frame) {
        if (frame < count) currentFrame = frame;
        elapsed = 0;
        finished = false;
    }

    void update(uint32_t dt);

    uint8_t getFrame() const { return currentFrame; }
    bool isPlaying() const { return playing; }
    bool isFinished() const { return finished; }

private:
    uint8_t currentFrame = 0;
    uint8_t count = 1;
    uint32_t duration = 100;   /* ms, always >= 1 */
    uint32_t elapsed = 0;
    bool playing = false;
    bool looping = true;
    bool finished = false;
};
