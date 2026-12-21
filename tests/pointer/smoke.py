"""Opt-in nested integration smoke. All input targets the newly created private
Hyprland socket. No existing input destination or socket is accepted as an argument.
Keep the printed private /tmp directory for screenshot and event-log inspection.
"""
import os, subprocess as sp, time, tempfile, pathlib, re, json, sys, stat
from PIL import Image
seat_test = sys.argv[2:] == ['--seat']
widget_test = sys.argv[2:] == ['--widgets']
if len(sys.argv) != 2 and not (seat_test or widget_test):
    raise SystemExit('usage: smoke.py /path/to/rift/build-directory [--seat|--widgets]')
if not __debug__:
    raise RuntimeError('run without -O: assertions are acceptance checks')
D = pathlib.Path(sys.argv[1]).resolve()
QA = pathlib.Path(__file__).resolve().parent
tmp = pathlib.Path(tempfile.mkdtemp(prefix='rift-pointer-', dir='/tmp'))
print('RUN', tmp, flush=True)
files = []
procs = []

def outfile(name):
    f = (tmp / name).open('w')
    files.append(f)
    return f

def read(name):
    return (tmp / name).read_text(errors='replace') if (tmp / name).exists() else ''

def wait(fn):
    end = time.monotonic() + 7
    while time.monotonic() < end:
        v = fn()
        if v:
            return v
        time.sleep(0.04)
    raise RuntimeError('timeout ' + str(fn))

def proc(args, env, name, **kw):
    p = sp.Popen(list(map(str, args)), env=env, stdout=outfile(name + '.out'), stderr=outfile(name + '.err'), **kw)
    procs.append(p)
    return p

def feed(p, s):
    p.stdin.write(s.encode() + b'\n')
    p.stdin.flush()

def bbox(path, rgb):
    im = Image.open(path).convert('RGB')
    from PIL import ImageChops
    eq = ImageChops.difference(im, Image.new('RGB', im.size, rgb))
    r, g, b = eq.split()
    return ImageChops.invert(ImageChops.lighter(r, ImageChops.lighter(g, b)).point(lambda v: 255 if v > 3 else 0)).getbbox()
def tile_bbox(path, color):
    # Content is inset by the default two-pixel painted ring.
    b = bbox(path, color)
    return (b[0]-2, b[1]-2, b[2]+2, b[3]+2) if b else None

home = tmp / 'home'
home.mkdir()
hostsocket = pathlib.Path(os.environ['XDG_RUNTIME_DIR']) / os.environ['WAYLAND_DISPLAY']
assert hostsocket.is_socket() and tmp.stat().st_uid == os.getuid() and (stat.S_IMODE(tmp.stat().st_mode) == 448)
base = {k: v for k, v in os.environ.items() if not k.startswith(('XDG_', 'DBUS_', 'HYPR', 'WAYLAND_', 'DISPLAY'))}
base.update(XDG_RUNTIME_DIR=str(tmp), HOME=str(home), XDG_CONFIG_HOME=str(home / 'cfg'), XDG_CACHE_HOME=str(home / 'cache'), XDG_DATA_HOME=str(home / 'data'), XDG_STATE_HOME=str(home / 'state'), LIBSEAT_BACKEND='seatd', SEATD_SOCK=str(tmp / 'no-seat'), NO_AT_BRIDGE='1', GTK_USE_PORTAL='0', GDK_BACKEND='wayland')
try:
    host = proc(['dbus-run-session', '--', 'Hyprland', '--config', QA / 'hyprland.lua'], dict(base, WAYLAND_DISPLAY=str(hostsocket)), 'parent', start_new_session=True)
    parent = wait(lambda: next((p for p in tmp.glob('wayland-*') if p.is_socket()), None))
    sig = wait(lambda: next((p.parent.name for p in (tmp / 'hypr').glob('*/.socket.sock') if p.is_socket()), None))
    assert host.poll() == None and parent.parent == tmp and (not parent.samefile(hostsocket))
    pe = dict(base, WAYLAND_DISPLAY=str(parent), HYPRLAND_INSTANCE_SIGNATURE=sig)

    def ctl(*args):
        assert (tmp / 'hypr' / sig / '.socket.sock').is_socket() and pe['XDG_RUNTIME_DIR'] == str(tmp)
        return sp.check_output(['hyprctl', '-i', sig, *args], env=pe, text=True, timeout=4).strip()

    if os.environ.get('RIFT_TEST_WIDE') == '1':
        # Optional reproducible landscape shot. This output belongs only to
        # the disposable parent (the real host socket never sees hyprctl).
        previous = json.loads(ctl('-j','monitors'))
        assert len(previous) == 1
        print('wide headless output:', ctl('output','create','headless','RIFT-SHOT'), flush=True)
        wide = wait(lambda: next((m for m in json.loads(ctl('-j','monitors')) if m['name'] == 'RIFT-SHOT'), None))
        assert ctl('eval', 'hl.monitor({output="RIFT-SHOT",mode="1960x1071@60",position="0x0",scale=1})') == 'ok'
        assert ctl('eval', 'hl.monitor({output='+json.dumps(previous[0]['name'])+',disabled=true})') == 'ok'
        wait(lambda: len(json.loads(ctl('-j','monitors'))) == 1)
        ctl('dismissnotify', '-1')
    if seat_test:
        # Keep accidental physical input out of the acceptance run. Configure
        # only this disposable nested instance, *before* adding virtual devices.
        for item in json.loads(ctl('-j', 'devices'))['mice']:
            name = item['name']
            assert re.fullmatch(r'[a-zA-Z0-9._:-]+', name), name
            result = ctl('eval', 'hl.device({name=' + json.dumps(name) + ', enabled=false})')
            assert result == 'ok', result
            print('disabled forwarded pointer inside private parent:', name, flush=True)

    def wrapper():
        a = json.loads(ctl('-j', 'clients'))
        assert len(a) <= 1
        if a:
            assert a[0]['pid'] == rift.pid and a[0]['class'] == 'org.rift.Nested'
            return a[0]

    def snap(tag):
        target = tmp / (tag + '.png')
        sp.run(['grim', str(target)], env=pe, check=True, timeout=5)
        return target
    rift_env = dict(pe)
    themefile = home / 'cfg' / 'rift' / 'theme.lua'
    themefile.parent.mkdir(parents=True)
    themefile.write_text('return {')  # Broken first launch must still paint the default panel.
    rift_env.pop('RIFT_THEME', None)
    rift_env.pop('RIFT_STYLE', None)
    if seat_test:
        # Kitty reads only our temporary configuration. The hotkey still spawns
        # the real default binary; its test shell records exactly which socket.
        conf = home / 'cfg' / 'kitty'
        conf.mkdir(parents=True)
        recorder = tmp / 'recorder.py'
        recorder.write_text("import os,sys,pathlib\n"
            "p=pathlib.Path(os.environ['XDG_RUNTIME_DIR'])/(sys.argv[1]+'.record')\n"
            "def note(s):\n with p.open('a') as f: print(s,file=f)\n"
            "note('socket='+os.environ['WAYLAND_DISPLAY'])\n"
            "print('\\n\\n  '+sys.argv[1]+' / kitty\\n  '+pathlib.Path(os.environ['WAYLAND_DISPLAY']).name+'\\n',flush=True)\n"
            "for line in sys.stdin: note(line.rstrip('\\n'))\n")
        (conf / 'kitty.conf').write_text(f'linux_display_server wayland\nconfirm_os_window_close 0\n'
            f'shell /usr/bin/python3 {recorder} spawned\n')
        rift_env.pop('RIFT_TERMINAL', None)
        rift_env['RIFT_MOD'] = os.environ.get('RIFT_TEST_MOD', 'super')
        rift_env['LIBGL_ALWAYS_SOFTWARE'] = '1'
        # Trace Rift's real buffer submissions to the private parent.
        rift_env['WAYLAND_DEBUG'] = 'client'
    if seat_test:
        # Seed the disposable, owner-only XDG catalog before Rift snapshots it.
        appdir = pathlib.Path(rift_env['XDG_DATA_HOME']) / 'applications'
        appdir.mkdir(parents=True)
        rift_env['XDG_DATA_DIRS'] = str(tmp / 'empty-app-catalog')
        rift_env.pop('FLATPAK_USER_DIR',None)
        rift_env['FLATPAK_SYSTEM_DIR'] = str(tmp / 'empty-flatpak')
        def entry(id, label, keyword, output, extra=''):
            target = appdir / (id + '.desktop')
            target.write_text('[Desktop Entry]\nType=Application\nName='+label+'\nKeywords='+keyword+';\n'
                'Exec=kitty --config NONE -o linux_display_server=wayland -o confirm_os_window_close=0 '
                '/usr/bin/python3 '+str(recorder)+' '+output+'\n'+extra,encoding='utf-8')
            return target
        entry('rift-qa-other','Rift QA A-Other','aside','must-not-start')
        entry('rift-qa-alpha','Rift QA Alpha','фикстура;covered','app-alpha')
        entry('rift-qa-beta','Rift QA Beta','фикстура;covered','app-beta','DBusActivatable=true\n')
        entry('rift-qa-hidden','Rift QA A-Disabled','фикстура','must-not-start','NoDisplay=true\n')
        (appdir/'rift-qa-dbus-only.desktop').write_text('[Desktop Entry]\nType=Application\nName=Rift QA A-Dbus\n'
                'Keywords=фикстура;covered;\nDBusActivatable=true\n')
        entry('rift-qa-untrusted','Rift QA A-Untrusted','фикстура','must-not-start').chmod(0o666)
        keysfile = themefile.with_name('keys.conf')
        keysfile.write_text('launcher = Mod+j\n')  # Collision: startup falls back.
    if widget_test:
        # Private fixture code only; the normal smoke never enables Python implicitly.
        from widget_checks import setup_widgets, check_widgets
        setup_widgets(themefile.parent, rift_env)
    rift = proc([D / 'rift'], rift_env, 'rift')
    wait(lambda: 'WAYLAND_DISPLAY=' in read('rift.out'))
    child = tmp / read('rift.out').strip().split('=')[1]
    assert child.parent == tmp and child.name == f'rift-{rift.pid}' and child.is_socket() and (not child.samefile(parent))
    ce = dict(base, WAYLAND_DISPLAY=str(child))
    a = wait(wrapper)
    print('wrapper', a['size'], flush=True)

    if widget_test:
        check_widgets(locals())
        rift.terminate()
        assert rift.wait(4) == 0 and not child.exists() and hostsocket.is_socket()
        print('widget integration PASS', tmp, flush=True)
        sys.exit(0)

    def marker(name, marker):
        return wait(lambda: marker in read(name + '.out'))

    def fixture(name, color, *extra):
        return proc([tmp / 'client', name, color, *extra], ce, name, stdin=sp.PIPE)
    proto = pathlib.Path(sp.check_output(['pkg-config', '--variable=pkgdatadir', 'wayland-protocols'], text=True).strip())
    xdg = proto / 'stable/xdg-shell/xdg-shell.xml'
    rel = proto / 'unstable/relative-pointer/relative-pointer-unstable-v1.xml'
    for xml, stem, header in [(xdg, 'xdg', 'xdg-shell-client-protocol.h'), (rel, 'relative', 'relative-pointer-client.h')]:
        for mode, dest in [('client-header', header), ('private-code', stem + '.c')]:
            sp.run(['wayland-scanner', mode, xml, tmp / dest], check=True)
    sp.run(['cc', '-std=c11', QA / 'probe.c', tmp / 'xdg.c', tmp / 'relative.c', '-I', tmp, '-lwayland-client', '-lxkbcommon', '-o', tmp / 'client'], check=True)
    # Compare panel captures with the exact reference image generated for each
    # mapped count by the unit-test renderer. Capture only our private wrapper.
    def check_strip(tag, count, bottom=False, height=28, bg='171a21ff', fg='e9edf2ff'):
        ref = tmp / ('ref-' + tag + '.ppm')
        sp.run([D / 'rift-eidos-test', str(ref), str(wrapper()['size'][0]), str(height),
                str(count), bg, fg], check=True)
        from PIL import ImageChops
        expected = Image.open(ref).convert('RGB')
        x, y = wrapper()['at']; w, h = wrapper()['size']
        if bottom: y += h - height
        def matches():
            img = Image.open(snap(tag)).convert('RGB').crop((x, y, x+w, y+height))
            # Verify the full label area independently of the compositor's cursor.
            return not ImageChops.difference(img, expected).crop((0,0,min(w,180),height)).getbbox()
        wait(matches)

    check_strip('eidos-zero', 0)
    assert 'Eidos theme unchanged:' in read('rift.err')
    A = fixture('A', 'ffaa2211')
    marker('A', 'COMMIT root')
    check_strip('eidos-one', 1)
    B = fixture('B', 'ff19c963')
    marker('B', 'COMMIT root')
    time.sleep(0.4)
    check_strip('eidos-two', 2)
    pic = snap('pair')
    aa = tile_bbox(pic, (170, 34, 17))
    bb = tile_bbox(pic, (25, 201, 99))
    assert aa and bb and (aa[2] + 10 == bb[0])
    # Sample the actual Rift output, exclusively on the disposable parent.
    def check_pair(pic, aa, bb, colors):
        im = Image.open(pic).convert('RGB')
        x, y = wrapper()['at']
        w, h = wrapper()['size']
        assert aa == (x+4, y+28+4, x+w//2-5, y+h-4), (aa, (x,y,w,h))
        assert bb == (x+w//2+5, y+28+4, x+w-4, y+h-4), (bb, (x,y,w,h))
        bg = im.getpixel((x+w//2, y+h//3))
        for rect, color, border in zip([aa, bb], colors, [(57,63,74), (135,171,214)]):
            l,t,r,b = rect
            for i in range(16):
                for j in range(16):
                    inside = (i+.5-16)**2 + (j+.5-16)**2 <= 16**2
                    inner = i >= 2 and j >= 2 and (i+.5-16)**2 + (j+.5-16)**2 <= 14**2
                    expected = color if inner else border if inside else bg
                    for px,py in [(l+i,t+j),(r-1-i,t+j),(l+i,b-1-j),(r-1-i,b-1-j)]:
                        assert im.getpixel((px,py)) == expected, (px,py,i,j,inside,im.getpixel((px,py)),color,bg)
        assert all(im.getpixel((px,y+h//3)) == bg for px in range(aa[2],bb[0]))
        assert all(im.getpixel((px,y+h//3)) == bg for px in [x, x+3, x+w-4, x+w-1])
        return bg
    bg = check_pair(pic, aa, bb, [(170,34,17), (25,201,99)])
    print('corners and gap sampled; live background', bg, flush=True)
    # Resize the nested wrapper while A withholds its new buffer; both the
    # initially clipped old buffer and the eventually attached one must fit.
    feed(A, 'pause'); marker('A', 'PAUSE')
    original = wrapper()['size']
    assert ctl('eval', 'hl.config({general={gaps_out=36}})') == 'ok'
    wait(lambda: wrapper()['size'][0] < original[0])
    time.sleep(.20)
    p = snap('resize-old-buffer')
    def pair_at(p):
        return tile_bbox(p, (170,34,17)), tile_bbox(p, (25,201,99))
    check_pair(p, *pair_at(p), [(170,34,17), (25,201,99)])
    feed(A, 'resume'); time.sleep(.15)
    p = snap('resize-new-buffer')
    check_pair(p, *pair_at(p), [(170,34,17), (25,201,99)])
    print('resize clip before/after new SHM', original, '->', wrapper()['size'], flush=True)
    assert ctl('eval', 'hl.config({general={gaps_out=20}})') == 'ok'
    wait(lambda: wrapper()['size'] == original)
    time.sleep(.18)
    print('two real colored clients', aa, bb, flush=True)
    import socket, struct

    def ints(*v):
        return struct.pack('=' + str(len(v)) + 'I', *v)

    def string(s):
        v = s.encode() + b'\x00'
        return ints(len(v)) + v + b'\x00' * (-len(v) % 4)
    sock = socket.socket(socket.AF_UNIX)
    sock.settimeout(3)
    assert parent.is_socket() and parent.parent == tmp and (not parent.samefile(hostsocket)) and (host.poll() is None) and (wrapper()['pid'] == rift.pid)
    # Never point the virtual input socket at the desktop.
    sock.connect(str(parent))

    def req(obj, op, payload=b''):
        sock.sendall(ints(obj, (8 + len(payload)) * 65536 + op) + payload)

    def get(n):
        b = b''
        while len(b) < n:
            c = sock.recv(n - len(b))
            assert c
            b += c
        return b
    req(1, 1, ints(2))
    req(1, 0, ints(3))
    names = {}
    while True:
        obj, hdr = struct.unpack('=II', get(8))
        data = get((hdr >> 16) - 8)
        if (obj, hdr & 65535) == (3, 0):
            break
        if (obj, hdr & 65535) == (2, 0):
            n, l = struct.unpack_from('=II', data)
            names[data[8:8 + l - 1].decode()] = n
    for iface, num in [('zwlr_virtual_pointer_manager_v1', 4), ('wl_seat', 5)]:
        req(2, 0, ints(names[iface]) + string(iface) + ints(1, num))
    req(4, 0, ints(5, 6))

    def t():
        return int(time.monotonic() * 1000) & 4294967295

    def send(op, *v):
        req(6, op, ints(*v))
        req(6, 4)
        time.sleep(0.12)
    mw, mh = Image.open(pic).size

    def move(x, y):
        send(1, t(), x, y, mw, mh)

    def click(v, b=272):
        send(2, t(), b, v)

    def last(name):
        return read(name + '.out')

    def pos(name, tag):
        m = re.findall('(?:ENTER ' + tag + '|MOVE) ([-\\d.]+) ([-\\d.]+)', last(name))
        return tuple(map(float, m[-1]))
    move(aa[0] + 30, aa[1] + 40)
    marker('A', 'ENTER root')
    for outside in [(aa[0]+1, aa[1]+1), (aa[2]+3, aa[1]+35)]:
        before = len(last('A'))
        move(*outside)
        wait(lambda: 'LEAVE' in last('A')[before:])
        start = [len(last(n)) for n in 'AB']
        click(1); click(0)
        assert all('BTN ' not in last(n)[idx:] for n,idx in zip('AB', start))
        move(aa[0]+30, aa[1]+40)
    move(aa[0] + 34, aa[1] + 45)
    assert all((abs(a - b) <= 1 for a, b in zip(pos('A', 'root'), (34, 45)))), pos('A', 'root')
    feed(A, 'show')
    marker('A', 'SHOW')
    time.sleep(0.2)

    def cursorpic(tag):
        target = tmp / (tag + '.png')
        sp.run(['grim', '-c', str(target)], env=pe, check=True, timeout=4)
        return bbox(target, (17, 254, 34))
    shown = cursorpic('cursor-client')
    assert shown, shown
    feed(A, 'hide')
    marker('A', 'HIDE')
    time.sleep(0.2)
    assert cursorpic('cursor-hide') is None
    feed(A, 'show')
    time.sleep(0.2)
    click(1)
    marker('A', 'BTN 272 1')
    move(bb[0] + 32, bb[1] + 47)
    assert 'BTN' not in last('B') and pos('A', 'root')[0] > aa[2] - aa[0]
    click(1, 273)
    click(0)
    assert 'BTN 273 1' in last('A') and 'BTN 272 0' in last('A')
    move(bb[0] + 38, bb[1] + 49)
    click(0, 273)
    marker('B', 'ENTER root')
    assert 'BTN 273 0' in last('A') and 'BTN' not in last('B')
    feed(A, 'show')
    time.sleep(0.18)
    assert cursorpic('old-client-ignored') is None
    from PIL import ImageChops
    # In software-cursor mode even plain grim captures the parent cursor.
    # An otherwise solid patch at the known pointer location must contain a
    # non-green default cursor; the stale client cursor check above still holds.
    cx, cy = bb[0]+38, bb[1]+49
    patch = Image.open(tmp/'old-client-ignored.png').convert('RGB').crop((cx-2,cy-2,cx+28,cy+28))
    assert ImageChops.difference(patch, Image.new('RGB',patch.size,(25,201,99))).getbbox()
    req(6, 5, ints(0))
    send(7, t(), 0, 2560, 1)
    marker('B', 'AXIS 0 10.0')
    assert 'STEP 120' in last('B') and 'SOURCE 0' in last('B')
    print('wheel delivered', flush=True)
    send(0, t(), 256 * 6, 256 * 3)
    marker('B', 'REL 6.0 3.0 6.0 3.0')
    assert 'REL ' not in last('A')
    print('real relative event', flush=True)
    feed(B, 'menu')
    marker('B', 'COMMIT menu')
    time.sleep(0.15)
    move(bb[0] + 20, bb[1] + 17)
    marker('B', 'ENTER menu')
    assert all((abs(a - b) <= 1 for a, b in zip(pos('B', 'menu'), (10, 9))))
    # A's popup extends past its right edge, behind B's top-left corner.
    # B remains on top wherever it actually has pixels.
    feed(A, 'seam'); marker('A', 'COMMIT menu')
    for tag, color in [('seam', (255,0,255)), ('seam-recolor', (172,119,0))]:
        if tag.endswith('recolor'): feed(A, 'recolor')
        time.sleep(.15)
        im = Image.open(snap(tag)).convert('RGB')
        assert im.getpixel((aa[2]+2,aa[1]+1)) == color
        assert im.getpixel((bb[0]+1,bb[1]+1)) == color
        assert im.getpixel((bb[0]+8,bb[1]+9)) == (25,201,99)
    move(bb[0]+1,bb[1]+1); marker('A', 'ENTER menu')
    move(bb[0]+8,bb[1]+9); marker('B', 'ENTER root')
    feed(A, 'sub')
    time.sleep(0.12)
    move(aa[0] + 70, aa[1] + 66)
    marker('A', 'ENTER sub')
    assert all((abs(a - b) <= 1 for a, b in zip(pos('A', 'sub'), (10, 11))))
    feed(A, 'show')
    time.sleep(0.12)
    assert cursorpic('sub-show')
    feed(A, 'stale')
    time.sleep(0.12)
    assert cursorpic('stale-ignored')
    feed(A, 'hole')
    time.sleep(0.12)
    move(aa[0] + 71, aa[1] + 67)
    assert all((abs(a - b) <= 1 for a, b in zip(pos('A', 'root'), (71, 67))))
    move(aa[0] + 62, aa[1] + 58)
    time.sleep(0.1)
    assert all((abs(a - b) <= 1 for a, b in zip(pos('A', 'sub'), (2, 3))))
    click(1)
    move(bb[0] + 22, bb[1] + 18)
    n = len(last('B'))
    feed(A, 'unmap')
    marker('A', 'UNMAP')
    time.sleep(0.2)
    click(0)
    assert 'BTN 272 0' not in last('B')[n:]
    feed(A, 'quit')
    assert A.wait(3) == 0
    move(aa[0] + 190, aa[1] + 90)
    marker('B', 'ENTER root')
    click(1)
    marker('B', 'BTN 272 1')
    feed(B, 'quit')
    assert B.wait(3) == 0
    click(0)
    assert rift.poll() is None
    C = fixture('C', 'ff19c963')
    marker('C', 'COMMIT root')
    time.sleep(0.2)
    move(aa[0] + 40, aa[1] + 30)
    marker('C', 'ENTER root')
    click(1)
    click(0)
    marker('C', 'BTN 272 0')
    move(1, 1)
    marker('C', 'LEAVE')
    feed(C, 'quit')
    assert C.wait(3) == 0
    assert 'NO_CONSTRAINTS' in last('C')
    if seat_test:
        from seat_checks import check_seat
        check_seat(locals())
    sock.close()
    print('drag across clients + 2 buttons + popup + subsurface + unmap/destroy + outer leave PASS', flush=True)
    msg = ctl('eval', 'hl.dispatch(hl.dsp.window.close())')
    print('normal wrapper close', msg, flush=True)
    assert rift.wait(4) == 0 and (not child.exists()) and hostsocket.is_socket()
    print('PASS', tmp, flush=True)
finally:
    import signal
    for p in reversed(procs):
        if p.poll() is None:
            try:
                if p is host:
                    os.killpg(p.pid, signal.SIGTERM)
                else:
                    p.terminate()
                p.wait(2)
            except sp.TimeoutExpired:
                if p is host:
                    os.killpg(p.pid, signal.SIGKILL)
                else:
                    p.kill()
                p.wait(2)
            except ProcessLookupError:
                pass
    for f in files:
        f.close()
