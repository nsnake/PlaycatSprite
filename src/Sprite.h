#pragma once
/*
 * Playcat Sprite - Sprite.h
 *
 * A displayable object: asset reference, screen position, visibility,
 * draw mode and its own Animation instance (design doc section 8).
 */

#include "SpriteAsset.h"
#include "SpriteComposer.h"
#include "Animation.h"
#include "SpriteRenderer.h"

class Sprite {
public:
    Sprite() = default;

    /* Adopt an asset; restarts the animation from the asset defaults. */
    void setAsset(const SpriteAsset* a) {
        asset = a;
        if (a) animation.begin(a->frameCount, a->frameDuration);
        else animation.begin(1, 1);
    }

    void setPosition(int16_t nx, int16_t ny) { x = nx; y = ny; }
    void setVisible(bool v) { visible = v; }
    void setMode(SpriteMode m) { mode = m; }

    /* Flip transform (H / V / HV), composes with the draw mode. */
    void setFlip(SpriteFlip f) { flip = f; }

    /* Manual frame control: pauses the animation and jumps to a frame. */
    void setFrame(uint8_t frame) {
        animation.pause();
        animation.setFrame(frame);
    }

    /* Override the asset default frame interval (clamped to >= 1 ms). */
    void setAnimation(uint32_t frameDuration) { animation.setFrameRate(frameDuration); }
    void setLoop(bool loop) { animation.setLoop(loop); }

    void play() { animation.play(); }
    void pause() { animation.pause(); }
    void stop() { animation.stop(); }

    /* Advance the animation. Call once per main-loop pass with elapsed ms. */
    void update(uint32_t dt) { animation.update(dt); }

    /* Hand this sprite to a renderer. No-op when hidden or assetless. */
    void draw(SpriteRenderer& renderer) const {
        if (!visible || !asset) return;
        renderer.draw(x, y, *asset, animation.getFrame(), mode, flip);
    }

    const SpriteAsset* getAsset() const { return asset; }
    int16_t getX() const { return x; }
    int16_t getY() const { return y; }
    bool isVisible() const { return visible; }
    SpriteMode getMode() const { return mode; }
    SpriteFlip getFlip() const { return flip; }
    uint8_t getFrame() const { return animation.getFrame(); }
    bool isPlaying() const { return animation.isPlaying(); }
    bool isFinished() const { return animation.isFinished(); }

private:
    const SpriteAsset* asset = nullptr;
    int16_t x = 0;
    int16_t y = 0;
    bool visible = true;
    SpriteMode mode = SPRITE_OVERWRITE;
    SpriteFlip flip = SPRITE_FLIP_NONE;
    Animation animation;
};
