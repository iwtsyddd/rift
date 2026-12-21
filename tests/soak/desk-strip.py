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
motion_popup=sys.argv[3:]==["--motion-popup"]
panel_art=sys.argv[3:]==["--panel-art"]
assert tiny or motion_popup or panel_art or not sys.argv[3:]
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
(cfg/'widgets.lua').write_text("return {{icon='wifi'}, {icon='bluetooth'}, {icon='clock', text='12:30'}}")
if panel_art:
    (cfg/'style.lua').write_text((here.parent.parent/'themes/floating-bar.lua').read_text())
    (cfg/'widgets.lua').write_text("return {{icon='cpu',text='6%',position='left'},"
        "{icon='music',text='Studio mix',position='left'},{icon='clock',text='14:20',position='center'},"
        "{icon='ethernet',position='right'},{icon='bluetooth',position='right'}}")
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
    # Bound the exact accent anywhere in the band, independent of digit shape.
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
    sp.run(['cc','-std=c11',here.parent/'pointer'/'probe.c',*gen,'-I',q,'-lwayland-client','-lxkbcommon','-o',q/'probe'],check=True)
    host=start('parent',[parent]+(['42x160'] if tiny else []),env)
    wait(lambda:(run/'qa-outer').is_socket(),'parent socket')
    desktop=dict(env,WAYLAND_DISPLAY=str(run/'qa-outer'))
    wm=start('rift',[rift],desktop)
    sock=run/('rift-'+str(wm.pid))
    wait(lambda:sock.is_socket() and 'MAPPED' in log('parent'),'nested display')
    child=dict(env,WAYLAND_DISPLAY=str(sock))
    if panel_art:
        a=start('blue',[q/'probe','Blueprint','ff243842'],child)
        screen((36,56,66))
        def styled():
            im=snap().crop((0,0,1280,48))
            colors={rgb:n for n,rgb in (im.getcolors(1280*48) or ())}
            return im if (im.getpixel((640,4))==(73,104,116) and
                colors.get((153,214,223),0)>20 and colors.get((37,52,61),0)>1500) else None
        first=wait(styled,'painted frame and active badge')
        assert first.getpixel((640,0))==(0,0,0)
        first.save(q/'bar.png')
        chord(3);screen((0,0,0))
        second=wait(styled,'workspace change repainted decoration')
        assert ImageChops.difference(second,first).getbbox()
        chord(2);screen((36,56,66))
        print('PASS: outer stroke, exposed wallpaper, active badge, desk switch and return')
        sys.exit(0)
    if motion_popup:
        # A real popup beyond a scaled root must still repaint and disappear
        # while the tile is held in the same transformed pose. A tile-only
        # damage policy leaves a patch of magenta outside its bounds.
        (cfg/'style.lua').write_text("""return {animations={open={duration_ms=2000,
            keyframes={{at=0,scale=.65},{at=.94,scale=.65},{at=1}}}}}""")
        chord(19); time.sleep(.12)
        cl=start('scaled',[q/'probe','scaled','ff243842'],child)
        screen((36,56,66))
        write(cl,b'seam\n')
        def magenta(im):
            r,g,b=im.split()
            return ImageChops.subtract(ImageChops.darker(r,b),g).point(lambda x:255 if x>220 else 0).getbbox()
        box=wait(lambda:magenta(snap()),'popup outside the scaled root')
        x,y,X,Y=box
        assert X-x in (30,31,32) and 19 <= Y-y <= 22, box
        write(cl,b'dismiss\n'); wait(lambda:'DISMISSED' in log('scaled'),'dismissed popup')
        wait(lambda:not magenta(snap()),'transformed popup left stale pixels')
        assert snap().getpixel((X-4,(y+Y)//2))==(0,0,0), 'old popup area not back to wallpaper'
        print('PASS: dismissing an out-of-tile xdg_popup repaints its old transformed footprint')
        sys.exit(0)
    b=wait(accent_box,'strip')
    center=(b[0]+b[2])//2
    if tiny:
        click(30,90,3); time.sleep(.04)
        def band():return snap().crop((0,0,42,28)).tobytes()
        refs=[band()]
        for i in range(1,9):
            chord(2+i)
            previous=refs[-1]
            refs.append(wait(lambda:(v if (v:=band())!=previous else None),'next keyboard desk'))
        assert len(set(refs))==9
        # The single visible label designates the current desk, never a hidden
        # destination. Test every keyboard label and click with the cursor parked.
        for i,ref in enumerate(refs):
            chord(2+i);wait(lambda:band()==ref,'restore keyboard desk')
            click(center,14);click(30,90,3)
            time.sleep(.08)
            assert band()==ref, 'single-cell click must keep its own desk'
        a=start('blue',[q/'probe','Blueprint','ff243842'],child)
        wait(lambda:snap().getpixel((21,90))==(36,56,66),'workspace 9 probe')
        chord(2);wait(lambda:band()==refs[0],'keyboard opens hidden desk 1')
        wait(lambda:snap().getpixel((21,90))!=(36,56,66),'workspace 9 hidden')
        chord(10);wait(lambda:snap().getpixel((21,90))==(36,56,66),'keyboard returns to desk 9')
        click(center,14);click(30,90,3)
        write(host,bytes([45|128,45]))
        wait(lambda:'KEY 45 0' in log('blue'),'occupied single-cell click retains focus')
        assert 'BTN ' not in log('blue'), 'single-cell click leaked'
        snap().crop((0,0,42,28)).save(q/'workspace-strip-tiny.png')
        print('PASS: 42px private output, nine keyboard labels, exact single-cell clicks, occupied workspace stays reachable')
        sys.exit(0)

    a=start('blue',[q/'probe','Blueprint','ff243842'],child)
    screen((36,56,66))
    chord(5)  # Desk 4 was hidden until it became current.
    b=wait(lambda:(b if (b:=accent_box()) and b[0]>center else None),'second visible desk')
    step=(b[0]+b[2])//2-center
    b=start('plum',[q/'probe','Notebook','ff493449'],child)
    screen((73,52,73))
    chord(10)  # Row now represents real IDs 1, 4, 9; 9 is current and empty.
    current(3);screen((0,0,0));click(700,14,3)
    allshot=snap();allshot.save(q/'workspace-switcher.png')
    allshot.crop((0,0,allshot.width,28)).save(q/'workspace-strip.png')
    marker=accent_box()
    assert marker and marker[3]-marker[1]==2, 'active indicator must not be a filled cell'
    # Removing a background client collapses the strip; remapping it restores
    # the original order while desk 9 remains current and empty.
    write(b,b'pause\nunmap\n');current(2)
    write(b,b'remap\nresume\n');current(3)
    assert not ImageChops.difference(allshot.crop((0,0,260,28)),snap().crop((0,0,260,28))).getbbox()
    ws(1);current(1);screen((36,56,66))
    ws(3);current(1);screen((36,56,66))  # Former desk 9 slot is now inert.
    click(center+step//2,14);current(1);screen((36,56,66))
    write(host,bytes([44|128,44]))
    wait(lambda:'KEY 44 0' in log('blue'),'inert slots and gaps retain focus')
    ws(2);current(2);screen((73,52,73))  # Visible slot 2 must switch to ID 4, not ID 2.
    ws(1);current(1);screen((36,56,66))
    write(host,bytes([45|128,45]));wait(lambda:'KEY 45 0' in log('blue'),'restored focus')
    assert 'KEY 45 ' not in log('plum')
    assert 'BTN ' not in log('blue') and 'BTN ' not in log('plum'), 'unbalanced panel input'
    # First click dismisses quick settings without activating the cell below.
    chord(10);current(3)
    click(1254,14);time.sleep(.25);ws(1);current(3);ws(1);current(1)
    chord(57);time.sleep(.15);ws(2);current(1);write(host,bytes([129,1]))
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
    ws(2);current(2);screen((73,52,73));ws(1);current(1)
    write(a,b'full\n');wait(lambda:not accent_box(),'fullscreen must suppress strip')
    off=len(log('blue'));ws(2);wait(lambda:'BTN 272 0' in log('blue')[off:],'fullscreen client should get click')
    write(a,b'normal\n');current(1)
    # Clicking the currently active desk leaves its keyboard recipient intact.
    ws(1);off=len(log('blue'));write(host,bytes([46|128,46]))
    wait(lambda:'KEY 46 0' in log('blue')[off:],'repeat selection')
    print('PASS: sparse 1/4/9, empty current, hidden gaps, unmap/remap, focus, quick, launcher, grabs, fullscreen and no button leaks')
finally:
    for p in reversed(ps):
        if p.poll() is None:
            p.terminate()
            try:p.wait(2)
            except sp.TimeoutExpired:p.kill();p.wait(2)
