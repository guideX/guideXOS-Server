// TASKBAR-VISUAL1: deterministic tests for taskbar_visual_core.h.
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
    if (argc > 1) writeRenders(argv[1]);
    if (g_failures != 0) {
        std::printf("taskbar_visual_core_test: %d of %d assertions FAILED\n", g_failures, g_assertions);
        return 1;
    }
    std::printf("taskbar_visual_core_test: PASS (%d assertions)\n", g_assertions);
    return 0;
}
