import time,re
from pathlib import Path
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
FONT=(ROOT/'tests/fixtures/s22r51/font.h').read_text()
GLYPHS=[[int(x,16) for x in re.findall(r'0x[0-9a-fA-F]+',line)] for line in FONT.splitlines() if line.startswith('{')]
def exercise(qmp,wait_for,screenshot,output,result,application):
    phase=result['phase']
    gates=result['gates']
    result['phase']=phase
    def key(k,delay=1.0):
        reply=qmp.hmp('sendkey '+k)
        if reply: raise RuntimeError('sendkey '+k+': '+reply)
        time.sleep(delay)
    def marker(s,count=1):
        return wait_for(lambda t:t.count(s)>=count,180,s)
    def count(s):
        p=output/'serial.log'
        return p.read_text(errors='replace').count(s) if p.exists() else 0
    def shot(name):
        position(400,300)
        time.sleep(2);screenshot(name)
        with Image.open(output/(name+'.ppm')) as im: return im.convert('RGB')
    def verify(im,lines):
        for row,text in enumerate(lines):
            for col,ch in enumerate(text):
                for x in range(5):
                    for y in range(7):
                        actual=im.getpixel((524+6*col+x,370+12*row+y))==(35,55,77)
                        expected=bool(GLYPHS[ord(ch)-32][x]&(1<<y))
                        if actual!=expected: raise RuntimeError('Glyph mismatch at '+str((row,col,x,y)))
    def pointer():
        p=output/'pointer.ppm'
        qmp.hmp(f'screendump "{p.as_posix()}"')
        with Image.open(p) as im:
            pix=im.convert('RGB').load()
            for y in range(im.height-10):
                for x in range(im.width-10):
                    if pix[x,y]!=(0,0,0) or pix[x,y+1]!=(0,0,0) or pix[x+1,y+1]!=(0,0,0): continue
                    if all(pix[x+j,y+i]==((255,255,255) if 0<j<i else (0,0,0)) for i in range(2,10) for j in range(i+1)):
                        return x,y
        raise RuntimeError('Guest pointer missing')
    def move(dx,dy):
        while dx or dy:
            x=max(-40,min(40,dx));y=max(-40,min(40,dy))
            if x and y: move(x,0);move(0,y)
            else:
                reply=qmp.hmp(f'mouse_move {x} {y}')
                if reply: raise RuntimeError(reply)
                time.sleep(.18)
            dx-=x;dy-=y
    def position(x,y):
        for _ in range(5):
            cx,cy=pointer()
            if abs(x-cx)<=1 and abs(y-cy)<=1:return
            move(x-cx,y-cy);time.sleep(1)
        raise RuntimeError('Pointer positioning failed')
    def button(d):
        reply=qmp.hmp('mouse_button '+('1' if d else '0'))
        if reply:raise RuntimeError(reply)
        time.sleep(1)
    upload='[S22R42] surface-upload=complete'
    close='[S22R42] cleanup=complete'
    baseline='[S22R43R2-ACCOUNT] baseline-restored=PASS'
    def launch():
        before=count(upload)
        key('f9')
        marker('[S22R51R3] desktop-launch=PASS')
        marker(upload,before+1)
    def redraw(action):
        before=count(upload);action();marker(upload,before+1)
    def close_button(n):
        position(744,340);button(True);button(False);marker(close,n)
    launch()
    marker('[S22R51R3] window-denials=PASS CPL=3')
    gates['desktopLaunch']=True
    shot('initial')
    if phase=='A':
        # Scroll past the visible eight rows, then reset to a deterministic document.
        for _ in range(9): key('ret',.8)
        scrolled=shot('scrolled')
        if scrolled.getpixel((524,452))!=(35,55,77):raise RuntimeError('Scroll caret missing')
        gates['scrollRedraw']=True
        redraw(lambda:key('ctrl-n',1.5))
        for k in ('a','l','p','h','a','ret','b','e','t','a'): key(k)
        time.sleep(2)
        verify(shot('typed'),['alpha','beta'])
        gates['multilineKeyboard']=True
        redraw(lambda:key('shift-left',1.5))
        selection=shot('keyboard-selection')
        blue=sum(1 for p in selection.crop((520,352,760,472)).getdata() if p==(156,201,245))
        if not blue:raise RuntimeError('Keyboard selection highlight missing')
        redraw(lambda:key('a',1.5))
        verify(shot('keyboard-replaced'),['alpha','beta'])
        gates['keyboardSelection']=True
        position(524,373);button(True);position(548,373);button(False)
        selected=shot('mouse-selection')
        blue=sum(1 for p in selected.crop((520,352,760,472)).getdata() if p==(156,201,245))
        if not blue:raise RuntimeError('Mouse selection highlight missing')
        gates['mouseSelection']=True
        redraw(lambda:key('ctrl-n',1.5))
        for k in ('a','l','p','h','a','ret','b','e','t','a'):key(k)
        redraw(lambda:key('ctrl-s',2))
        marker('[S22R51R3] document-denials=PASS CPL=3')
        marker('LFPASTE_RENAME_BEGIN')
        verify(shot('saved'),['alpha','beta'])
        gates['authorizedSave']=True
        redraw(lambda:key('ctrl-n',1.5))
        redraw(lambda:key('ctrl-o',2))
        redraw(lambda:key('end',1.5))
        redraw(lambda:key('down',1.5))
        redraw(lambda:key('end',1.5))
        verify(shot('reopened'),['alpha','beta'])
        gates['authorizedOpen']=True
        launch()
        key('z',1.5)
        verify(shot('second-instance'),['z'])
        gates['independentInstances']=True
        close_button(1)
        # Focus the surviving window, then verify its original contents.
        position(575,340);button(True);button(False)
        verify(shot('surviving-instance'),['alpha','beta'])
        gates['cancellationCleanup']=True
        launch()
        key('f8',2)
        marker('[S22R51R3] guard-fault=PASS CPL=3')
        marker(close,2)
        gates['faultCleanup']=True
        position(575,340);button(True);button(False)
        verify(shot('after-fault'),['alpha','beta'])
        close_button(3)
        marker(baseline)
        launch()
        close_button(4)
        marker(baseline,2)
        gates['closeRelaunchAndBaseline']=True
        # Exercise a legacy desktop route after the protected windows retire.
        position(140,55)
        for _ in range(2):
            qmp.hmp('mouse_button 1');time.sleep(.12)
            qmp.hmp('mouse_button 0');time.sleep(.12)
        legacy=shot('legacy-explorer')
        def title_runs(im):
            pix=im.load()
            for y in range(25,im.height-40):
                run=0
                for x in range(im.width):
                    run=run+1 if pix[x,y]==(43,80,111) else 0
                    if run>=100:return True
            return False
        if not title_runs(legacy):raise RuntimeError('Legacy Explorer did not open')
        gates['legacyExplorer']=True
        key('alt-f4',2)
    else:
        redraw(lambda:key('ctrl-o',2))
        redraw(lambda:key('end',1.5))
        redraw(lambda:key('down',1.5))
        redraw(lambda:key('end',1.5))
        verify(shot('reopened'),['alpha','beta'])
        gates['persistentReopen']=True
        for k in ('ret','g','a','m','m','a'):key(k)
        verify(shot('edited'),['alpha','beta','gamma'])
        redraw(lambda:key('ctrl-s',2))
        verify(shot('saved'),['alpha','beta','gamma'])
        gates['resave']=True
        close_button(1);marker(baseline)
        gates['baselineRestored']=True
    serial=marker('[S22R51R3] document-denials=PASS CPL=3') if phase=='A' else (output/'serial.log').read_text(errors='replace')
    gates['authorizationDenials']=('[S22R51R3] window-denials=PASS CPL=3' in serial)
    ticks=[int(v,16) for v in re.findall(r'\[KERNEL-HEARTBEAT\] ticks=([0-9A-F]+) source=PIT_IRQ0',serial)]
    gates['legacyDesktopAndPIT']=bool('[desktop]' in serial and len(ticks)>=2 and ticks[-1]>ticks[0])
    qmp.call('input-send-event',{'events':[
        {'type':'key','data':{'down':True,'key':{'type':'qcode','data':'grave_accent'}}},
        {'type':'key','data':{'down':False,'key':{'type':'qcode','data':'grave_accent'}}}]})
    time.sleep(2)
    for k in ('s','h','u','t','d','o','w','n','ret'):key(k,.6)
    marker('[SHUTDOWN] final reason=system-shutdown')
    end=time.monotonic()+30
    while time.monotonic()<end:
        qmp.call('query-status')
        if getattr(qmp,'guest_shutdown',False):
            gates['guestShutdown']=True
            return
        time.sleep(.5)
    raise RuntimeError('Guest shutdown event missing')
