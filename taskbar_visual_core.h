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
//   * TASKBAR-VISUAL2 helpers  - VisualTween, TaskbarButtonTransitions,
//                                StartMenuTransition, ApplyMenuTransition,
//                                TaskbarTooltipTimer (see the end of file).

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

// ===========================================================================
// TASKBAR-VISUAL2: short state transitions
// ===========================================================================
//
// Small, allocation-free helpers for gentle state changes:
//   * VisualTween               - eases a 0..256 level toward a target.
//   * TaskbarButtonTransitions  - per-button hover/focus/minimize/pulse levels
//                                 keyed by a stable identity.
//   * StartMenuTransition       - open/close level for the Start menu.
//   * ApplyMenuTransition       - fades and slides a freshly drawn menu over
//                                 a saved copy of the pixels behind it.
//   * TaskbarTooltipTimer       - consistent hover delay for tooltips.
//
// Levels are 0..256 (kVisualLevelMax). Times are wrap-safe 32-bit ms.

static const uint16_t kVisualLevelMax = 256u;

// Pointer feedback stays fast so the bar never feels laggy: hover brightens
// quickly and relaxes a little more slowly.
static const uint32_t kTaskbarHoverInMs = 90u;
static const uint32_t kTaskbarHoverOutMs = 160u;
static const uint32_t kTaskbarFocusMs = 150u;
static const uint32_t kTaskbarMinimizeMs = 200u;
static const uint32_t kTaskbarPulseMs = 320u;
static const uint32_t kStartMenuOpenMs = 150u;
static const uint32_t kStartMenuCloseMs = 100u;
static const int kStartMenuSlidePx = 10;
static const uint32_t kTaskbarTooltipDelayMs = 500u;

// Cubic ease-out on Q16 progress: quick response, soft landing.
inline uint32_t VisualEaseOut(uint32_t t) {
    if (t >= 65536u) return 65536u;
    const uint64_t u = 65536u - t;
    return static_cast<uint32_t>(65536u - ((u * u * u) >> 32));
}

// Blends two opaque colours by a 0..256 level (0 = base, 256 = overlay).
inline uint32_t VisualBlendLevel(uint32_t base, uint32_t overlay, uint32_t level) {
    if (level > kVisualLevelMax) level = kVisualLevelMax;
    const uint32_t inv = kVisualLevelMax - level;
    const uint32_t r = (((base >> 16) & 0xFFu) * inv + ((overlay >> 16) & 0xFFu) * level + 128u) >> 8;
    const uint32_t g = (((base >> 8) & 0xFFu) * inv + ((overlay >> 8) & 0xFFu) * level + 128u) >> 8;
    const uint32_t b = ((base & 0xFFu) * inv + (overlay & 0xFFu) * level + 128u) >> 8;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// Interpolates two integers by a 0..256 level.
inline int VisualLerp(int from, int to, uint32_t level) {
    if (level > kVisualLevelMax) level = kVisualLevelMax;
    return from + static_cast<int>((static_cast<int64_t>(to - from) * static_cast<int64_t>(level)) / 256);
}

// Eases a level toward a target. Retargeting starts from the current eased
// value and scales the duration by the distance left, so a quick reversal
// (pointer in and straight out) turns around smoothly instead of jumping.
class VisualTween {
public:
    void snap(uint16_t level) {
        from_ = to_ = clamp(level);
        durationMs_ = 0u;
    }

    // Returns true when the target changed.
    bool retarget(uint16_t target, uint32_t nowMs, uint32_t fullDurationMs) {
        target = clamp(target);
        if (target == to_) return false;
        const uint16_t current = value(nowMs);
        from_ = current;
        to_ = target;
        startMs_ = nowMs;
        const uint32_t distance = current > target ? current - target : target - current;
        durationMs_ = (fullDurationMs * distance + kVisualLevelMax - 1u) / kVisualLevelMax;
        if (durationMs_ == 0u) from_ = to_;
        return true;
    }

    uint16_t value(uint32_t nowMs) const {
        if (durationMs_ == 0u) return to_;
        const uint32_t elapsed = nowMs - startMs_;
        if (elapsed >= durationMs_) return to_;
        const uint32_t t = static_cast<uint32_t>((static_cast<uint64_t>(elapsed) << 16) / durationMs_);
        const uint32_t eased = VisualEaseOut(t);
        const int delta = static_cast<int>(to_) - static_cast<int>(from_);
        return static_cast<uint16_t>(static_cast<int>(from_) +
            static_cast<int>((static_cast<int64_t>(delta) * eased) >> 16));
    }

    bool active(uint32_t nowMs) const {
        return durationMs_ != 0u && (nowMs - startMs_) < durationMs_;
    }

    uint16_t target() const { return to_; }

private:
    static uint16_t clamp(uint16_t level) { return level > kVisualLevelMax ? kVisualLevelMax : level; }

    uint16_t from_{0u};
    uint16_t to_{0u};
    uint32_t startMs_{0u};
    uint32_t durationMs_{0u};
};

// Stable identity for a taskbar entry across rebuilds: the canonical app id
// when it has one, otherwise its primary window id.
inline uint32_t TaskbarTransitionKey(const char* appId, uint32_t windowId) {
    if (appId && appId[0]) {
        uint32_t hash = 2166136261u;
        for (const char* p = appId; *p; ++p) {
            hash ^= static_cast<uint8_t>(*p);
            hash *= 16777619u;
        }
        return hash | 1u; // odd: never collides with window keys below
    }
    return (windowId << 1) & 0xFFFFFFFEu;
}

struct TaskbarButtonLevels {
    uint16_t hover{0u};      // 0 idle .. 256 hovered
    uint16_t focus{0u};      // 0 unfocused .. 256 focused
    uint16_t minimized{0u};  // 0 shown .. 256 all windows minimized
    uint16_t pulse{0u};      // brief highlight after minimize or restore
};

// Per-button transition state. Taskbar buttons are rebuilt from window state
// every frame, so levels live here, keyed by TaskbarTransitionKey. A button
// seen for the first time starts at its current state (no animation on
// launch or boot); later changes ease. Slots not reported in a frame are
// released by endFrame().
class TaskbarButtonTransitions {
public:
    static const int kSlots = 40;

    void setReducedMotion(bool reduced) {
        reducedMotion_ = reduced;
        if (reduced) {
            for (int i = 0; i < kSlots; ++i) {
                Slot& slot = slots_[i];
                slot.hover.snap(slot.hover.target());
                slot.focus.snap(slot.focus.target());
                slot.minimized.snap(slot.minimized.target());
                slot.pulse.snap(0u);
            }
        }
    }
    bool reducedMotion() const { return reducedMotion_; }

    void beginFrame() {
        for (int i = 0; i < kSlots; ++i) slots_[i].seen = false;
    }

    TaskbarButtonLevels update(uint32_t key, bool hover, bool focus, bool minimized, uint32_t nowMs) {
        Slot* slot = find(key);
        if (!slot) {
            slot = claim(key);
            if (!slot) return immediate(hover, focus, minimized);
            slot->hover.snap(hover ? kVisualLevelMax : 0u);
            slot->focus.snap(focus ? kVisualLevelMax : 0u);
            slot->minimized.snap(minimized ? kVisualLevelMax : 0u);
            slot->pulse.snap(0u);
        } else if (reducedMotion_) {
            slot->hover.snap(hover ? kVisualLevelMax : 0u);
            slot->focus.snap(focus ? kVisualLevelMax : 0u);
            slot->minimized.snap(minimized ? kVisualLevelMax : 0u);
            slot->pulse.snap(0u);
        } else {
            slot->hover.retarget(hover ? kVisualLevelMax : 0u, nowMs, hover ? kTaskbarHoverInMs : kTaskbarHoverOutMs);
            slot->focus.retarget(focus ? kVisualLevelMax : 0u, nowMs, kTaskbarFocusMs);
            if (slot->minimized.retarget(minimized ? kVisualLevelMax : 0u, nowMs, kTaskbarMinimizeMs)) {
                // Minimize or restore: a short highlight that fades out.
                slot->pulse.snap(kVisualLevelMax);
                slot->pulse.retarget(0u, nowMs, kTaskbarPulseMs);
            }
        }
        slot->seen = true;
        TaskbarButtonLevels levels;
        levels.hover = slot->hover.value(nowMs);
        levels.focus = slot->focus.value(nowMs);
        levels.minimized = slot->minimized.value(nowMs);
        levels.pulse = slot->pulse.value(nowMs);
        return levels;
    }

    void endFrame() {
        for (int i = 0; i < kSlots; ++i) {
            if (!slots_[i].seen) slots_[i].used = false;
        }
    }

    bool active(uint32_t nowMs) const {
        for (int i = 0; i < kSlots; ++i) {
            const Slot& slot = slots_[i];
            if (!slot.used) continue;
            if (slot.hover.active(nowMs) || slot.focus.active(nowMs) ||
                slot.minimized.active(nowMs) || slot.pulse.active(nowMs)) return true;
        }
        return false;
    }

    int usedSlots() const {
        int count = 0;
        for (int i = 0; i < kSlots; ++i) count += slots_[i].used ? 1 : 0;
        return count;
    }

private:
    struct Slot {
        uint32_t key{0u};
        bool used{false};
        bool seen{false};
        VisualTween hover;
        VisualTween focus;
        VisualTween minimized;
        VisualTween pulse;
    };

    static TaskbarButtonLevels immediate(bool hover, bool focus, bool minimized) {
        TaskbarButtonLevels levels;
        levels.hover = hover ? kVisualLevelMax : 0u;
        levels.focus = focus ? kVisualLevelMax : 0u;
        levels.minimized = minimized ? kVisualLevelMax : 0u;
        return levels;
    }

    Slot* find(uint32_t key) {
        for (int i = 0; i < kSlots; ++i) {
            if (slots_[i].used && slots_[i].key == key) return &slots_[i];
        }
        return nullptr;
    }

    Slot* claim(uint32_t key) {
        for (int i = 0; i < kSlots; ++i) {
            if (!slots_[i].used) {
                slots_[i] = Slot();
                slots_[i].used = true;
                slots_[i].key = key;
                return &slots_[i];
            }
        }
        return nullptr;
    }

    Slot slots_[kSlots];
    bool reducedMotion_{false};
};

// Start menu open/close level. The menu's logical state (input routing,
// hit testing) changes immediately; this only shapes what is drawn, and a
// closing menu stays visible just for kStartMenuCloseMs.
class StartMenuTransition {
public:
    void setReducedMotion(bool reduced) {
        reducedMotion_ = reduced;
        if (reduced) level_.snap(level_.target());
    }

    // Reports the logical open state. Returns true when it changed.
    bool update(bool open, uint32_t nowMs) {
        if (open == open_ && initialized_) return false;
        const bool first = !initialized_;
        initialized_ = true;
        open_ = open;
        if (first || reducedMotion_) {
            level_.snap(open ? kVisualLevelMax : 0u);
        } else {
            level_.retarget(open ? kVisualLevelMax : 0u, nowMs, open ? kStartMenuOpenMs : kStartMenuCloseMs);
        }
        return true;
    }

    uint16_t level(uint32_t nowMs) const { return level_.value(nowMs); }
    bool active(uint32_t nowMs) const { return level_.active(nowMs); }
    // True while anything of the menu should be drawn.
    bool visible(uint32_t nowMs) const { return open_ || level_.value(nowMs) > 0u; }
    bool open() const { return open_; }

private:
    VisualTween level_;
    bool open_{false};
    bool initialized_{false};
    bool reducedMotion_{false};
};

// Slide offset for a menu at a given level: the menu travels kStartMenuSlidePx
// toward its final place from the taskbar side. dockDx/dockDy point from the
// menu toward the taskbar (for a bottom taskbar: 0, +1).
inline void StartMenuSlideOffset(uint32_t level, int dockDx, int dockDy, int& outDx, int& outDy) {
    const int travel = VisualLerp(kStartMenuSlidePx, 0, level);
    outDx = dockDx * travel;
    outDy = dockDy * travel;
}

// Composites a freshly drawn menu over the saved background in place.
//
// `pixels` (row stride `stride`) holds the drawn menu inside the rectangle
// (x, y, w, h); `background` (w*h, row stride w) holds what was there before
// the menu was drawn. The result shows the menu shifted by (offsetX, offsetY)
// and blended over the background at `alpha` (0..256). Menu pixels shifted
// outside the rectangle are dropped, and uncovered pixels show background.
inline void ApplyMenuTransition(uint32_t* pixels, int stride, int x, int y, int w, int h,
                                const uint32_t* background, uint32_t alpha,
                                int offsetX, int offsetY) {
    if (!pixels || !background || w <= 0 || h <= 0) return;
    if (alpha > kVisualLevelMax) alpha = kVisualLevelMax;
    // Read the menu from (col - offsetX, row - offsetY). Walk away from the
    // source so each pixel is read before it is overwritten.
    const int rowStart = offsetY > 0 ? h - 1 : 0;
    const int rowEnd = offsetY > 0 ? -1 : h;
    const int rowStep = offsetY > 0 ? -1 : 1;
    const int colStart = offsetX > 0 ? w - 1 : 0;
    const int colEnd = offsetX > 0 ? -1 : w;
    const int colStep = offsetX > 0 ? -1 : 1;
    for (int row = rowStart; row != rowEnd; row += rowStep) {
        uint32_t* dstRow = pixels + static_cast<int64_t>(y + row) * stride + x;
        const uint32_t* bgRow = background + static_cast<int64_t>(row) * w;
        const int srcRowIndex = row - offsetY;
        const bool srcRowValid = srcRowIndex >= 0 && srcRowIndex < h;
        const uint32_t* srcRow = pixels + static_cast<int64_t>(y + srcRowIndex) * stride + x;
        for (int col = colStart; col != colEnd; col += colStep) {
            const int srcCol = col - offsetX;
            const uint32_t bg = bgRow[col];
            if (!srcRowValid || srcCol < 0 || srcCol >= w) {
                dstRow[col] = bg;
                continue;
            }
            dstRow[col] = VisualBlendLevel(bg, srcRow[srcCol], alpha);
        }
    }
}

// Shows a tooltip only after the pointer rests on one item for
// kTaskbarTooltipDelayMs. Moving to another item restarts the delay; any
// suppression (button held, menu or preview open) hides it and restarts the
// delay, so a tooltip never flashes during a click.
class TaskbarTooltipTimer {
public:
    // itemKey 0 means "no item". Returns true when this call changed
    // whether a tooltip is visible (a redraw is then worthwhile).
    bool update(uint32_t itemKey, bool suppressed, uint32_t nowMs) {
        const bool wasVisible = visible(nowMs);
        const uint32_t key = suppressed ? 0u : itemKey;
        if (key != key_) {
            key_ = key;
            sinceMs_ = nowMs;
        }
        return wasVisible != visible(nowMs);
    }

    bool visible(uint32_t nowMs) const {
        return key_ != 0u && (nowMs - sinceMs_) >= kTaskbarTooltipDelayMs;
    }

    // Milliseconds until the pending tooltip appears; 0 when none is pending.
    uint32_t msUntilVisible(uint32_t nowMs) const {
        if (key_ == 0u) return 0u;
        const uint32_t elapsed = nowMs - sinceMs_;
        return elapsed >= kTaskbarTooltipDelayMs ? 0u : kTaskbarTooltipDelayMs - elapsed;
    }

    uint32_t item() const { return key_; }

private:
    uint32_t key_{0u};
    uint32_t sinceMs_{0u};
};

}} // namespace gxos::gui
