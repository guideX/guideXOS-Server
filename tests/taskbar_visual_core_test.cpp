// TASKBAR-VISUAL1/VISUAL2: deterministic tests for taskbar_visual_core.h.
//
// Optional: pass an output directory to also write offline renders of the
// Start logo spin (PPM) for visual review. Those renders exercise the same
// ComposeStartLogoFrame path both renderers use; they are not guest captures.

#include "taskbar_visual_core.h"
#include "kernel/core/include/kernel/startmenubutton_img.h"
#include "kernel/core/include/kernel/start_logo_layers.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace gxos::gui;

static int g_failures = 0;
static int g_assertions = 0;

#define CHECK(cond) do { ++g_assertions; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static StartLogoLayers logoLayers() {
    StartLogoLayers logo;
    logo.argb = kStartBtnImg;
    logo.width = static_cast<int>(kStartBtnImgW);
    logo.height = static_cast<int>(kStartBtnImgH);
    logo.rotatingMask = kStartLogoRotatingMask;
    logo.hubXQ8 = kStartLogoHubXQ8;
    logo.hubYQ8 = kStartLogoHubYQ8;
    logo.quarterSineQ14 = kStartLogoQuarterSineQ14;
    return logo;
}

static void testEasing() {
    CHECK(StartLogoSpinEase(0u) == 0u);
    CHECK(StartLogoSpinEase(65536u) == 65536u);
    CHECK(StartLogoSpinEase(70000u) == 65536u);
    uint32_t previous = 0u;
    bool monotonic = true;
    uint32_t largestStep = 0u;
    for (uint32_t t = 0u; t <= 65536u; t += 64u) {
        const uint32_t value = StartLogoSpinEase(t);
        if (value < previous) monotonic = false;
        if (value - previous > largestStep) largestStep = value - previous;
        previous = value;
    }
    CHECK(monotonic);
    // Continuous: no 64-unit input step moves the output by more than ~2.5%.
    CHECK(largestStep < 1700u);
    // Joint continuity at t = 0.3.
    const uint32_t before = StartLogoSpinEase(19660u);
    const uint32_t after = StartLogoSpinEase(19662u);
    CHECK(after >= before && after - before < 16u);
    // Acceleration then deceleration: early and late quarters move less than
    // the middle half.
    const uint32_t q1 = StartLogoSpinEase(16384u);
    const uint32_t q3 = StartLogoSpinEase(49152u);
    // The quadratic lead-in covers about 27% of the turn in the first quarter
    // of the time: responsive, but still an acceleration from rest.
    CHECK(q1 > 13107u && q1 < 22938u);
    CHECK(65536u - q3 < 16384u);
    CHECK(q3 - q1 > 32768u);
    // Responsive start: visibly moving within the first 10% of the duration.
    CHECK(StartLogoSpinEase(6554u) > 1000u);
}

static void testSpinEntryAndCompletion() {
    StartLogoSpinAnimator spin;
    CHECK(!spin.active(0u));
    CHECK(spin.angleSteps(0u) == 0u);
    CHECK(spin.updateHover(true, 1000u));
    CHECK(spin.active(1000u));
    CHECK(spin.spinCount() == 1u);
    // Minor pointer movement inside the button reports hover again: no restart.
    CHECK(!spin.updateHover(true, 1010u));
    CHECK(!spin.updateHover(true, 1300u));
    CHECK(spin.spinCount() == 1u);
    // Angle advances monotonically and stays within one turn.
    uint32_t last = 0u;
    bool advancing = true;
    for (uint32_t t = 1000u; t < 1000u + kStartLogoSpinDurationMs; t += 8u) {
        const uint32_t angle = spin.angleSteps(t);
        if (angle < last) advancing = false;
        last = angle;
    }
    CHECK(advancing);
    CHECK(last > kStartLogoTurnSteps * 9u / 10u);
    CHECK(spin.angleSteps(1000u + kStartLogoSpinDurationMs / 2u) > 0u);
    // Finishes upright and retires.
    CHECK(!spin.active(1000u + kStartLogoSpinDurationMs));
    CHECK(spin.angleSteps(1000u + kStartLogoSpinDurationMs) == 0u);
    CHECK(!spin.step(1000u + kStartLogoSpinDurationMs));
    CHECK(spin.hovered());
}

static void testExitAndRapidReentry() {
    StartLogoSpinAnimator spin;
    CHECK(spin.updateHover(true, 0u));
    // Exit mid-spin: the rotation keeps going to upright.
    CHECK(!spin.updateHover(false, 200u));
    CHECK(spin.active(300u));
    CHECK(spin.angleSteps(300u) > 0u);
    // Rapid re-entry during the spin does not restart it.
    CHECK(!spin.updateHover(true, 260u));
    CHECK(!spin.updateHover(false, 280u));
    CHECK(!spin.updateHover(true, 300u));
    CHECK(spin.spinCount() == 1u);
    CHECK(spin.angleSteps(600u) > spin.angleSteps(300u));
    CHECK(!spin.active(kStartLogoSpinDurationMs));
    // Leave, then come back after the rotation finished but within the
    // re-arm window: edge jitter does not trigger another spin.
    CHECK(!spin.updateHover(false, 900u));
    CHECK(!spin.updateHover(true, 900u + kStartLogoSpinRearmMs - 1u));
    CHECK(spin.spinCount() == 1u);
    // A deliberate re-entry after the re-arm window spins again.
    CHECK(!spin.updateHover(false, 1200u));
    CHECK(spin.updateHover(true, 1200u + kStartLogoSpinRearmMs));
    CHECK(spin.spinCount() == 2u);
}

static void testReducedMotionAndCancel() {
    StartLogoSpinAnimator spin;
    spin.setReducedMotion(true);
    CHECK(!spin.updateHover(true, 50u));
    CHECK(spin.hovered());
    CHECK(!spin.active(60u));
    CHECK(spin.angleSteps(60u) == 0u);
    spin.setReducedMotion(false);
    CHECK(!spin.updateHover(false, 100u));
    CHECK(spin.updateHover(true, 100u + kStartLogoSpinRearmMs));
    // Turning reduced motion on mid-spin stops immediately, upright.
    spin.setReducedMotion(true);
    CHECK(!spin.active(400u));
    CHECK(spin.angleSteps(400u) == 0u);
    StartLogoSpinAnimator cancelled;
    CHECK(cancelled.updateHover(true, 10u));
    cancelled.cancel();
    CHECK(!cancelled.active(20u));
    CHECK(cancelled.angleSteps(20u) == 0u);
}

static void testTimerWrap() {
    StartLogoSpinAnimator spin;
    const uint32_t start = 0xFFFFFF00u; // 256 ms before the 32-bit wrap
    CHECK(spin.updateHover(true, start));
    CHECK(spin.active(start + 100u));
    CHECK(spin.active(0x00000100u));    // wrapped, 512 ms elapsed
    CHECK(spin.angleSteps(0x00000100u) > 0u);
    CHECK(!spin.active(start + kStartLogoSpinDurationMs));
    CHECK(StartLogoFrameDue(0x00000005u, 0xFFFFFFF0u));
    CHECK(!StartLogoFrameDue(0x00000005u, 0x00000000u));
}

static void testPressAndVisualState() {
    TaskbarPressTracker press;
    const TaskbarVisualRect start{4, 4, 104, 36};
    const TaskbarVisualRect app{120, 6, 220, 34};
    CHECK(!press.pressed(start, 10, 10));
    press.pointerDown(10, 10);
    CHECK(press.held());
    CHECK(press.pressed(start, 20, 20));
    CHECK(!press.pressed(start, 150, 20));   // dragged off: not pressed
    CHECK(!press.pressed(app, 150, 20));     // press began elsewhere
    press.pointerUp();
    CHECK(!press.pressed(start, 20, 20));
    CHECK(start.contains(4, 4) && !start.contains(104, 10) && !start.contains(10, 36));

    CHECK(DecideTaskbarButtonVisual(false, false, false) == TaskbarButtonVisual::Idle);
    CHECK(DecideTaskbarButtonVisual(true, false, false) == TaskbarButtonVisual::Hover);
    CHECK(DecideTaskbarButtonVisual(true, true, false) == TaskbarButtonVisual::Pressed);
    CHECK(DecideTaskbarButtonVisual(false, false, true) == TaskbarButtonVisual::Active);
    CHECK(DecideTaskbarButtonVisual(true, false, true) == TaskbarButtonVisual::ActiveHover);
    CHECK(DecideTaskbarButtonVisual(true, true, true) == TaskbarButtonVisual::ActivePressed);
    CHECK(TaskbarVisualIsPressed(TaskbarButtonVisual::ActivePressed));
    CHECK(!TaskbarVisualIsPressed(TaskbarButtonVisual::ActiveHover));
    CHECK(TaskbarVisualIsActive(TaskbarButtonVisual::ActiveHover));
    CHECK(!TaskbarVisualIsActive(TaskbarButtonVisual::Hover));

    CHECK(TaskbarVisualBlend(0x000000u, 0xFFFFFFu, 0u) == 0xFF000000u);
    CHECK(TaskbarVisualBlend(0x000000u, 0xFFFFFFu, 100u) == 0xFFFFFFFFu);
    CHECK(TaskbarVisualBlend(0x000000u, 0xC8C8C8u, 50u) == 0xFF646464u);
}

static uint64_t alphaSum(const std::vector<uint32_t>& frame) {
    uint64_t sum = 0u;
    for (uint32_t pixel : frame) sum += pixel >> 24;
    return sum;
}

static void testLayerMask() {
    CHECK(kStartLogoLayerW == kStartBtnImgW);
    CHECK(kStartLogoLayerH == kStartBtnImgH);
    int rotating = 0;
    int staticPixels = 0;
    bool maskOnlyOnVisible = true;
    for (uint32_t y = 0; y < kStartBtnImgH; ++y) {
        CHECK((kStartLogoRotatingMask[y] >> kStartBtnImgW) == 0ull);
        for (uint32_t x = 0; x < kStartBtnImgW; ++x) {
            const bool visible = (kStartBtnImg[y * kStartBtnImgW + x] >> 24) != 0u;
            const bool inMask = ((kStartLogoRotatingMask[y] >> x) & 1ull) != 0ull;
            if (inMask && !visible) maskOnlyOnVisible = false;
            if (inMask) ++rotating;
            else if (visible) ++staticPixels;
        }
    }
    CHECK(maskOnlyOnVisible);
    CHECK(rotating > 300);      // the pinwheel
    CHECK(staticPixels > 60);   // the dot matrix
    // Every visible pixel right of x = 32 is dot matrix (static).
    bool rightIsStatic = true;
    for (uint32_t y = 0; y < kStartBtnImgH; ++y)
        if ((kStartLogoRotatingMask[y] >> 33) != 0ull) rightIsStatic = false;
    CHECK(rightIsStatic);
    CHECK(StartLogoSineQ14(kStartLogoQuarterSineQ14, 0u) == 0);
    CHECK(StartLogoSineQ14(kStartLogoQuarterSineQ14, 256u) == 16384);
    CHECK(StartLogoSineQ14(kStartLogoQuarterSineQ14, 512u) == 0);
    CHECK(StartLogoSineQ14(kStartLogoQuarterSineQ14, 768u) == -16384);
    CHECK(StartLogoSineQ14(kStartLogoQuarterSineQ14, 1024u + 256u) == 16384);
}

static void testComposeFrames() {
    const StartLogoLayers logo = logoLayers();
    const int w = static_cast<int>(kStartBtnImgW);
    const int h = static_cast<int>(kStartBtnImgH);

    // Upright: bit-exact copy of the original logo.
    std::vector<uint32_t> frame(static_cast<size_t>(w * h), 0xDEADBEEFu);
    ComposeStartLogoFrame(logo, 0u, true, frame.data(), w, h, 0, 0, 0, 0, w, h, 256u);
    bool exact = true;
    for (int i = 0; i < w * h; ++i) if (frame[i] != kStartBtnImg[i]) exact = false;
    CHECK(exact);
    // A full turn is the same as upright.
    std::vector<uint32_t> fullTurn(static_cast<size_t>(w * h), 0u);
    ComposeStartLogoFrame(logo, kStartLogoTurnSteps, true, fullTurn.data(), w, h, 0, 0, 0, 0, w, h, 256u);
    CHECK(fullTurn == frame);

    // With margin, a rotated frame keeps the static dot matrix exactly where it was.
    const int margin = 4;
    const int mw = w + margin * 2;
    const int mh = h + margin * 2;
    std::vector<uint32_t> upright(static_cast<size_t>(mw * mh), 0u);
    std::vector<uint32_t> quarter(static_cast<size_t>(mw * mh), 0u);
    std::vector<uint32_t> eighth(static_cast<size_t>(mw * mh), 0u);
    ComposeStartLogoFrame(logo, 0u, true, upright.data(), mw, mh, margin, margin, 0, 0, mw, mh, 256u);
    ComposeStartLogoFrame(logo, 256u, true, quarter.data(), mw, mh, margin, margin, 0, 0, mw, mh, 256u);
    ComposeStartLogoFrame(logo, 128u, true, eighth.data(), mw, mh, margin, margin, 0, 0, mw, mh, 256u);
    CHECK(quarter != upright);
    bool dotsSteady = true;
    for (int y = 0; y < h; ++y)
        for (int x = 33; x < w; ++x) {
            const uint32_t now = quarter[(y + margin) * mw + x + margin];
            const uint32_t was = upright[(y + margin) * mw + x + margin];
            // Fully transparent pixels may differ in their (invisible) colour.
            if ((now >> 24) != 0u || (was >> 24) != 0u) {
                if (now != was) dotsSteady = false;
            }
        }
    CHECK(dotsSteady);
    // Rotation preserves ink within 12%.
    const uint64_t uprightInk = alphaSum(upright);
    const uint64_t quarterInk = alphaSum(quarter);
    CHECK(quarterInk * 100u > uprightInk * 88u && quarterInk * 100u < uprightInk * 112u);
    // Eight blades: a 45-degree turn looks close to upright around the hub.
    uint64_t diff45 = 0u;
    for (int y = 0; y < mh; ++y) {
        for (int x = 0; x < mw; ++x) {
            const int a0 = static_cast<int>(upright[y * mw + x] >> 24);
            const int a45 = static_cast<int>(eighth[y * mw + x] >> 24);
            diff45 += static_cast<uint64_t>(a0 > a45 ? a0 - a45 : a45 - a0);
        }
    }
    CHECK(diff45 < uprightInk / 2u);

    // Pinwheel-only rendering omits the dot matrix.
    std::vector<uint32_t> pinwheel(static_cast<size_t>(w * h), 0u);
    ComposeStartLogoFrame(logo, 0u, false, pinwheel.data(), w, h, 0, 0, 0, 0, w, h, 256u);
    bool noDots = true;
    for (int y = 0; y < h; ++y) if ((pinwheel[y * w + 40] >> 24) != 0u) noDots = false;
    CHECK(noDots);
    CHECK(alphaSum(pinwheel) < alphaSum(frame));

    // Clip: everything outside the clip rectangle is transparent.
    std::vector<uint32_t> clipped(static_cast<size_t>(mw * mh), 0xFFFFFFFFu);
    ComposeStartLogoFrame(logo, 300u, true, clipped.data(), mw, mh, margin, margin, 6, 6, mw - 6, mh - 6, 256u);
    bool clipHonoured = true;
    for (int y = 0; y < mh; ++y)
        for (int x = 0; x < mw; ++x)
            if ((x < 6 || y < 6 || x >= mw - 6 || y >= mh - 6) && clipped[y * mw + x] != 0u) clipHonoured = false;
    CHECK(clipHonoured);

    // Intensity dims colour, not coverage.
    std::vector<uint32_t> dimmed(static_cast<size_t>(w * h), 0u);
    ComposeStartLogoFrame(logo, 0u, true, dimmed.data(), w, h, 0, 0, 0, 0, w, h, 192u);
    bool dimmedOk = true;
    for (int i = 0; i < w * h; ++i) {
        if ((dimmed[i] >> 24) != (kStartBtnImg[i] >> 24)) dimmedOk = false;
        if ((kStartBtnImg[i] >> 24) != 0u && ((dimmed[i] >> 16) & 0xFFu) > ((kStartBtnImg[i] >> 16) & 0xFFu)) dimmedOk = false;
    }
    CHECK(dimmedOk);
    CHECK(((dimmed[19] >> 16) & 0xFFu) == ((0xFFu * 192u) >> 8));

    // Null or invalid input writes a fully transparent frame.
    StartLogoLayers invalid;
    std::vector<uint32_t> empty(16u, 0x12345678u);
    ComposeStartLogoFrame(invalid, 10u, true, empty.data(), 4, 4, 0, 0, 0, 0, 4, 4, 256u);
    bool allClear = true;
    for (uint32_t pixel : empty) if (pixel != 0u) allClear = false;
    CHECK(allClear);

    CHECK(StartLogoBlendOverOpaque(0x00FFFFFFu, 0x203040u) == 0xFF203040u);
    CHECK(StartLogoBlendOverOpaque(0xFFFFFFFFu, 0x203040u) == 0xFFFFFFFFu);
    CHECK(StartLogoBlendOverOpaque(0x80FFFFFFu, 0x000000u) == 0xFF808080u);
}

// ---------------------------------------------------------------------------
// TASKBAR-VISUAL2 transitions
// ---------------------------------------------------------------------------

static void testVisualEaseAndBlend() {
    CHECK(VisualEaseOut(0u) == 0u);
    CHECK(VisualEaseOut(65536u) == 65536u);
    CHECK(VisualEaseOut(80000u) == 65536u);
    uint32_t previous = 0u;
    bool monotonic = true;
    for (uint32_t t = 0u; t <= 65536u; t += 256u) {
        const uint32_t value = VisualEaseOut(t);
        if (value < previous) monotonic = false;
        previous = value;
    }
    CHECK(monotonic);
    CHECK(VisualEaseOut(32768u) > 32768u); // ease-out: ahead of linear at midpoint
    CHECK(VisualBlendLevel(0xFF000000u, 0xFFFFFFFFu, 0u) == 0xFF000000u);
    CHECK(VisualBlendLevel(0xFF000000u, 0xFFFFFFFFu, 256u) == 0xFFFFFFFFu);
    CHECK(VisualBlendLevel(0xFF000000u, 0xFFFFFFFFu, 999u) == 0xFFFFFFFFu);
    CHECK(VisualBlendLevel(0xFF000000u, 0xFFC86440u, 128u) == 0xFF643220u);
    CHECK(VisualLerp(10, 0, 0u) == 10);
    CHECK(VisualLerp(10, 0, 256u) == 0);
    CHECK(VisualLerp(0, 100, 128u) == 50);
}

static void testVisualTween() {
    VisualTween tween;
    tween.snap(0u);
    CHECK(tween.value(5u) == 0u);
    CHECK(!tween.active(5u));
    CHECK(tween.retarget(256u, 1000u, 100u));
    CHECK(!tween.retarget(256u, 1010u, 100u)); // same target: no restart
    CHECK(tween.active(1000u));
    CHECK(tween.value(1000u) == 0u);
    const uint16_t mid = tween.value(1050u);
    CHECK(mid > 128u && mid < 256u); // ease-out is past halfway at half time
    CHECK(tween.value(1100u) == 256u);
    CHECK(!tween.active(1100u));

    // Reversal mid-way starts from the current value and takes only the
    // remaining distance's share of the duration.
    tween.snap(0u);
    tween.retarget(256u, 2000u, 100u);
    const uint16_t at = tween.value(2030u);
    tween.retarget(0u, 2030u, 200u);
    CHECK(tween.value(2030u) == at);
    CHECK(tween.active(2031u));
    const uint32_t expectedMs = (200u * at + 255u) / 256u;
    CHECK(tween.value(2030u + expectedMs) == 0u);
    CHECK(tween.value(2030u + expectedMs / 2u) < at);

    // Wrap-safe timing.
    tween.snap(0u);
    tween.retarget(256u, 0xFFFFFFF0u, 64u);
    CHECK(tween.active(0x10u));
    CHECK(tween.value(0x30u) == 256u);
}

static void testButtonTransitions() {
    TaskbarButtonTransitions transitions;
    const uint32_t notepad = TaskbarTransitionKey("app.notepad", 0u);
    const uint32_t clock = TaskbarTransitionKey("app.clock", 7u);
    const uint32_t anon = TaskbarTransitionKey("", 1001u);
    CHECK(notepad != clock);
    CHECK((notepad & 1u) == 1u && (anon & 1u) == 0u);
    CHECK(TaskbarTransitionKey(nullptr, 1001u) == anon);

    // First sight snaps to the current state: no animation on appearance.
    transitions.beginFrame();
    TaskbarButtonLevels levels = transitions.update(notepad, false, true, false, 100u);
    transitions.update(clock, false, false, true, 100u);
    transitions.endFrame();
    CHECK(levels.focus == 256u && levels.hover == 0u && levels.pulse == 0u);
    CHECK(!transitions.active(100u));
    CHECK(transitions.usedSlots() == 2);

    // Hover eases in quickly.
    transitions.beginFrame();
    levels = transitions.update(notepad, true, true, false, 200u);
    transitions.update(clock, false, false, true, 200u);
    transitions.endFrame();
    CHECK(levels.hover == 0u);
    CHECK(transitions.active(201u));
    transitions.beginFrame();
    levels = transitions.update(notepad, true, true, false, 200u + kTaskbarHoverInMs / 2u);
    transitions.update(clock, false, false, true, 200u + kTaskbarHoverInMs / 2u);
    transitions.endFrame();
    CHECK(levels.hover > 128u && levels.hover < 256u);
    transitions.beginFrame();
    levels = transitions.update(notepad, true, true, false, 200u + kTaskbarHoverInMs);
    transitions.update(clock, false, false, true, 200u + kTaskbarHoverInMs);
    transitions.endFrame();
    CHECK(levels.hover == 256u);
    CHECK(!transitions.active(200u + kTaskbarHoverInMs));

    // Restore (minimized -> shown) eases the indicator and fires a pulse.
    transitions.beginFrame();
    transitions.update(notepad, false, false, false, 1000u);
    TaskbarButtonLevels restored = transitions.update(clock, false, true, false, 1000u);
    transitions.endFrame();
    CHECK(restored.minimized == 256u && restored.pulse == 256u && restored.focus == 0u);
    transitions.beginFrame();
    transitions.update(notepad, false, false, false, 1000u + kTaskbarPulseMs / 2u);
    restored = transitions.update(clock, false, true, false, 1000u + kTaskbarPulseMs / 2u);
    transitions.endFrame();
    CHECK(restored.minimized < 32u); // 160 ms into the 200 ms ease-out: nearly done
    CHECK(restored.pulse > 0u && restored.pulse < 256u);
    CHECK(restored.focus == 256u);
    transitions.beginFrame();
    transitions.update(notepad, false, false, false, 1000u + kTaskbarPulseMs);
    restored = transitions.update(clock, false, true, false, 1000u + kTaskbarPulseMs);
    transitions.endFrame();
    CHECK(restored.pulse == 0u);
    CHECK(!transitions.active(1000u + kTaskbarPulseMs));

    // Focus changes alone do not pulse.
    transitions.beginFrame();
    TaskbarButtonLevels focusOnly = transitions.update(notepad, false, true, false, 2000u);
    transitions.update(clock, false, false, false, 2000u);
    transitions.endFrame();
    CHECK(focusOnly.pulse == 0u && focusOnly.focus == 0u);

    // Buttons that disappear release their slot; reappearing snaps again.
    transitions.beginFrame();
    transitions.update(notepad, false, true, false, 3000u);
    transitions.endFrame();
    CHECK(transitions.usedSlots() == 1);
    transitions.beginFrame();
    transitions.update(notepad, false, true, false, 3001u);
    TaskbarButtonLevels again = transitions.update(clock, true, false, true, 3001u);
    transitions.endFrame();
    CHECK(again.hover == 256u && again.minimized == 256u && again.pulse == 0u);

    // Reduced motion: every change is immediate and nothing animates.
    transitions.setReducedMotion(true);
    transitions.beginFrame();
    TaskbarButtonLevels reduced = transitions.update(clock, false, true, false, 4000u);
    transitions.update(notepad, true, false, true, 4000u);
    transitions.endFrame();
    CHECK(reduced.hover == 0u && reduced.focus == 256u && reduced.minimized == 0u && reduced.pulse == 0u);
    CHECK(!transitions.active(4000u));

    // Table exhaustion degrades to immediate levels instead of failing.
    TaskbarButtonTransitions full;
    full.beginFrame();
    for (int i = 0; i < TaskbarButtonTransitions::kSlots; ++i)
        full.update(TaskbarTransitionKey("", static_cast<uint32_t>(i + 1)), false, false, false, 0u);
    TaskbarButtonLevels overflow = full.update(TaskbarTransitionKey("", 999u), true, true, true, 0u);
    full.endFrame();
    CHECK(overflow.hover == 256u && overflow.focus == 256u && overflow.minimized == 256u);
}

static void testStartMenuTransition() {
    StartMenuTransition menu;
    menu.update(false, 0u); // boot state: closed, no animation
    CHECK(!menu.visible(0u) && !menu.active(0u));
    CHECK(menu.update(true, 100u));
    CHECK(!menu.update(true, 110u));
    CHECK(menu.visible(100u));
    CHECK(menu.level(100u) == 0u);
    const uint16_t half = menu.level(100u + kStartMenuOpenMs / 2u);
    CHECK(half > 128u && half < 256u);
    CHECK(menu.level(100u + kStartMenuOpenMs) == 256u);
    CHECK(!menu.active(100u + kStartMenuOpenMs));

    // Closing keeps it drawn only for the short close duration.
    CHECK(menu.update(false, 1000u));
    CHECK(!menu.open());
    CHECK(menu.visible(1000u + kStartMenuCloseMs / 2u));
    CHECK(menu.level(1000u + kStartMenuCloseMs / 2u) < 256u);
    CHECK(!menu.visible(1000u + kStartMenuCloseMs));

    // Reopening mid-close turns around from where it is.
    menu.update(true, 2000u);
    menu.update(false, 2000u + kStartMenuOpenMs);
    menu.update(true, 2000u + kStartMenuOpenMs + 30u);
    const uint16_t resumed = menu.level(2000u + kStartMenuOpenMs + 30u);
    CHECK(resumed > 0u && resumed < 256u);
    CHECK(menu.level(2000u + kStartMenuOpenMs + 30u + kStartMenuOpenMs) == 256u);

    StartMenuTransition reduced;
    reduced.setReducedMotion(true);
    reduced.update(false, 0u);
    reduced.update(true, 10u);
    CHECK(reduced.level(10u) == 256u && !reduced.active(10u));
    reduced.update(false, 20u);
    CHECK(!reduced.visible(20u));

    int dx = 0, dy = 0;
    StartMenuSlideOffset(0u, 0, 1, dx, dy);
    CHECK(dx == 0 && dy == kStartMenuSlidePx);
    StartMenuSlideOffset(256u, 0, 1, dx, dy);
    CHECK(dx == 0 && dy == 0);
    StartMenuSlideOffset(0u, -1, 0, dx, dy);
    CHECK(dx == -kStartMenuSlidePx && dy == 0);
}

static void testApplyMenuTransition() {
    const int stride = 8, w = 4, h = 4, x = 2, y = 1;
    const uint32_t bgColor = 0xFF102030u;
    const uint32_t menuColor = 0xFFF0E0D0u;
    std::vector<uint32_t> background(static_cast<size_t>(w * h), bgColor);
    auto freshScreen = [&]() {
        std::vector<uint32_t> screen(static_cast<size_t>(stride * 7), 0xFF000000u);
        for (int row = 0; row < h; ++row)
            for (int col = 0; col < w; ++col)
                screen[static_cast<size_t>((y + row) * stride + x + col)] = menuColor + static_cast<uint32_t>(row);
        return screen;
    };

    // Fully open, no offset: unchanged.
    std::vector<uint32_t> screen = freshScreen();
    const std::vector<uint32_t> original = screen;
    ApplyMenuTransition(screen.data(), stride, x, y, w, h, background.data(), 256u, 0, 0);
    CHECK(screen == original);

    // Fully transparent: background restored, nothing outside touched.
    screen = freshScreen();
    ApplyMenuTransition(screen.data(), stride, x, y, w, h, background.data(), 0u, 0, 0);
    bool restored = true, outsideUntouched = true;
    for (int row = 0; row < 7; ++row)
        for (int col = 0; col < stride; ++col) {
            const bool inside = row >= y && row < y + h && col >= x && col < x + w;
            const uint32_t value = screen[static_cast<size_t>(row * stride + col)];
            if (inside && value != bgColor) restored = false;
            if (!inside && value != 0xFF000000u) outsideUntouched = false;
        }
    CHECK(restored);
    CHECK(outsideUntouched);

    // Slide down by one row: the top row shows background, each other row
    // shows the menu row above it (read before overwrite).
    screen = freshScreen();
    ApplyMenuTransition(screen.data(), stride, x, y, w, h, background.data(), 256u, 0, 1);
    CHECK(screen[static_cast<size_t>(y * stride + x)] == bgColor);
    CHECK(screen[static_cast<size_t>((y + 1) * stride + x)] == menuColor + 0u);
    CHECK(screen[static_cast<size_t>((y + 3) * stride + x + 3)] == menuColor + 2u);

    // Slide up and left: the bottom row / right column show background.
    screen = freshScreen();
    ApplyMenuTransition(screen.data(), stride, x, y, w, h, background.data(), 256u, -1, -1);
    CHECK(screen[static_cast<size_t>((y + h - 1) * stride + x)] == bgColor);
    CHECK(screen[static_cast<size_t>(y * stride + x + w - 1)] == bgColor);
    CHECK(screen[static_cast<size_t>(y * stride + x)] == menuColor + 1u);

    // Half alpha blends.
    screen = freshScreen();
    ApplyMenuTransition(screen.data(), stride, x, y, w, h, background.data(), 128u, 0, 0);
    CHECK(screen[static_cast<size_t>(y * stride + x)] == VisualBlendLevel(bgColor, menuColor, 128u));
}

static void testTooltipTimer() {
    TaskbarTooltipTimer tooltip;
    CHECK(!tooltip.visible(0u));
    CHECK(!tooltip.update(5u, false, 1000u));
    CHECK(!tooltip.visible(1000u + kTaskbarTooltipDelayMs - 1u));
    CHECK(tooltip.msUntilVisible(1000u) == kTaskbarTooltipDelayMs);
    CHECK(tooltip.visible(1000u + kTaskbarTooltipDelayMs));
    CHECK(tooltip.msUntilVisible(1000u + kTaskbarTooltipDelayMs) == 0u);
    // Staying on the same item keeps it.
    CHECK(!tooltip.update(5u, false, 1000u + kTaskbarTooltipDelayMs + 20u));
    CHECK(tooltip.visible(1000u + kTaskbarTooltipDelayMs + 20u));
    // A press hides it immediately and restarts the delay afterwards.
    const uint32_t pressAt = 2000u;
    CHECK(tooltip.update(5u, true, pressAt));
    CHECK(!tooltip.visible(pressAt));
    tooltip.update(5u, false, pressAt + 10u);
    CHECK(!tooltip.visible(pressAt + 10u + kTaskbarTooltipDelayMs - 1u));
    CHECK(tooltip.visible(pressAt + 10u + kTaskbarTooltipDelayMs));
    // Moving to another item restarts the delay.
    tooltip.update(6u, false, 3000u);
    CHECK(!tooltip.visible(3000u + 100u));
    CHECK(tooltip.item() == 6u);
    // Leaving clears it.
    tooltip.update(0u, false, 4000u);
    CHECK(!tooltip.visible(9000u) && tooltip.msUntilVisible(9000u) == 0u);
}

static void writeRenders(const std::string& directory) {
    // Contact-sheet frames of the native Start button (100x32 fill, centred
    // logo) along the eased timeline: every 60 ms across one spin.
    const StartLogoLayers logo = logoLayers();
    const int bw = 100, bh = 32;
    const uint32_t fill = 0xFF3A527Fu; // native hover fill
    StartLogoSpinAnimator spin;
    spin.updateHover(true, 0u);
    int index = 0;
    for (uint32_t t = 0u; t <= kStartLogoSpinDurationMs; t += 60u, ++index) {
        std::vector<uint32_t> frame(static_cast<size_t>(bw * bh), 0u);
        const int offX = (bw - static_cast<int>(kStartBtnImgW)) / 2;
        ComposeStartLogoFrame(logo, spin.angleSteps(t), true, frame.data(), bw, bh, offX, 0, 1, 1, bw - 1, bh - 1, 256u);
        char name[64];
        std::snprintf(name, sizeof(name), "/spin-%02d-%03ums.ppm", index, t);
        FILE* file = std::fopen((directory + name).c_str(), "wb");
        if (!file) { std::printf("WARN could not write %s\n", (directory + name).c_str()); return; }
        std::fprintf(file, "P6\n%d %d\n255\n", bw, bh);
        for (uint32_t pixel : frame) {
            const uint32_t out = StartLogoBlendOverOpaque(pixel, fill);
            const unsigned char rgb[3] = {static_cast<unsigned char>(out >> 16), static_cast<unsigned char>(out >> 8), static_cast<unsigned char>(out)};
            std::fwrite(rgb, 1, 3, file);
        }
        std::fclose(file);
    }
    std::printf("Wrote %d offline spin frames to %s\n", index, directory.c_str());
}

int main(int argc, char** argv) {
    testEasing();
    testSpinEntryAndCompletion();
    testExitAndRapidReentry();
    testReducedMotionAndCancel();
    testTimerWrap();
    testPressAndVisualState();
    testLayerMask();
    testComposeFrames();
    testVisualEaseAndBlend();
    testVisualTween();
    testButtonTransitions();
    testStartMenuTransition();
    testApplyMenuTransition();
    testTooltipTimer();
    if (argc > 1) writeRenders(argv[1]);
    if (g_failures != 0) {
        std::printf("taskbar_visual_core_test: %d of %d assertions FAILED\n", g_failures, g_assertions);
        return 1;
    }
    std::printf("taskbar_visual_core_test: PASS (%d assertions)\n", g_assertions);
    return 0;
}
