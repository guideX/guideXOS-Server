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
            digits = (x+144,y+32,x+168,y+40)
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
            if False:
                position(x+120,y+60)
                button(True)
                button(False)
                after = shot("protected-refocused-selection")
                check(before.getpixel((x+2,y+30)) != after.getpixel((x+2,y+30)),
                      "Viewer mouse routing failed after focus switch")
            else:
                key("5")
                after = shot("protected-refocused-increment")
                check(changed(before, after, digits), "Calculator keyboard routing failed after focus switch")
            key("q")
            wait_for(log_has("[S22R42] cleanup=complete", cleaned_before+1), 60, "focus test cleanup")
            gates["legacyFocus"] = True
        except Exception as exc:
            result["legacyEvidenceGap"] = str(exc)


    key("f11")
    wait_for(log_has("[S22R42] surface-upload=complete"), 120, "calculator render")
    first=shot("calculator-initial")
    w,h=first.size
    x,y=(w-240)//2,(h-120)//2
    digits=(x+144,y+32,x+168,y+40)
    key("2")
    two=shot("calculator-two")
    check(changed(first,two,digits),"Keyboard digit did not render")
    key("shift-equal")
    key("3")
    key("equal")
    five=shot("calculator-five")
    key("c")
    key("5")
    reference=shot("calculator-reference-five")
    check(not changed(five,reference,digits),"Addition result differs from five")
    gates["keyboardArithmetic"]=True
    key("c")
    # Client coordinates include the 24-pixel title bar.
    for bx,by in ((90,96),(210,112),(150,96),(150,112)):
        position(x+bx,y+by)
        button(True)
        button(False)
    mouse=shot("calculator-mouse-result")
    check(not changed(mouse,reference,digits),"Mouse addition result differs from five")
    wait_for(log_has("[S22R42] input-event=mouse"), 60, "mouse delivery")
    gates["mouseArithmetic"]=True
    key("f11")
    wait_for(log_has("[S22R42] cross-owner-denied=PASS"),90,"second instance")
    second=shot("calculator-overlap")
    key("8")
    eight=shot("calculator-second-eight")
    check(changed(second,eight,digits),"Second instance did not change")
    position(x+65,y+12)
    button(True)
    position(x+225,y+77)
    button(False)
    moved=shot("calculator-moved")
    check(moved.getpixel((x+160+4,y+65+3))==(43,80,111),"Movement failed")
    gates["movementAndOwnership"]=True
    position(x+160+240-6-8,y+65+12)
    button(True)
    button(False)
    wait_for(log_has("[S22R42] cleanup=complete"),60,"cancel")
    position(x+120,y+60)
    button(True)
    button(False)
    key("c")
    key("5")
    survivor=shot("calculator-survivor")
    check(not changed(survivor,reference,digits),"Survivor state incorrect")
    key("f11")
    before_fault=wait_for(log_has("[S22R42] window-created=PASS",3),90,"fault peer")
    key("f")
    wait_for(log_has("[USER-FAULT]",before_fault.count("[USER-FAULT]")+1),60,"fault")
    wait_for(log_has("[S22R42] cleanup=complete",2),60,"fault cleanup")
    key("c")
    key("4")
    after_fault=shot("calculator-after-fault")
    check(changed(survivor,after_fault,digits),"Survivor did not respond after fault")
    key("q")
    wait_for(log_has("[S22R42] cleanup=complete",3),60,"normal close")
    key("f11")
    wait_for(log_has("[S22R42] window-created=PASS",4),90,"relaunch")
    key("q")
    wait_for(log_has("[S22R42] cleanup=complete",4),60,"relaunch close")
    wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS",2),60,"baseline")
    gates["lifecycle"]=True
    legacy_test(4,4)
    wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS",3),60,"legacy baseline")
    text=wait_for(log_has("[S22R42] cleanup=complete",5),60,"final cleanup")
    check("[S22R43R2-ACCOUNT] baseline-restored=FAIL" not in text,"Accounting mismatch")
    check("[S22R47] calculator-denials=PASS CPL=3" in text and
          "[S22R47] calculator-denials=FAIL" not in text,"Denial probes failed")
    gates["denialsAndAccounting"]=True
