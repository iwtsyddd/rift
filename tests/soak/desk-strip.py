"""Private headless parent -> real Rift -> two native Wayland probes.
Usage: python3 tests/soak/desk-strip.py /absolute/qa-parent /absolute/rift
Screenshots and client event logs stay in the reported temporary directory.
"""
import io
import os
from pathlib import Path
import struct
import subprocess as sp
import sys
import tempfile
import time
from PIL import Image, ImageChops

assert __debug__
parent, rift = (Path(a).resolve() for a in sys.argv[1:3])
tiny=sys.argv[3:]==["--tiny"]
assert tiny or not sys.argv[3:]
here = Path(__file__).resolve().parent
q = Path(tempfile.mkdtemp(prefix='eidos-desk-strip-'))
print(q, flush=True)
run = q/'run'
run.mkdir(mode=0o700)
cfg = q/'cfg'/'rift'
cfg.mkdir(parents=True)
env = dict(PATH='/usr/bin', LANG='C.UTF-8', HOME=str(q), XDG_RUNTIME_DIR=str(run),
           XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(q/'cache'),
           XDG_DATA_HOME=str(q/'data'), XDG_DATA_DIRS=str(q/'empty'), RIFT_RENDERER='pixman',
           DBUS_SESSION_BUS_ADDRESS='unix:path='+str(run/'absent-session'),
           DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(run/'absent-system'))
if 'LD_LIBRARY_PATH' in os.environ: env['LD_LIBRARY_PATH']=os.environ['LD_LIBRARY_PATH']
(cfg/'style.lua').write_text("return {open_duration_ms=0,layout_duration_ms=0,panel={desk_accent='#90abc9'}}")
(cfg/'widgets.lua').write_text("return {{text='12:30'}}")
ps = []
def start(name, cmd, e):
    with (q/(name+'.log')).open('wb') as log:
        proc=sp.Popen(cmd,env=e,stdin=sp.PIPE,stdout=log,stderr=log)
    ps.append(proc)
    return proc
def write(p, data):
    p.stdin.write(data)
    p.stdin.flush()
def wait(f, why):
    end=time.monotonic()+6
    while time.monotonic()<end:
        assert all(p.poll() is None for p in ps), why+' / process exited'
        v=f()
        if v: return v
        time.sleep(.04)
    raise RuntimeError(why)
def log(n): return (q/(n+'.log')).read_text(errors='replace')
def snap():
    b=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=desktop,timeout=3)
    return Image.open(io.BytesIO(b)).convert('RGB')
def accent_box():
    img=snap().crop((0,0,500,28))
    # Bound exact solid fill anywhere in the band, independent of digit shape.
    delta=ImageChops.difference(img,Image.new('RGB',img.size,(144,171,201)))
    r,g,b=delta.split()
    return ImageChops.invert(ImageChops.lighter(r,ImageChops.lighter(g,b)).point(lambda c:255 if c else 0)).getbbox()
def click(x,y,action=0): write(host,struct.pack('<BHH',0,x|(action<<14),y))
def chord(k): write(host,bytes([125|128,k|128,k,125]))
def ws(n): click(center+(n-1)*step,14)
def current(n):
    def match():
        b=accent_box()
        return b and (b[0]+b[2])//2==center+(n-1)*step
    wait(match,'active desk '+str(n))
def screen(rgb): wait(lambda:snap().getpixel((640,360))==rgb,'client '+str(rgb))

try:
    protocols=Path(sp.check_output(['pkg-config','--variable=pkgdatadir','wayland-protocols'],text=True).strip())
    gen=[]
    for stem,xml,header in [('xdg','stable/xdg-shell/xdg-shell.xml','xdg-shell-client-protocol.h'),
                            ('rel','unstable/relative-pointer/relative-pointer-unstable-v1.xml','relative-pointer-client.h')]:
        code=q/(stem+'.c');gen.append(code)
        for mode,dest in [('client-header',q/header),('private-code',code)]:
            sp.run(['wayland-scanner',mode,protocols/xml,dest],check=True)
    sp.run(['cc','-std=c11',here.parent/'pointer'/'probe.c',*gen,'-I',q,'-lwayland-client','-o',q/'probe'],check=True)
    host=start('parent',[parent]+(['42x160'] if tiny else []),env)
    wait(lambda:(run/'qa-outer').is_socket(),'parent socket')
    desktop=dict(env,WAYLAND_DISPLAY=str(run/'qa-outer'))
    wm=start('rift',[rift],desktop)
    sock=run/('rift-'+str(wm.pid))
    wait(lambda:sock.is_socket() and 'MAPPED' in log('parent'),'nested display')
    child=dict(env,WAYLAND_DISPLAY=str(sock))
    b=wait(accent_box,'strip')
    center=(b[0]+b[2])//2
    if tiny:
        click(30,90,3); time.sleep(.04)
        def band():return snap().crop((0,0,42,28)).tobytes()
        refs=[]
        for i in range(9):
            chord(2+i); time.sleep(.05); refs.append(band())
        assert len(set(refs))==9
        # The ninth advances to the first, then each button reaches its neighbour.
        for ref in refs:
            click(center,14);click(30,90,3)
            wait(lambda:band()==ref,'single-cell destination')
        print('PASS: actual 42px-wide nested output, all nine pointer and keyboard states')
        sys.exit(0)
    chord(3);b=wait(lambda:(b if (b:=accent_box()) and b[0]>center else None),'second desk')
    step=(b[0]+b[2])//2-center
    ws(1);current(1)
    a=start('blue',[q/'probe','Blueprint','ff243842'],child)
    screen((36,56,66));ws(2);current(2)
    b=start('plum',[q/'probe','Notebook','ff493449'],child)
    screen((73,52,73));ws(1);current(1);screen((36,56,66))
    write(host,bytes([45|128,45]));wait(lambda:'KEY 45 0' in log('blue'),'restored focus')
    assert 'KEY 45 ' not in log('plum')
    assert 'BTN ' not in log('blue') and 'BTN ' not in log('plum'), 'unbalanced panel input'
    ws(3);current(3);click(700,14)
    allshot=snap();allshot.save(q/'workspace-switcher.png')
    allshot.crop((0,0,390,28)).save(q/'workspace-strip.png')
    cell=(center+step-step//2,0,center+step+step//2,28)
    full=allshot.crop(cell)
    def differs(): return ImageChops.difference(full,snap().crop(cell)).getbbox()
    write(b,b'pause\nunmap\n');wait(differs,'hidden unmap must repaint occupancy')
    write(b,b'remap\nresume\n');wait(lambda:not differs(),'hidden remap must repaint occupancy')
    current(3)
    # First click dismisses quick settings without activating the cell below.
    click(1254,14);time.sleep(.25);ws(1);current(3);ws(1);current(1)
    chord(57);time.sleep(.15);ws(3);current(1);write(host,bytes([129,1]))
    screen((36,56,66))
    # Held client buttons and popup grabs retain the click. Only a separate
    # click after the popup has dismissed may switch the workspace.
    off=len(log('blue'));click(640,360,1)
    wait(lambda:'BTN 272 1' in log('blue')[off:],'held client button')
    click(center+step,14,2);current(1)
    off=len(log('blue'));click(640,360,1);wait(lambda:'BTN 272 1' in log('blue')[off:],'popup serial')
    write(a,b'grab\n');wait(lambda:'COMMIT menu' in log('blue')[off:],'client popup grab')
    click(640,360,2);ws(2)
    wait(lambda:'POPUP_DONE' in log('blue')[off:],'outside click to grabbed popup')
    current(1);write(a,b'dismiss\n');wait(lambda:'DISMISSED' in log('blue')[off:],'popup destroyed')
    ws(2);current(2);ws(1);current(1)
    write(a,b'full\n');wait(lambda:not accent_box(),'fullscreen must suppress strip')
    off=len(log('blue'));ws(3);wait(lambda:'BTN 272 0' in log('blue')[off:],'fullscreen client should get click')
    write(a,b'normal\n');current(1);ws(9);current(9)
    chord(2);current(1);screen((36,56,66))
    # Clicking the currently active desk leaves its keyboard recipient intact.
    ws(1);off=len(log('blue'));write(host,bytes([46|128,46]))
    wait(lambda:'KEY 46 0' in log('blue')[off:],'repeat selection')
    print('PASS: desk clicks, first/ninth, focus, hidden unmap/remap, quick, launcher, fullscreen and no button leaks')
finally:
    for p in reversed(ps):
        if p.poll() is None:
            p.terminate()
            try:p.wait(2)
            except sp.TimeoutExpired:p.kill();p.wait(2)
