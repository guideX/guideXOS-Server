"""Observable guest exercises for the pinned S22R43 counter."""
from pathlib import Path
import time
from PIL import Image, ImageChops


def exercise(qmp, wait_for, screenshot, output: Path, result, application="paint"):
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
        # Keep the software cursor outside the window for pixel comparisons.
        position(400, 300)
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

    key("f10")
    wait_for(log_has("[S22R49] desktop-launch=PASS"),120,"Paint desktop launch")
    wait_for(log_has("[S22R42] surface-upload=complete"),120,"Paint initial render")
    first=shot("paint-initial")
    w,h=first.size
    x,y=(w-240)//2,(h-120)//2
    bg=(32,51,72)
    fg=(232,244,255)
    def at(im,dx,dy):
        return im.getpixel((x+dx,y+24+dy))
    check(at(first,20,30)==bg,"Initial canvas background mismatch")
    gates["desktopLaunch"]=True
    canvas = (x, y+40, x+240, y+120)
    # Begin inside the left edge and drag outside the window. The desktop
    # outside the window must retain its original pixels.
    position(x+4,y+60)
    button(True)
    position(x-15,y+60)
    button(False)
    clipped=shot("paint-clipped")
    check(at(clipped,4,36)==fg,"Canvas edge stroke missing")
    check(not changed(first,clipped,(x-20,y+40,x-2,y+80)),"Drawing escaped the window")
    key("c")
    reset=shot("paint-edge-clear")
    check(not changed(first,reset,canvas),"Edge clear differs from initial canvas")
    gates["canvasClipping"]=True
    position(x+20,y+24+30)
    button(True)
    position(x+50,y+24+50)
    button(False)
    drawn=shot("paint-mouse-stroke")
    check(at(drawn,20,30)==fg and at(drawn,50,50)==fg,"Mouse stroke missing")
    # The injected movement follows an L-shaped path. Verify a connected
    # stroke through both legs and an untouched region away from it.
    check(all(at(drawn,i,30)==fg for i in range(20,51)) and
          all(at(drawn,50,i)==fg for i in range(30,51)),"Stroke has gaps")
    check(not changed(first,drawn,(x+70,y+50,x+110,y+90)),"Unrelated canvas region changed")
    gates["mouseDrawing"]=True
    key("e")
    position(x+20,y+24+30)
    button(True)
    button(False)
    erased=shot("paint-erase")
    check(at(erased,20,30)==bg and at(erased,50,50)==fg,"Eraser failed")
    check(not changed(drawn,erased,(x+23,y+51,x+240,y+120)),"Eraser changed distant pixels")
    key("c")
    cleared=shot("paint-keyboard-clear")
    check(not changed(first, cleared, canvas), "Keyboard clear differs from initial canvas")
    key("p")
    position(x+100,y+24+55)
    button(True)
    button(False)
    marked=shot("paint-first-mark")
    check(at(marked,100,55)==fg,"Pen selection failed")
    gates["keyboardAndTools"]=True
    key("f10")
    wait_for(log_has("[S22R42] cross-owner-denied=PASS"),90,"second instance")
    wait_for(log_has("[S22R42] surface-upload=complete",2),120,"second render")
    position(x+80,y+24+40)
    button(True)
    button(False)
    second=shot("paint-second-mark")
    check(at(second,80,40)==fg and at(second,100,55)==bg,"Second canvas not independent")
    position(x+65,y+12)
    button(True)
    position(x+225,y+77)
    button(False)
    moved=shot("paint-moved")
    check(moved.getpixel((x+160+4,y+65+3))==(43,80,111),"Window movement failed")
    check(at(moved,100,55)==fg,"Exposed first canvas lost its mark")
    gates["independentInstancesAndMovement"]=True
    # Focus the exposed first window and erase its mark. The moved second
    # window must retain its own mark. Then restore the first mark.
    position(x+100,y+24+55)
    button(True); button(False)
    key("e")
    button(True); button(False)
    focused=shot("paint-focus-first")
    check(at(focused,100,55)==bg and
          focused.getpixel((x+160+80,y+65+24+40))==fg,"Focus routed to wrong window")
    key("p")
    position(x+100,y+24+55)
    button(True); button(False)
    restored=shot("paint-focus-restored")
    check(at(restored,100,55)==fg,"Focused window did not accept pen input")
    gates["focusRouting"]=True
    position(x+160+240-6-8,y+65+12)
    button(True)
    button(False)
    wait_for(log_has("[S22R42] cleanup=complete"),60,"titlebar cancellation")
    position(x+100,y+24+55)
    button(True)
    button(False)
    key("e")
    key("c")
    survivor=shot("paint-survivor")
    check(at(survivor,100,55)==bg,"Survivor did not accept keyboard after cancellation")
    key("p")
    key("f10")
    before_fault=wait_for(log_has("[S22R42] window-created=PASS",3),90,"fault peer")
    wait_for(log_has("[S22R42] surface-upload=complete",3),120,"fault peer render")
    key("f")
    wait_for(log_has("[USER-FAULT]",before_fault.count("[USER-FAULT]")+1),60,"guard fault")
    wait_for(log_has("[S22R42] cleanup=complete",2),60,"fault cleanup")
    key("c")
    position(x+120,y+24+45)
    button(True)
    button(False)
    after_fault=shot("paint-after-fault")
    check(at(after_fault,120,45)==fg,"Survivor did not accept input after fault")
    key("q")
    wait_for(log_has("[S22R42] cleanup=complete",3),60,"normal close")
    key("f10")
    wait_for(log_has("[S22R42] window-created=PASS",4),90,"relaunch")
    wait_for(log_has("[S22R42] surface-upload=complete",4),120,"relaunch render")
    relaunched=shot("paint-relaunch")
    check(at(relaunched,120,45)==bg,"Relaunch retained old canvas")
    key("q")
    wait_for(log_has("[S22R42] cleanup=complete",4),60,"relaunch close")
    wait_for(log_has("[S22R43R2-ACCOUNT] baseline-restored=PASS",2),60,"baseline")
    gates["faultCancelCloseRelaunch"]=True
    # Exercise the existing Explorer desktop route and its keyboard selection.
    position(140,55)
    button(True); button(False); button(True); button(False)
    legacy=shot("legacy-explorer")
    def title_runs(image):
        pix=image.load()
        runs=[]
        for yy in range(25,image.height-40):
            start=None
            for xx in range(image.width):
                if pix[xx,yy]==(43,80,111):
                    if start is None: start=xx
                elif start is not None:
                    if xx-start>=100: runs.append((start,yy,xx))
                    start=None
        return runs
    runs=title_runs(legacy)
    check(runs,"Legacy Explorer did not open")
    position(300,175)
    button(True); button(False)
    selected=shot("legacy-mouse-selection")
    key("down")
    advanced=shot("legacy-keyboard-selection")
    def selected_rows(image):
        return [yy for yy in range(120,400) if image.getpixel((600,yy))==(200,220,245)]
    check(selected_rows(selected) and selected_rows(advanced) and
          selected_rows(selected)!=selected_rows(advanced),"Legacy Explorer input failed")
    gates["legacyExplorer"]=True
    text=wait_for(log_has("[S22R42] cleanup=complete",4),60,"final cleanup")
    check("[S22R43R2-ACCOUNT] baseline-restored=FAIL" not in text,"Accounting mismatch")
    check("[S22R49] paint-denials=PASS CPL=3" in text and
          "[S22R49] paint-denials=FAIL" not in text,"Denial probes failed")
    import re
    ticks=[int(v,16) for v in re.findall(r"\[KERNEL-HEARTBEAT\] ticks=([0-9A-F]+) source=PIT_IRQ0",text)]
    check(len(ticks)>=2 and ticks[-1]>ticks[0],"PIT heartbeat did not advance")
    gates["denialsAccountingAndPIT"]=True

