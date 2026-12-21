"""Observable guest exercises for the pinned S22R43 counter."""
from pathlib import Path
import time
from PIL import Image, ImageChops


def exercise(qmp, wait_for, screenshot, output: Path, result, application="tally"):
    gates = result["gates"]

    def pause():
        time.sleep(2)

    def key(k):
        qmp.hmp("sendkey " + k)
        time.sleep(0.5)

    def move(dx, dy):
        # Small packets avoid the guest's corrupted-motion rejection.
        while dx or dy:
            x = max(-40, min(40, dx))
            y = max(-40, min(40, dy))
            if x and y:
                move(x, 0)
                move(0, y)
            else:
                qmp.hmp(f"mouse_move {x} {y}")
                time.sleep(0.18)
            dx -= x
            dy -= y

    def pointer():
        path = output / "pointer.ppm"
        qmp.hmp(f'screendump "{path.as_posix()}"')
        with Image.open(path) as im:
            p = im.convert("RGB").load()
            for y in range(im.height - 10):
                for x in range(im.width - 10):
                    if p[x,y] != (0,0,0) or p[x,y+1] != (0,0,0) or p[x+1,y+1] != (0,0,0):
                        continue
                    if all(p[x+j,y+i] == ((255,255,255) if 0<j<i else (0,0,0))
                           for i in range(2,10) for j in range(i+1)):
                        return x,y
        raise RuntimeError("Guest cursor was not visible")

    def position(x, y):
        # Read the actual guest cursor after each move. Large PS/2 deltas
        # can be clipped or discarded by the guest.
        for _ in range(5):
            cx,cy = pointer()
            if abs(x-cx) <= 1 and abs(y-cy) <= 1:
                return
            move(x-cx, y-cy)
            pause()
        raise RuntimeError(f"Cursor could not reach {x},{y}")

    def button(down):
        qmp.hmp("mouse_button " + ("1" if down else "0"))
        time.sleep(0.5)

    def shot(name):
        pause()
        screenshot(name)
        with Image.open(output / (name + ".ppm")) as im:
            return im.convert("RGB")

    def changed(a, b, box):
        return ImageChops.difference(a.crop(box), b.crop(box)).getbbox() is not None

    def check(ok, message):
        if not ok:
            raise RuntimeError(message)

    def log_has(marker, count=1):
        return lambda t: t.count(marker) >= count

    def legacy_test(created_before, cleaned_before):
        # Exercise a kernel desktop application through its desktop icon.
        try:
            position(140, 55)
            button(True)
            button(False)
            button(True)
            button(False)
            legacy = shot("legacy-explorer")
            x,y = (legacy.width-240)//2, (legacy.height-120)//2
            digits = (x+140,y+61,x+192,y+78)
            def title_runs(image):
                pix = image.load()
                runs = []
                for yy in range(25, image.height-40):
                    start = None
                    for xx in range(image.width):
                        if pix[xx,yy] == (43,80,111):
                            if start is None:
                                start = xx
                        elif start is not None:
                            if xx-start >= 100:
                                runs.append((start, yy, xx))
                            start = None
                return runs
            runs = title_runs(legacy)
            check(runs, "Legacy window titlebar was not found")
            left, top, right = min(runs, key=lambda r: r[1])
            key("f11")
            wait_for(log_has("[S22R42] window-created=PASS", created_before+1), 90, "focus test launch")
            shot("protected-over-legacy")
            position(left+30, top+5)
            button(True)
            button(False)
            shot("legacy-focused")
            position(300, 175)
            button(True)
            button(False)
            selected = shot("legacy-mouse-selection")
            key("down")
            advanced = shot("legacy-key-down")
            def selected_rows(image):
                return [yy for yy in range(120,400)
                        if image.getpixel((600,yy)) == (200,220,245)]
            check(selected_rows(selected) and selected_rows(advanced) and
                  selected_rows(selected) != selected_rows(advanced),
                  "Legacy keyboard selection did not advance")
            # The legacy window can cover the protected window completely.
            # Select its taskbar entry to bring the protected window forward.
            position(160, 780)
            button(True)
            button(False)
            before = shot("protected-refocused")
            check(before.getpixel((x+4,y+3)) == (43,80,111),
                  "Protected taskbar selection did not restore focus")
            if application in ("viewer", "viewer-legacy"):
                position(x+120,y+60)
                button(True)
                button(False)
                after = shot("protected-refocused-selection")
                check(before.getpixel((x+2,y+30)) != after.getpixel((x+2,y+30)),
                      "Viewer mouse routing failed after focus switch")
            else:
                key("shift-equal")
                after = shot("protected-refocused-increment")
                check(changed(before, after, digits), "Protected keyboard routing failed after focus switch")
            key("q")
            wait_for(log_has("[S22R42] cleanup=complete", cleaned_before+1), 60, "focus test cleanup")
            gates["legacyFocus"] = True
        except Exception as exc:
            result["legacyEvidenceGap"] = str(exc)

    if application in ("legacy", "viewer-legacy"):
        legacy_test(0, 0)
        return

    if application == "viewer":
        key("f11")
        wait_for(log_has("[S22R42] surface-upload=complete"), 120, "viewer render")
        first = shot("viewer-first")
        w,h = first.size
        x,y = (w-240)//2, (h-120)//2
        position(x+120,y+60)
        button(True)
        button(False)
        wait_for(log_has("[S22R42] input-event=mouse"), 60, "viewer selection")
        selected = shot("viewer-selected")
        box = (x+10,y+30,x+230,y+110)
        check(first.getpixel((x+2,y+30)) != selected.getpixel((x+2,y+30)),
              "Viewer selection did not redraw")
        key("f11")
        wait_for(log_has("[S22R42] cross-owner-denied=PASS"), 90, "viewer second")
        shot("viewer-overlap")
        position(x+65,y+12)
        button(True)
        position(x+225,y+77)
        button(False)
        moved = shot("viewer-moved")
        check(moved.getpixel((x+160+4,y+65+3)) == (43,80,111),
              "Viewer titlebar did not move")
        gates["movementAndCrossOwner"] = True
        position(x+160+240-6-8,y+65+12)
        button(True)
        button(False)
        wait_for(log_has("[S22R42] cleanup=complete"), 60, "viewer cancellation")
        position(x+120,y+60)
        button(True)
        button(False)
        survivor = shot("viewer-survivor")
        check(survivor.getpixel((x+2,y+30)) != selected.getpixel((x+2,y+30)),
              "Viewer survivor did not retain and change its selection")
        key("f11")
        wait_for(log_has("[S22R42] window-created=PASS", 3), 90, "viewer fault peer")
        shot("viewer-before-fault")
        key("f")
        wait_for(log_has("[USER-FAULT]"), 60, "viewer fault")
        wait_for(log_has("[S22R42] cleanup=complete", 2), 60, "viewer fault cleanup")
        position(x+120,y+60)
        button(True)
        button(False)
        after_fault = shot("viewer-after-fault")
        check(after_fault.getpixel((x+2,y+30)) != survivor.getpixel((x+2,y+30)),
              "Viewer survivor did not respond after peer fault")
        key("q")
        wait_for(log_has("[S22R42] cleanup=complete", 3), 60, "viewer survivor close")
        key("f11")
        wait_for(log_has("[S22R42] window-created=PASS", 4), 90, "viewer relaunch")
        key("q")
        wait_for(log_has("[S22R42] cleanup=complete", 4), 60, "viewer close")
        wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS", 2), 60, "viewer baseline")
        gates["viewerLifecycle"] = True
        for cycle in range(3):
            key("f11")
            wait_for(log_has("[S22R42] window-created=PASS", 5+cycle), 90, "viewer cycle launch")
            key("q")
            wait_for(log_has("[S22R42] cleanup=complete", 5+cycle), 60, "viewer cycle cleanup")
            wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS", 3+cycle), 60, "viewer cycle baseline")
        gates["viewerBaselineCycles"] = True
        legacy_test(7, 7)
        wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS", 6), 60, "post legacy baseline")
        check("[S22R43R2-ACCOUNT] baseline-restored=FAIL" not in wait_for(
              log_has("[S22R42] cleanup=complete", 8), 60, "legacy cleanup"), "Accounting mismatch")
        return

    key("f11")
    wait_for(log_has("[S22R42] surface-upload=complete"), 120, "first render")
    first = shot("counter-000")
    w, h = first.size
    x, y = (w-240)//2, (h-120)//2
    digits = (x+140, y+61, x+192, y+78)
    key("shift-equal")
    wait_for(log_has("[S22R42] input-event=keyboard"), 40, "increment")
    inc = shot("counter-001")
    check(changed(first, inc, digits), "Increment did not change the digits")
    key("minus")
    dec = shot("counter-decrement")
    check(changed(inc, dec, digits), "Decrement did not change the digits")
    key("shift-equal")
    key("r")
    reset = shot("counter-reset")
    check(changed(inc, reset, digits), "Reset did not change the digits")
    gates["keyboardCounter"] = True

    position(x+200, y+100)
    shot("before-mouse-click")
    button(True)
    button(False)
    wait_for(log_has("[S22R42] input-event=mouse"), 30, "mouse increment")
    mouse = shot("counter-mouse-plus")
    check(changed(reset, mouse, digits), "Mouse click did not change the digits")
    gates["mouseCounter"] = True
    key("f11")
    wait_for(log_has("[S22R42] cross-owner-denied=PASS"), 90, "second instance")
    second = shot("second-overlap")
    key("shift-equal")
    second_inc = shot("second-increment")
    check(changed(second, second_inc, digits), "Second instance did not increment")
    gates["crossOwnerLookup"] = True

    key("s")
    wait_for(log_has("[S22R43R2-SECURITY] fixture=PASS"), 90, "CPL3 security fixture")
    wait_for(log_has("[S22R43R2-SECURITY] step=00000005"), 30, "stale handle denial")
    gates["guestSecurity"] = True
    # The peer remains live and responds after the denied operations.
    recreated = shot("security-recreated")
    key("shift-equal")
    resumed = shot("security-owner-resumed")
    check(changed(recreated, resumed, digits), "Recreated owner did not respond")
    gates["ownerContinues"] = True

    # Move the upper window to uncover the first window.
    position(x+65, y+12)
    button(True)
    position(x+65+160, y+12+65)
    button(False)
    moved = shot("second-moved")
    check(moved.getpixel((x+160+4, y+65+3)) == (43,80,111),
          "Protected titlebar did not move to the expected position")
    gates["movement"] = True
    position(x+45, y+12)
    button(True)
    button(False)
    exposed = shot("first-exposed")
    check(changed(moved, exposed, digits), "Focus or exposure did not change")
    key("shift-equal")
    first_inc = shot("first-increment-after-exposure")
    check(changed(exposed, first_inc, digits), "Exposed first instance did not respond")
    gates["exposureFocus"] = True

    # Cancel the moved instance through the compositor's titlebar close.
    position(x+160+240-6-8, y+65+12)
    button(True)
    button(False)
    wait_for(log_has("[S22R42] cleanup=complete", 1), 60, "titlebar cancellation")
    cancelled = shot("after-cancellation")
    key("shift-equal")
    survivor = shot("survivor-increment")
    check(changed(cancelled, survivor, digits), "Surviving instance did not respond")
    gates["titlebarCancellation"] = True
    gates["independentInstances"] = True

    key("f")
    wait_for(log_has("[USER-FAULT]"), 60, "user fault")
    wait_for(log_has("[S22R42] cleanup=complete", 2), 60, "fault cleanup")
    shot("after-fault")
    gates["faultCleanup"] = True
    key("f11")
    wait_for(log_has("[S22R42] window-created=PASS", 3), 90, "relaunch")
    shot("relaunched")
    key("q")
    wait_for(log_has("[S22R42] window-close=PASS"), 60, "normal close")
    wait_for(log_has("[S22R42] cleanup=complete", 3), 60, "normal cleanup")
    shot("after-close")
    gates["closeRelaunch"] = True

    for cycle in range(5):
        key("f11")
        wait_for(log_has("[S22R42] window-created=PASS", 5+cycle), 90, "repeat launch")
        key("q")
        wait_for(log_has("[S22R42] cleanup=complete", 4+cycle), 60, "repeat cleanup")
        wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS", 3+cycle), 30, "baseline")
    gates["boundedCycles"] = True
    legacy_test(9, 8)
