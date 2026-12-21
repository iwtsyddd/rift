"""Private host keyboard -> Rift -> two xdg-shell clients (no host input).

Usage: python3 tests/soak/keyboard.py /path/to/fixture/dir /path/to/rift [path/to/rift-eidos-test]
The optional renderer binary adds exact live panel captures (requires grim/Pillow).
The fixture directory contains rift-qa-parent from build-parent.sh.
"""
import io
import os
from pathlib import Path
import re
import struct
import subprocess as sp
import sys
import tempfile
import time

if not __debug__:
    raise RuntimeError('Run without -O: assertions enforce acceptance checks.')

fixtures, binary, *panel_test = map(lambda arg: Path(arg).resolve(), sys.argv[1:])
assert len(panel_test) <= 1
if panel_test:
    from PIL import Image, ImageChops
q = Path(tempfile.mkdtemp(prefix='rift-keyboard-', dir='/tmp'))
print(q, flush=True)
runtime = q / 'runtime'
runtime.mkdir(mode=0o700)
home = q / 'home'
cfg = home / 'cfg' / 'rift'
cfg.mkdir(parents=True)
if panel_test:
    (cfg / 'rift.conf').write_text('locale = ru\n')
    (cfg / 'style.lua').write_text('return {open_duration_ms=0,layout_duration_ms=0}')
    (cfg / 'widgets.lua').write_text("return {{icon='wifi'}, {icon='bluetooth'}}")
env = dict(PATH='/usr/bin', LANG='C.UTF-8', HOME=str(home), XDG_RUNTIME_DIR=str(runtime),
           XDG_CONFIG_HOME=str(home / 'cfg'), XDG_CACHE_HOME=str(home / 'cache'),
           XDG_DATA_HOME=str(home / 'data'), XDG_STATE_HOME=str(home / 'state'),
           XDG_DATA_DIRS=str(home / 'empty'), RIFT_RENDERER='pixman',
           DBUS_SESSION_BUS_ADDRESS='unix:path=' + str(runtime / 'no-session-bus'),
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=' + str(runtime / 'no-system-bus'))
if 'LD_LIBRARY_PATH' in os.environ:
    env['LD_LIBRARY_PATH'] = os.environ['LD_LIBRARY_PATH']
protocols = Path(sp.check_output(['pkg-config', '--variable=pkgdatadir', 'wayland-protocols'], text=True).strip())
for xml, stem, header in [('stable/xdg-shell/xdg-shell.xml', 'xdg', 'xdg-shell-client-protocol.h'),
                           ('unstable/relative-pointer/relative-pointer-unstable-v1.xml', 'relative', 'relative-pointer-client.h')]:
    sp.run(['wayland-scanner', 'client-header', protocols / xml, q / header], check=True)
    sp.run(['wayland-scanner', 'private-code', protocols / xml, q / (stem + '.c')], check=True)
sp.run(['cc', '-std=c11', Path(__file__).resolve().parents[1] / 'pointer' / 'probe.c',
        q / 'xdg.c', q / 'relative.c', '-I', q, '-lwayland-client', '-lxkbcommon',
        '-o', q / 'client'], check=True)
ps = []


def log(name):
    return (q / (name + '.log')).read_text()


def wait(ready, description):
    until = time.monotonic() + 4
    while time.monotonic() < until:
        assert all(p.poll() is None for p in ps), [(p.args, p.poll()) for p in ps]
        if result := ready():
            return result
        time.sleep(.025)
    raise AssertionError(description)


def start(name, args, e):
    with (q / (name + '.log')).open('wb') as out:
        p = sp.Popen(args, stdin=sp.PIPE, stdout=out, stderr=out, env=e)
    ps.append(p)
    return p


def check(text, *rows):
    for row in rows:
        assert row in text.splitlines(), (row, text)


try:
    host = start('host', [fixtures / 'rift-qa-parent'], dict(env, RIFT_QA_KEYBOARD='1'))
    outer = runtime / 'qa-outer'
    wait(outer.is_socket, 'private host socket')
    rift = start('rift', [binary], dict(env, WAYLAND_DISPLAY=str(outer)))
    child = runtime / f'rift-{rift.pid}'
    wait(lambda: child.is_socket() and 'MAPPED' in log('host') and
         str(child.name) in log('rift'), 'Rift wrapper and child socket')
    assert child.parent == outer.parent == runtime and not child.samefile(outer)
    if panel_test:
        desktop = dict(env, WAYLAND_DISPLAY=str(outer))
        tray = (1170, 0, 1280, 28)
        reference = {}
        for label in ('', 'en', 'ru', '#1', '#3'):
            path = q / (f'reference-{label or "absent"}.ppm')
            sp.run([panel_test[0], path, '1280', '28', '0', '171a21ff', 'e9edf2ff', label],
                   env=env, check=True, timeout=3)
            with Image.open(path) as image:
                reference[label] = image.crop(tray)
        assert len({im.tobytes() for im in reference.values()}) == len(reference)

    def snap():
        data = sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=desktop, timeout=3)
        return Image.open(io.BytesIO(data)).convert('RGB')

    def panel(label, name=None):
        def match():
            image = snap()
            return image if image.crop(tray).tobytes() == reference[label].tobytes() else None
        image = wait(match, f'live panel shows {label or "no label"} ({name})')
        if name:
            image.crop((1160, 0, 1280, 34)).save(q / (name + '.png'))
        return image

    def send(*events):
        assert host.poll() is None and rift.poll() is None
        host.stdin.write(bytes(events))
        host.stdin.flush()

    def down(code): send(128 + code)
    def up(code): send(code)
    def key(code): send(128 + code, code)
    def chord(code): send(253, 128 + code, code, 125)
    def layout_switch(): send(184, 170, 42, 56)   # host XKB Alt+Shift
    def host_cmd(op): send(128, op)

    def app(name, color):
        start(name, [q / 'client', name, color], dict(env, WAYLAND_DISPLAY=str(child)))
        wait(lambda: 'KENTER root' in log(name), 'focus ' + name)

    def checkpoint(name, code, sym, group, depressed=0):
        off = len(log(name))
        key(code)
        events = wait(lambda: log(name)[off:] if f'KEY {code} 0' in log(name)[off:] else '',
                      f'press/release {code} to {name}')
        check(events, f'SYM {code} {sym}', f'KEY {code} 1', f'KEY {code} 0')
        assert events.count(f'KEY {code} 1\n') == events.count(f'KEY {code} 0\n') == 1, events
        mods = re.findall(r'^MOD (\d+) (\d+) (\d+) (\d+)$', log(name), re.M)
        assert tuple(map(int, mods[-1])) == (depressed, 0, 0, group), (name, mods)
        return events

    app('a', 'ffaa2211')
    app('b', 'ff19c963')
    checkpoint('b', 30, 'a', 0)
    if panel_test: panel('en', '01-en')
    layout_switch()
    checkpoint('b', 30, 'Cyrillic_ef', 1)
    if panel_test: panel('ru', '02-ru')
    layout_switch()
    checkpoint('b', 30, 'a', 0)
    if panel_test: panel('en')
    print('PASS host Alt+Shift EN → RU → EN with decoded client keysyms + releases', flush=True)

    # Super+J is an existing Rift action and a modal must not leak its chord.
    off = {n: len(log(n)) for n in ('a', 'b')}
    chord(36)
    wait(lambda: 'KENTER root\n' in log('a')[off['a']:], 'Super+J switched to A')
    checkpoint('a', 30, 'a', 0)
    for n in off:
        assert not re.search(r'^KEY (125|36) ', log(n)[off[n]:], re.M), log(n)[off[n]:]
    off = len(log('a'))
    send(253, 172, 44, 125)  # Super+Z is not a Rift action.
    events = wait(lambda: log('a')[off:] if 'KEY 125 0\n' in log('a')[off:] else '', 'ordinary Super chord')
    check(events, 'KEY 125 1', 'KEY 44 1', 'KEY 44 0', 'KEY 125 0')
    print('PASS consumed and ordinary Super chords + app focus', flush=True)

    off = len(log('a'))
    layout_switch()
    down(125)
    down(44)
    wait(lambda: 'KEY 44 1' in log('a')[off:], 'published Super and Z')
    off = len(log('a'))
    host_cmd(1)
    wait(lambda: 'KLEAVE' in log('a')[off:], 'host leave must drop nested keyboard focus')
    if panel_test: panel('', '03-unfocused')
    up(44)
    up(125)
    host_cmd(2)
    wait(lambda: 'KENTER root\n' in log('a')[off:], 'host re-enter with clean held-key list')
    checkpoint('a', 30, 'Cyrillic_ef', 1)
    assert 'KEY 125 1\n' not in log('a')[off:], log('a')[off:]
    if panel_test: panel('ru')
    print('PASS host leave/re-entry drops held Super + ordinary key without resetting RU', flush=True)

    off = {n: len(log(n)) for n in ('a', 'b')}
    down(45)
    chord(36)  # Mod+J while still in RU; the ordinary held key crosses focus.
    wait(lambda: 'KENTER root 45\n' in log('b')[off['b']:], 'RU Super+J and held key to B')
    up(45)
    wait(lambda: 'KEY 45 0\n' in log('b')[off['b']:], 'ordinary release reached B after focus')
    check(log('a')[off['a']:], 'KEY 45 1', 'KLEAVE')
    assert 'KEY 45 1\n' not in log('b')[off['b']:] and 'KEY 45 0\n' not in log('a')[off['a']:]
    for n in off:
        assert not re.search(r'^KEY (125|36) ', log(n)[off[n]:], re.M), log(n)[off[n]:]
    checkpoint('b', 30, 'Cyrillic_ef', 1)
    chord(36)
    wait(lambda: 'KENTER root\n' in log('a')[off['a']:], 'RU Super+J switched back to A')
    print('PASS RU shortcuts and a held ordinary key release after client switch', flush=True)

    # Real Wayland enter keys are a snapshot. A chord that started outside
    # the wrapper must not run inside it, nor emit the chord's later release.
    off = {n: len(log(n)) for n in ('a', 'b')}
    host_cmd(1)
    down(125)
    down(36)
    host_cmd(2)
    wait(lambda: 'KENTER root\n' in log('a')[off['a']:], 'return with inherited host chord')
    up(36)
    up(125)
    checkpoint('a', 30, 'Cyrillic_ef', 1)
    for n in off:
        assert not re.search(r'^KEY (125|36) ', log(n)[off[n]:], re.M), log(n)[off[n]:]
    print('PASS outside-held Super+J does not trigger or emit unmatched releases after enter', flush=True)

    off = len(log('a'))
    down(125)
    host_cmd(3)
    wait(lambda: 'CAP 1\n' in log('a')[off:], 'keyboard detached')
    if panel_test: panel('', '04-detached')
    up(125)
    host_cmd(4)
    wait(lambda: 'CAP 3\n' in log('a')[off:], 'keyboard restored')
    wait(lambda: 'KENTER root\n' in log('a')[off:], 'keyboard refocused on capability restore')
    checkpoint('a', 30, 'Cyrillic_ef', 1)
    assert not re.search(r'^KEY 125 ', log('a')[off:], re.M), log('a')[off:]
    if panel_test: panel('ru', '05-reattached')
    print('PASS keyboard capability detach/reattach preserves layout and clears pending Super', flush=True)

    layout_switch()
    off = len(log('a'))
    chord(57)
    wait(lambda: 'KLEAVE' in log('a')[off:], 'launcher grabbed keyboard')
    key(32); key(14); key(1)
    wait(lambda: 'KENTER root\n' in log('a')[off:], 'launcher dismissal restored focus')
    assert not re.search(r'^KEY (125|57|32|14|1) ', log('a')[off:], re.M), log('a')[off:]
    checkpoint('a', 30, 'a', 0)
    print('PASS launcher dismissal restores focused client without stealing next normal release', flush=True)
    from key_repeat_checks import check_repeat
    check_repeat(q, home, cfg, down, up, key, chord, wait, log,
                 client_env=dict(env, WAYLAND_DISPLAY=str(child)))
    if panel_test:
        print('PASS exact EN/RU pixels in Russian UI across switch, focus and detach/reattach', flush=True)
        host_cmd(1); panel('')
        layout_switch()  # switch on the private host while Rift has no focus
        host_cmd(2); panel('ru')
        checkpoint('a', 30, 'Cyrillic_ef', 1)
        chord(19)  # Mod+R reload
        panel('ru')
        chord(33)  # Mod+F fullscreen
        wait(lambda: snap().getpixel((1279, 0)) != (23, 26, 33), 'panel hidden in fullscreen')
        layout_switch()
        checkpoint('a', 30, 'a', 0)
        chord(33); panel('en')
        print('PASS fresh snapshot after refocus, live reload, and group switch in fullscreen', flush=True)

        host_cmd(5); panel('', '06-single')
        checkpoint('a', 30, 'a', 0)
        host_cmd(6); panel('en')
        host_cmd(7); panel('#1', '07-other-first')
        host_cmd(6); panel('en')
        layout_switch(); panel('ru')
        layout_switch(); panel('#3', '08-other-third')
        host_cmd(9); panel('')
        host_cmd(10); panel('#3')
        host_cmd(8); panel('')
        host_cmd(6)  # restore map, but an invalid snapshot must not reappear
        time.sleep(.15); panel('')
        host_cmd(10); panel('en')
        print('PASS single/replaced/rejected keymaps, fallback slots, invalid and fresh snapshots', flush=True)

        def buffers(): return sum(row.startswith('B ') for row in log('host').splitlines())
        time.sleep(.2)
        start_buffers = buffers()
        key(42); host_cmd(10)  # ordinary Shift and a duplicate snapshot
        time.sleep(.35)
        panel('en')
        assert buffers() == start_buffers, 'idle, Shift or duplicate group repainted the wrapper'
        print('PASS no wrapper buffer commit for idle, Shift or duplicate group', flush=True)

        difference = ImageChops.difference(reference['en'], reference['ru']).getbbox()
        # Only the label changes between these captures.
        x = tray[0] + difference[2] - 2
        off = len(log('a'))
        send(*struct.pack('<BHH', 0, x, 14), *struct.pack('<BHH', 0, 620 | (3 << 14), 350))
        checkpoint('a', 30, 'a', 0)
        assert 'KLEAVE' not in log('a')[off:], 'layout click opened a modal'
        send(*struct.pack('<BHH', 0, 1260, 14))
        wait(lambda: 'KLEAVE' in log('a')[off:], 'status icon still opens Quick settings')
        key(1)
        wait(lambda: 'KENTER root' in log('a')[off:], 'Escape restores child focus')
        print('PASS the label is inert and the original status hit region still opens Quick settings', flush=True)

        # A multi-layout host still must render the existing strip byte-for-byte
        # on a 42px wrapper, without squeezing out the active desk.
        send(*struct.pack('<BHH', 255, 42, 160))
        wait(lambda: re.search(r'^B \d+ 42x160$', log('host'), re.M), '42px wrapper resized')
        narrow = q / 'reference-narrow.ppm'
        sp.run([panel_test[0], narrow, '42', '28', '0', '171a21ff', 'e9edf2ff', ''],
               env=env, check=True, timeout=3)
        with Image.open(narrow) as im:
            narrow_pixels = im.convert('RGB').tobytes()
        def narrow_panel(): return snap().crop((0, 0, 42, 28)).tobytes() == narrow_pixels
        wait(narrow_panel, 'original strip while EN is active at 42px')
        layout_switch()
        checkpoint('a', 30, 'Cyrillic_ef', 1)
        assert narrow_panel(), 'RU changed the original 42px strip'
        print('PASS 42px multi-layout output keeps the original desk strip', flush=True)
finally:
    for p in reversed(ps):
        if p.poll() is None:
            p.terminate()
        try:
            p.wait(timeout=4)
        except sp.TimeoutExpired:
            p.kill()
            p.wait()
