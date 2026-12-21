"""Optional additional checks using only the verified private parent of smoke.py."""
import array
import os
import re
import socket
import subprocess as sp
import time


def check_seat(ctx):
    parent, tmp, rift = (ctx[k] for k in ('parent', 'tmp', 'rift'))
    sock, req, ints, string, names = (ctx[k] for k in ('sock', 'req', 'ints', 'string', 'names'))
    assert parent.parent == tmp and parent != ctx['hostsocket']
    assert ctx['wrapper']()['pid'] == rift.pid and sock.getpeername() == str(parent)
    move, click, wait, read, feed = (ctx[k] for k in ('move', 'click', 'wait', 'read', 'feed'))
    snap, bbox, marker, fixture = (ctx[k] for k in ('snap', 'bbox', 'marker', 'fixture'))
    # Send through the same parent/backend path as a real nested keyboard.
    iface = 'zwp_virtual_keyboard_manager_v1'
    req(2, 0, ints(names[iface]) + string(iface) + ints(1, 7))
    req(7, 0, ints(5, 8))
    keymap = sp.check_output(['xkbcli', 'compile-keymap', '--rules', 'evdev', '--model', 'pc105',
                              '--layout', 'us', '--output-format', '1']).rstrip(b'\0') + b'\0'
    fd = os.memfd_create('private-rift-keymap')
    try:
        os.write(fd, keymap)
        os.lseek(fd, 0, 0)
        data = ints(8, 16 << 16, 1, len(keymap))
        n = sock.sendmsg([data], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array('i', [fd]))])
        if n < len(data): sock.sendall(data[n:])
    finally:
        os.close(fd)
    mod, mask = (56, 8) if ctx['rift_env']['RIFT_MOD'] == 'alt' else (125, 64)

    def send(code, state):
        req(8, 1, ints(ctx['t'](), code, state))
        time.sleep(.035)

    def mods(value):
        req(8, 2, ints(value, 0, 0, 0))
        time.sleep(.04)

    def key(code): send(code, 1); send(code, 0)

    def chord(code, reverse=False, hold=0):
        send(mod, 1); mods(mask); send(code, 1)
        if hold: time.sleep(hold)
        if reverse:
            send(mod, 0); mods(0); send(code, 0)
        else:
            send(code, 0); send(mod, 0); mods(0)
        time.sleep(.12)

    def type_line(code): key(code); key(28)
    mods(0)

    def send_to(code):
        send(mod,1); mods(mask); send(42,1); mods(mask|1); key(code)
        send(42,0); mods(mask); send(mod,0); mods(0)

    from floating_checks import check_floating, check_float_rule
    check_floating(ctx,chord,key,lambda down: (send(mod,int(down)),mods(mask if down else 0)))
    check_float_rule(ctx,chord,key)
    from workspace_checks import check_workspaces
    check_workspaces(ctx,chord,key,send_to)
    from fullscreen_checks import check_fullscreen, check_kitty_fullscreen
    check_fullscreen(ctx, chord, key)
    from maximize_checks import check_maximize, check_kitty_maximized
    check_maximize(ctx, chord, key)
    from appearance_checks import check_appearance
    check_appearance(ctx, chord)
    from motion_checks import check_motion
    check_motion(ctx, chord)
    from style_checks import check_styles
    check_styles(ctx, chord, key)
    clients = []
    for name, color in [('D', 'ffaa2211'), ('E', 'ff19c963'), ('F', 'ffab6655')]:
        clients.append(fixture(name, color))
        marker(name, 'COMMIT root')
    d, e, f = clients
    time.sleep(.15)
    time.sleep(.15) # default layout transition settles
    img = snap('seat-three')
    colors = [(170,34,17), (25,201,99), (171,102,85)]
    rects = [ctx['tile_bbox'](img, c) for c in colors]
    assert all(rects)

    def logs(name): return read(name + '.out')

    def check_key(name, code=45):
        before = {n: len(logs(n)) for n in 'DEF'}
        key(code)
        wait(lambda: f'KEY {code} 0' in logs(name)[before[name]:])
        for n in 'DEF':
            part = logs(n)[before[n]:]
            assert part.count(f'KEY {code} 1\n') == (n == name), (name, n, part)
            assert part.count(f'KEY {code} 0\n') == (n == name), (name, n, part)

    check_key('F')
    (dx, dy), (ex, ey) = rects[0][:2], rects[1][:2]
    move(dx + 90, dy + 80); check_key('D')  # no button press
    off=len(logs('D'))
    for i in range(3): move(dx + 91+i, dy + 81+i)
    check_key('D')
    assert not re.search(r'^(KENTER|KLEAVE|TOP) ',logs('D')[off:],re.M), logs('D')[off:]
    # Runtime opt-out restores click-to-focus, including keyboard navigation
    # while the cursor is parked elsewhere. No movement is synthesized on reload.
    keys = ctx['keysfile']
    keys.write_text('focus_follows_mouse = false\n')
    chord(19); move(ex+30, ey+30); check_key('D')
    click(1); click(0); check_key('E')
    keys.write_text('focus_follows_mouse = true\n')
    chord(19); move(dx+40,dy+40); check_key('D')
    feed(d, 'sub'); marker('D', 'COMMIT menu')
    move(dx + 64, dy + 60); marker('D', 'ENTER sub')
    click(1); check_key('D'); move(ex + 20, ey + 18)
    click(1, 273); check_key('D'); click(0, 273); click(0)
    feed(e, 'menu'); marker('E', 'COMMIT menu')
    move(ex + 20, ey + 17); marker('E', 'ENTER menu')
    click(1); click(0); check_key('E')
    start = {n: len(logs(n)) for n in 'DEF'}
    chord(36, reverse=True, hold=.85); check_key('F')   # J forward, modifier released first
    chord(36); check_key('D')                # wraps
    chord(37); check_key('F')                # K backward, not identical with 3 clients
    chord(37); check_key('E')
    for n in 'DEF':
        text = logs(n)[start[n]:]
        assert not re.search(rf'KEY (36|37|{mod}) ', text), (n, text)
        assert not re.search(r'KENTER root [0-9]', text), (n, text)
        assert not re.search(rf'^MOD {mask} ', text, re.M), (n, text)
    # Verify raw nested Wayland events independently of a terminal's input handling.
    starts = {n:len(logs(n)) for n in 'DEF'}
    chord(57); move(dx+40,dy+40); click(1); click(0)
    key(32); key(14); key(1)
    for n,start in starts.items():
        events = logs(n)[start:]
        assert not re.search(r'^(BTN|KEY) ',events,re.M), events
    check_key('E'); move(ex+20,ey+17)
    # Live literal argv + exact modifier matching, not an implicit shell.
    from shlex import quote
    from pathlib import Path
    trace = ctx['tmp']/'argv.json'
    canary = ctx['tmp']/'no-shell'
    writer = ctx['tmp']/'record argv.py'
    writer.write_text("import json,os,sys\nfrom pathlib import Path\n"
        "Path(sys.argv[1]).write_text(json.dumps([os.environ['WAYLAND_DISPLAY'],*sys.argv[2:]]))\n")
    args = ['/usr/bin/python3',str(writer),str(trace),'space here','', '$HOME', ';', 'touch',str(canary)]
    keys.write_text('exec Mod+Shift+1 = '+' '.join(map(quote,args))+'\n')
    chord(19); chord(2)  # Mod+1 is intentionally not the same shortcut.
    assert not trace.exists()
    off = len(logs('E'))
    send(mod,1); mods(mask); send(42,1); mods(mask|1); key(2)
    send(42,0); mods(mask); send(mod,0); mods(0)
    import json
    wait(trace.exists)
    assert json.loads(trace.read_text()) == [ctx['child'].name,*args[3:]] and not canary.exists()
    assert not re.search(rf'^KEY ({mod}|2) ',logs('E')[off:],re.M)
    # A modal launcher must not dispatch custom commands.
    trace.unlink(); chord(57)
    send(mod,1); mods(mask); send(42,1); mods(mask|1); key(2)
    send(42,0); mods(mask); send(mod,0); mods(0); key(1)
    assert not trace.exists()
    # A non-binding chord must *not* be swallowed by the WM.
    chord(44)
    assert f'KEY {mod} 1' in logs('E') and f'KEY {mod} 0' in logs('E')
    assert 'KEY 44 1' in logs('E') and f'MOD {mask} ' in logs('E')
    # A modifier + mouse button must expose the modifier BEFORE the button.
    off = len(logs('E'))
    send(mod, 1); mods(mask); click(1); click(0); send(mod, 0); mods(0)
    part = logs('E')[off:]
    assert part.index(f'MOD {mask} ') < part.index('BTN 272 1'), part
    pic = snap('seat-static')
    assert [ctx['tile_bbox'](pic, c) for c in colors] == rects
    # Valid held button serial, explicit xdg_popup.grab. The keyboard chord
    # now belongs to the client and the first outside click dismisses, not focuses.
    move(dx+140, dy+108); click(1); feed(d, 'grab'); marker('D', 'COMMIT menu 48x32'); click(0)
    off = len(logs('D'))
    chord(36); check_key('D')
    assert 'KEY 36 1' in logs('D')[off:] and 'KEY 36 0' in logs('D')[off:]
    move(ex+130, ey+80); off = len(logs('E')); click(1); click(0)
    marker('D', 'POPUP_DONE'); check_key('D')
    assert 'BTN 272' not in logs('E')[off:]
    click(1); click(0); check_key('E')
    chord(16); assert e.wait(4) == 0; check_key('F')  # successor of middle
    feed(f, 'unmap'); marker('F', 'UNMAP'); check_key('D')
    chord(16); assert d.wait(4) == 0; feed(f, 'quit'); assert f.wait(4) == 0
    key(45); assert rift.poll() is None
    print('three clients: popup/subsurface owner, drag + hover, next/prev, clean key streams, close/unmap PASS', flush=True)

    def term(name, color):
        return ctx['proc'](['kitty', '--config', 'NONE', '-o', 'linux_display_server=wayland',
            '-o', 'confirm_os_window_close=0', '-o', 'background=#'+color, '--title', name,
            'python3', str(ctx['recorder']), name], dict(ctx['ce'], LIBGL_ALWAYS_SOFTWARE='1'), name)

    a = term('term-a', '39445c'); wait(lambda: read('term-a.record'))
    b = term('term-b', '394c44'); wait(lambda: read('term-b.record'))
    def record(name): return [line.strip() for line in read(name+'.record').splitlines()[1:]]
    def lines(name, expected): wait(lambda: record(name) == expected)
    def term_rects(tag):
        pic = snap(tag)
        return [ctx['tile_bbox'](pic, col) for col in [(57,68,92), (57,76,68)]]
    move(1,1)  # keep the nested cursor off the contents for pixel assertions
    from PIL import Image
    def ready_terms():
        rects = term_rects('kitty-two')
        if not all(rects): return None
        im = Image.open(tmp/'kitty-two.png').convert('RGB')
        for x,y,r,b in rects:
            glyphs = im.crop((x+4,y+24,min(x+165,r-4),min(y+150,b-4)))
            if glyphs.getextrema()[0][1] <= 110: return None
        return rects
    tr = wait(ready_terms)
    # These are real kitty SHM buffers, not the colored fixture clients. Crop
    # precisely to the disposable Rift window; no desktop or parent chrome.
    colors = [(57,68,92), (57,76,68)]
    ctx['check_pair'](tmp/'kitty-two.png', *tr, colors)
    x,y = ctx['wrapper']()['at']; w,h = ctx['wrapper']()['size']
    Image.open(tmp/'kitty-two.png').crop((x,y,x+w,y+h)).save(tmp/'rift-two-kitty.png')
    type_line(48); lines('term-b', ['b']); assert record('term-a') == []
    themefile, strip = ctx['themefile'], ctx['check_strip']
    from pathlib import Path
    themes = Path(__file__).resolve().parents[2] / 'themes'
    def tide(tag):
        strip(tag, 2, True, 36, '14465aff', 'ffda8bff')
        rects = term_rects(tag+'-geometry')
        assert rects == [(tr[0][0],y+4,tr[0][2],y+h-36-4),
                         (tr[1][0],y+4,tr[1][2],y+h-36-4)], rects
    themefile.write_bytes((themes/'tide.lua').read_bytes())
    chord(19); tide('eidos-bottom')
    Image.open(tmp/'eidos-bottom.png').crop((x,y,x+w,y+h)).save(tmp/'rift-two-kitty-tide.png')
    assert b.poll() is None and a.poll() is None and ctx['wrapper']()['pid'] == rift.pid
    type_line(20); lines('term-b', ['b','t']); assert record('term-a') == []
    for tag, text in [('syntax','return {'),('loop','while true do end'),
                      ('budget',"local s='xxxxxxxx'; while true do s=s..s end")]:
        offset = len(read('rift.err'))
        themefile.write_text(text); chord(19)
        wait(lambda: 'Eidos theme unchanged:' in read('rift.err')[offset:])
        tide('eidos-kept-'+tag)
    type_line(21); lines('term-b', ['b','t','y']); assert record('term-a') == []
    themefile.write_bytes((themes/'graphite.lua').read_bytes())
    chord(19); strip('eidos-top-again', 2)
    assert term_rects('eidos-restored-geometry') == tr
    print('same process and focused kitty: top 28 -> bottom 36 -> rejected syntax/loop/memory -> top 28 PASS',flush=True)
    # Launcher blocks even clicks outside its box and restores the same client.
    from PIL import ImageChops
    def panel_region(tag):
        p = Image.open(snap(tag)).convert('RGB')
        return p.crop((x+w//2-200,y+h//2-60,x+w//2+200,y+h//2+60))
    baseline = panel_region('before-launcher')
    def visual(tag, visible=True):
        return wait(lambda: bool(ImageChops.difference(baseline,panel_region(tag)).getbbox()) == visible)
    assert 'key bindings unchanged: two commands use the same shortcut' in read('rift.err')
    chord(57); visual('launcher-default')
    move(tr[0][0]+40,tr[0][1]+40); click(1); click(0)
    key(32); key(14); key(1); visual('launcher-escaped',False)
    type_line(22); lines('term-b',['b','t','y','u'])
    assert record('term-a') == []
    # Reload the binding without tearing down the display or changing focus.
    keys = ctx['keysfile']
    keys.write_text('launcher = Mod+F8\n')
    chord(19)
    type_line(23); lines('term-b',['b','t','y','u','i'])
    chord(66); visual('launcher-f8')
    empty_query = panel_region('launcher-empty-query')
    # Type 'co' to filter out the unrelated first result.
    key(46); key(24)
    after = panel_region('launcher-filter')
    assert ImageChops.difference(empty_query,after).getbbox()
    # Press Down selects Beta; it is the ONLY authorized application launch.
    key(108); key(28)
    wait(lambda: read('app-beta.record').splitlines()[:1] == ['socket='+ctx['child'].name])
    strip('eidos-three-after-app',3)
    assert not read('app-alpha.record') and not read('must-not-start.record')
    chord(16)
    strip('eidos-two-after-app',2)
    type_line(24); lines('term-a',['o'])
    # A new app appears on next open. Read its PNG only when the live Lua theme opts in.
    keys.write_text('launcher = Mod+r\n')
    off=len(read('rift.err')); chord(19)
    wait(lambda:'key bindings unchanged:' in read('rift.err')[off:])
    png=ctx['appdir'].parent/'icons/hicolor/32x32/apps/qa-icon.png'
    png.parent.mkdir(parents=True)
    icon_color=(247,18,173)
    Image.new('RGB',(32,32),icon_color).save(png)
    stamp=ctx['tmp']/'new-app-launched'
    (ctx['appdir']/'rift-qa-new.desktop').write_text('[Desktop Entry]\nType=Application\nName=ZZZNew\n'
        'Icon=qa-icon\nExec=/usr/bin/touch '+str(stamp)+'\n')
    # Closing Beta restored focus to A: the two visible rings have swapped.
    baseline = panel_region('before-launcher-refocused')
    chord(66); visual('launcher-f8-kept')
    key(44);key(44);key(44)
    def icon_pixels(tag):
        with Image.open(snap(tag)) as shot:
            return sum(n for n,c in shot.convert('RGB').crop((x,y,x+w,y+h)).getcolors(w*h) if c==icon_color)
    theme=ctx['themefile']
    old_theme=theme.read_text()
    assert icon_pixels('launcher-icon-default-off') == 0
    theme.write_text('return {launcher={show_icons=true}}')
    chord(19)
    wait(lambda:icon_pixels('launcher-icon-opt-in') > 200)
    theme.write_text(old_theme)
    chord(19)
    wait(lambda:icon_pixels('launcher-icon-off') == 0)
    key(28);wait(stamp.exists);visual('launcher-new-app-closed',False)
    assert not read('must-not-start.record')
    print('launcher: private Wayland app, typeahead, no pointer/key leakage, validated reload PASS',flush=True)
    move(tr[0][0]+40, tr[0][1]+40); click(1); click(0)
    type_line(30); lines('term-a', ['o','a']); assert record('term-b') == ['b','t','y','u','i']
    chord(36); type_line(46); lines('term-b', ['b','t','y','u','i','c'])
    chord(37); type_line(32); lines('term-a', ['o','a','d'])
    assert term_rects('kitty-static') == tr
    # Configure the actual terminal argv, including a quoted path; exercise
    # the additional default shortcut, not a direct test-side spawn.
    keys.write_text("launcher = Mod+F8\nterminal_command = kitty --config NONE -o linux_display_server=wayland "
        "-o confirm_os_window_close=0 /usr/bin/python3 " + quote(str(ctx['recorder'])) + " spawned\n")
    chord(19); chord(20)  # Mod+t
    child = ctx['child']
    wait(lambda: read('spawned.record').splitlines()[:1] == ['socket='+child.name])
    type_line(31); lines('spawned', ['s'])
    assert record('term-a') == ['o','a','d'] and record('term-b') == ['b','t','y','u','i','c']
    chord(16)
    time.sleep(.25)
    type_line(18); lines('term-a', ['o','a','d','e'])
    chord(16); assert a.wait(4) == 0; type_line(33); lines('term-b', ['b','t','y','u','i','c','f'])
    check_kitty_fullscreen(ctx, chord)
    check_kitty_maximized(ctx, chord)
    from launcher_tools_checks import check_launcher_tools
    check_launcher_tools(ctx,chord,key,mods,send,record)
    chord(16); assert b.wait(4) == 0 and rift.poll() is None
    req(8, 3)
    print('real kitty A=[o,a,d,e], B=[b,t,y,u,i,c,f], hotkey kitty=[s] on '+child.name+'; tiles unchanged PASS', flush=True)
