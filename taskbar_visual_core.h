#pragma once

// TASKBAR-VISUAL1: shared, freestanding taskbar visual feedback core.
//
// Used by both the hosted Win32 compositor (compositor.cpp) and the native
// kernel desktop (kernel/core/desktop.cpp, kernel_compositor.cpp). It must
// stay C++14, allocation-free, exception-free, and floating-point-free so it
// links into the freestanding kernel unchanged.
//
// Contents:
//   * StartLogoSpinEase        - Q16 easing curve (quadratic in, cubic out).
//   * StartLogoSpinAnimator    - single-rotation hover spin state machine.
//   * TaskbarPressTracker      - press-origin tracking for pressed feedback.
//   * DecideTaskbarButtonVisual- idle/hover/pressed/active state selection.
//   * ComposeStartLogoFrame    - rotates the pinwheel layer of the Start logo
//                                and composites the static dot layer on top.

#include <stdint.h>

namespace gxos { namespace gui {

// ---------------------------------------------------------------------------
// Timing policy
// ---------------------------------------------------------------------------

// One full turn. Long enough to read as deliberate, short enough to finish
// before a typical pointer dwell turns into a click.
static const uint32_t kStartLogoSpinDurationMs = 720u;

// After the pointer leaves, it must stay outside this long before a new entry
// may start another spin. Suppresses restarts from edge jitter.
static const uint32_t kStartLogoSpinRearmMs = 200u;

// Minimum spacing between animation frames (about 60 frames per second).
static const uint32_t kStartLogoSpinFrameIntervalMs = 16u;

// Angle resolution: steps per full turn. Matches the generated sine table.
static const uint32_t kStartLogoTurnSteps = 1024u;

// ---------------------------------------------------------------------------
// Easing
// ---------------------------------------------------------------------------

// Maps linear progress t (Q16, 0..65536) to eased progress (Q16, 0..65536).
//
// The curve accelerates quadratically for the first 30% of the duration and
// then decelerates cubically to rest, with matching position and velocity at
// the joint. The early ramp makes the logo respond immediately on hover; the
// long cubic tail lets it settle gently upright.
//
//   phase 1 (t <  a): y = t^2 * 100/23           where a = 0.3
//   phase 2 (t >= a): y = 1 - (1-t)^3 * 2000/1127
inline uint32_t StartLogoSpinEase(uint32_t t) {
    if (t == 0u) return 0u;
    if (t >= 65536u) return 65536u;
    const uint32_t joint = 19661u; // 0.3 in Q16
    if (t < joint) {
        const uint64_t tt = static_cast<uint64_t>(t) * t;          // Q32
        return static_cast<uint32_t>((tt * 100u / 23u) >> 16);     // Q16
    }
    const uint64_t u = 65536u - t;                                 // Q16
    const uint64_t uuu = u * u * u;                                // Q48
    const uint64_t tail = (uuu * 2000u / 1127u) >> 32;             // Q16
    return tail >= 65536u ? 0u : static_cast<uint32_t>(65536u - tail);
}

// ---------------------------------------------------------------------------
// Hover spin state machine
// ---------------------------------------------------------------------------

// Drives a single clockwise rotation of the Start logo on hover entry.
//
// Rules:
//   * Entering the button starts one full rotation, unless a rotation is
//     already running or the pointer left less than kStartLogoSpinRearmMs ago.
//   * Leaving the button never stops or reverses a running rotation; the
//     logo always finishes upright.
//   * Re-entering during a rotation does not restart it.
//   * With reduced motion enabled no rotation starts; hover state is still
//     tracked for highlighting.
//
// Times are 32-bit millisecond counters; differences use unsigned arithmetic
// and are therefore wrap-safe. Call step() regularly while active() so a
// finished rotation is retired.
class StartLogoSpinAnimator {
public:
    void setReducedMotion(bool reduced) {
        reducedMotion_ = reduced;
        if (reduced) spinning_ = false;
    }
    bool reducedMotion() const { return reducedMotion_; }

    // Reports the current pointer hover state. Returns true when this call
    // started a new rotation.
    bool updateHover(bool hovered, uint32_t nowMs) {
        retireIfFinished(nowMs);
        if (hovered == hovered_) return false;
        hovered_ = hovered;
        if (!hovered) {
            exitMs_ = nowMs;
            hasExited_ = true;
            return false;
        }
        if (reducedMotion_ || spinning_) return false;
        if (hasExited_ && (nowMs - exitMs_) < kStartLogoSpinRearmMs) return false;
        spinning_ = true;
        startMs_ = nowMs;
        ++spinCount_;
        return true;
    }

    // Retires a finished rotation. Returns true while a rotation is running.
    bool step(uint32_t nowMs) {
        retireIfFinished(nowMs);
        return spinning_;
    }

    bool active(uint32_t nowMs) const {
        return spinning_ && (nowMs - startMs_) < kStartLogoSpinDurationMs;
    }

    // Eased rotation progress in Q16 (0 = upright, 65536 = one full turn).
    uint32_t progressQ16(uint32_t nowMs) const {
        if (!active(nowMs)) return 0u;
        const uint32_t elapsed = nowMs - startMs_;
        const uint32_t linear = static_cast<uint32_t>(
            (static_cast<uint64_t>(elapsed) << 16) / kStartLogoSpinDurationMs);
        return StartLogoSpinEase(linear);
    }

    // Rotation angle in steps (0..kStartLogoTurnSteps-1). Zero when idle.
    // Floored so the angle never decreases during a rotation.
    uint32_t angleSteps(uint32_t nowMs) const {
        const uint32_t steps = static_cast<uint32_t>(
            (static_cast<uint64_t>(progressQ16(nowMs)) * kStartLogoTurnSteps) >> 16);
        return steps >= kStartLogoTurnSteps ? kStartLogoTurnSteps - 1u : steps;
    }

    // Stops any rotation immediately and returns the logo upright.
    void cancel() { spinning_ = false; }

    bool hovered() const { return hovered_; }
    uint32_t spinCount() const { return spinCount_; }

private:
    void retireIfFinished(uint32_t nowMs) {
        if (spinning_ && (nowMs - startMs_) >= kStartLogoSpinDurationMs) spinning_ = false;
    }

    bool hovered_{false};
    bool spinning_{false};
    bool hasExited_{false};
    bool reducedMotion_{false};
    uint32_t startMs_{0u};
    uint32_t exitMs_{0u};
    uint32_t spinCount_{0u};
};

// Returns true when enough time has passed since the last animation frame.
inline bool StartLogoFrameDue(uint32_t nowMs, uint32_t lastFrameMs) {
    return (nowMs - lastFrameMs) >= kStartLogoSpinFrameIntervalMs;
}

// ---------------------------------------------------------------------------
// Press tracking and button visual state
// ---------------------------------------------------------------------------

struct TaskbarVisualRect {
    int left{0};
    int top{0};
    int right{0};   // exclusive
    int bottom{0};  // exclusive
    bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// Remembers where the primary button went down. A control shows pressed
// feedback only while the button is held, the press began on that control,
// and the pointer is still over it (standard push-button behaviour).
class TaskbarPressTracker {
public:
    void pointerDown(int x, int y) { held_ = true; downX_ = x; downY_ = y; }
    void pointerUp() { held_ = false; }
    bool held() const { return held_; }
    bool pressed(const TaskbarVisualRect& rect, int pointerX, int pointerY) const {
        return held_ && rect.contains(downX_, downY_) && rect.contains(pointerX, pointerY);
    }

private:
    bool held_{false};
    int downX_{0};
    int downY_{0};
};

enum class TaskbarButtonVisual : uint8_t {
    Idle,
    Hover,
    Pressed,
    Active,        // Start menu open, or the focused application.
    ActiveHover,
    ActivePressed,
};

inline TaskbarButtonVisual DecideTaskbarButtonVisual(bool hovered, bool pressed, bool active) {
    if (active) {
        return pressed ? TaskbarButtonVisual::ActivePressed
            : (hovered ? TaskbarButtonVisual::ActiveHover : TaskbarButtonVisual::Active);
    }
    return pressed ? TaskbarButtonVisual::Pressed
        : (hovered ? TaskbarButtonVisual::Hover : TaskbarButtonVisual::Idle);
}

inline bool TaskbarVisualIsPressed(TaskbarButtonVisual visual) {
    return visual == TaskbarButtonVisual::Pressed || visual == TaskbarButtonVisual::ActivePressed;
}

inline bool TaskbarVisualIsActive(TaskbarButtonVisual visual) {
    return visual == TaskbarButtonVisual::Active || visual == TaskbarButtonVisual::ActiveHover ||
        visual == TaskbarButtonVisual::ActivePressed;
}

// Linear blend of two XRGB colours; percent of overlay (0..100). Alpha of
// the result is opaque.
inline uint32_t TaskbarVisualBlend(uint32_t base, uint32_t overlay, uint32_t percent) {
    if (percent > 100u) percent = 100u;
    const uint32_t inv = 100u - percent;
    const uint32_t r = (((base >> 16) & 0xFFu) * inv + ((overlay >> 16) & 0xFFu) * percent + 50u) / 100u;
    const uint32_t g = (((base >> 8) & 0xFFu) * inv + ((overlay >> 8) & 0xFFu) * percent + 50u) / 100u;
    const uint32_t b = ((base & 0xFFu) * inv + (overlay & 0xFFu) * percent + 50u) / 100u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// ---------------------------------------------------------------------------
// Start logo frame composition
// ---------------------------------------------------------------------------

struct StartLogoLayers {
    const uint32_t* argb{nullptr};          // straight-alpha ARGB source, width*height
    int width{0};
    int height{0};
    const uint64_t* rotatingMask{nullptr};  // one row mask per source row
    int32_t hubXQ8{0};                      // pinwheel hub, pixel-centre coords, Q8
    int32_t hubYQ8{0};
    const int16_t* quarterSineQ14{nullptr}; // kStartLogoTurnSteps/4 + 1 entries
};

inline int32_t StartLogoSineQ14(const int16_t* quarter, uint32_t step) {
    const uint32_t quarterSteps = kStartLogoTurnSteps / 4u;
    step &= (kStartLogoTurnSteps - 1u);
    if (step <= quarterSteps) return quarter[step];
    if (step <= 2u * quarterSteps) return quarter[2u * quarterSteps - step];
    if (step <= 3u * quarterSteps) return -quarter[step - 2u * quarterSteps];
    return -quarter[kStartLogoTurnSteps - step];
}

namespace detail {

inline bool StartLogoRotating(const StartLogoLayers& logo, int x, int y) {
    return ((logo.rotatingMask[y] >> static_cast<uint32_t>(x)) & 1ull) != 0ull;
}

inline uint32_t StartLogoApplyIntensity(uint32_t argb, uint32_t intensity256) {
    if (intensity256 >= 256u) return argb;
    const uint32_t r = (((argb >> 16) & 0xFFu) * intensity256) >> 8;
    const uint32_t g = (((argb >> 8) & 0xFFu) * intensity256) >> 8;
    const uint32_t b = ((argb & 0xFFu) * intensity256) >> 8;
    return (argb & 0xFF000000u) | (r << 16) | (g << 8) | b;
}

// Straight-alpha "src over dst".
inline uint32_t StartLogoOver(uint32_t src, uint32_t dst) {
    const uint32_t sa = src >> 24;
    if (sa == 0u) return dst;
    const uint32_t da = dst >> 24;
    if (sa == 255u || da == 0u) return src;
    const uint32_t daEff = da * (255u - sa) / 255u;
    const uint32_t oa = sa + daEff;
    const uint32_t r = (((src >> 16) & 0xFFu) * sa + ((dst >> 16) & 0xFFu) * daEff) / oa;
    const uint32_t g = (((src >> 8) & 0xFFu) * sa + ((dst >> 8) & 0xFFu) * daEff) / oa;
    const uint32_t b = ((src & 0xFFu) * sa + (dst & 0xFFu) * daEff) / oa;
    return (oa << 24) | (r << 16) | (g << 8) | b;
}

// Bilinear, alpha-weighted sample of the rotating layer at Q16 coordinates.
inline uint32_t StartLogoSampleRotating(const StartLogoLayers& logo, int64_t sxQ16, int64_t syQ16) {
    const int64_t fx0 = sxQ16 >> 16; // arithmetic shift == floor
    const int64_t fy0 = syQ16 >> 16;
    const uint32_t tx = static_cast<uint32_t>(sxQ16 & 0xFFFF);
    const uint32_t ty = static_cast<uint32_t>(syQ16 & 0xFFFF);
    uint64_t sumA = 0u, sumR = 0u, sumG = 0u, sumB = 0u;
    for (int corner = 0; corner < 4; ++corner) {
        const int64_t px = fx0 + (corner & 1);
        const int64_t py = fy0 + (corner >> 1);
        if (px < 0 || py < 0 || px >= logo.width || py >= logo.height) continue;
        if (!StartLogoRotating(logo, static_cast<int>(px), static_cast<int>(py))) continue;
        const uint32_t wx = (corner & 1) ? tx : 65536u - tx;
        const uint32_t wy = (corner >> 1) ? ty : 65536u - ty;
        const uint64_t weight = (static_cast<uint64_t>(wx) * wy) >> 16; // Q16
        if (weight == 0u) continue;
        const uint32_t pixel = logo.argb[py * logo.width + px];
        const uint64_t aw = static_cast<uint64_t>(pixel >> 24) * weight;
        sumA += aw;
        sumR += ((pixel >> 16) & 0xFFu) * aw;
        sumG += ((pixel >> 8) & 0xFFu) * aw;
        sumB += (pixel & 0xFFu) * aw;
    }
    if (sumA == 0u) return 0u;
    uint32_t alpha = static_cast<uint32_t>((sumA + 32768u) >> 16);
    if (alpha == 0u) return 0u;
    if (alpha > 255u) alpha = 255u;
    const uint32_t r = static_cast<uint32_t>(sumR / sumA);
    const uint32_t g = static_cast<uint32_t>(sumG / sumA);
    const uint32_t b = static_cast<uint32_t>(sumB / sumA);
    return (alpha << 24) | (r << 16) | (g << 8) | b;
}

} // namespace detail

// Renders one straight-alpha ARGB frame of the Start logo into dst.
//
//   angleSteps   clockwise rotation of the pinwheel layer (0 = upright).
//   includeStaticLayer  draw the dot-matrix layer (unrotated, on top).
//   dst/dstW/dstH       output buffer; every pixel is written.
//   offsetX/offsetY     dst position of source pixel (0,0) at angle zero.
//   clip*               dst-space clip rectangle (right/bottom exclusive);
//                       pixels outside it are written fully transparent.
//   intensity256        RGB multiplier, 256 = unchanged (pressed feedback).
//
// At angleSteps == 0 the output is a bit-exact copy of the source (scaled by
// intensity), so the idle logo is unchanged.
inline void ComposeStartLogoFrame(const StartLogoLayers& logo, uint32_t angleSteps,
                                  bool includeStaticLayer, uint32_t* dst, int dstW, int dstH,
                                  int offsetX, int offsetY, int clipLeft, int clipTop,
                                  int clipRight, int clipBottom, uint32_t intensity256) {
    if (!dst || dstW <= 0 || dstH <= 0) return;
    if (clipLeft < 0) clipLeft = 0;
    if (clipTop < 0) clipTop = 0;
    if (clipRight > dstW) clipRight = dstW;
    if (clipBottom > dstH) clipBottom = dstH;
    const bool valid = logo.argb && logo.rotatingMask && logo.quarterSineQ14 &&
        logo.width > 0 && logo.width <= 64 && logo.height > 0;
    angleSteps &= (kStartLogoTurnSteps - 1u);
    const int32_t sinQ14 = valid ? StartLogoSineQ14(logo.quarterSineQ14, angleSteps) : 0;
    const int32_t cosQ14 = valid ? StartLogoSineQ14(logo.quarterSineQ14, angleSteps + kStartLogoTurnSteps / 4u) : 0;

    for (int y = 0; y < dstH; ++y) {
        for (int x = 0; x < dstW; ++x) {
            uint32_t out = 0u;
            if (valid && x >= clipLeft && x < clipRight && y >= clipTop && y < clipBottom) {
                const int sx = x - offsetX;
                const int sy = y - offsetY;
                const bool inSource = sx >= 0 && sy >= 0 && sx < logo.width && sy < logo.height;
                if (angleSteps == 0u) {
                    if (inSource && (includeStaticLayer || detail::StartLogoRotating(logo, sx, sy))) {
                        out = logo.argb[sy * logo.width + sx];
                    }
                } else {
                    // Inverse-map this destination pixel into the unrotated
                    // pinwheel (rotate by -angle about the hub).
                    const int64_t rx = (static_cast<int64_t>(sx) << 8) - logo.hubXQ8; // Q8
                    const int64_t ry = (static_cast<int64_t>(sy) << 8) - logo.hubYQ8;
                    const int64_t srcXQ16 = ((cosQ14 * rx + sinQ14 * ry) >> 6) + (static_cast<int64_t>(logo.hubXQ8) << 8);
                    const int64_t srcYQ16 = ((-sinQ14 * rx + cosQ14 * ry) >> 6) + (static_cast<int64_t>(logo.hubYQ8) << 8);
                    out = detail::StartLogoSampleRotating(logo, srcXQ16, srcYQ16);
                    if (includeStaticLayer && inSource && !detail::StartLogoRotating(logo, sx, sy)) {
                        out = detail::StartLogoOver(logo.argb[sy * logo.width + sx], out);
                    }
                }
                out = detail::StartLogoApplyIntensity(out, intensity256);
            }
            dst[y * dstW + x] = out;
        }
    }
}

// Composites a straight-alpha ARGB pixel over an opaque XRGB background.
inline uint32_t StartLogoBlendOverOpaque(uint32_t argb, uint32_t background) {
    const uint32_t a = argb >> 24;
    if (a == 0u) return background | 0xFF000000u;
    if (a == 255u) return argb | 0xFF000000u;
    const uint32_t inv = 255u - a;
    const uint32_t r = (((argb >> 16) & 0xFFu) * a + ((background >> 16) & 0xFFu) * inv + 127u) / 255u;
    const uint32_t g = (((argb >> 8) & 0xFFu) * a + ((background >> 8) & 0xFFu) * inv + 127u) / 255u;
    const uint32_t b = ((argb & 0xFFu) * a + (background & 0xFFu) * inv + 127u) / 255u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

}} // namespace gxos::gui
