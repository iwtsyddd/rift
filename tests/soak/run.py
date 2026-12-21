"""Private 1280x720 wlroots headless -> unchanged Rift -> real kitty and Vim.
Usage: python3 run.py PARENT RIFT bench|workspaces|soak [seconds]
Everything resides inside one new /tmp/Rift QA directory. No host socket/env.
Recorded input-to-virtual-presentation is not physical input-to-photon timing.
"""
import argparse
import hashlib
import json
import os
import pathlib as P
import re
import shutil
import signal
import statistics
import subprocess as S
import tempfile
import time
import traceback
from PIL import Image, ImageChops
if not __debug__:
    raise RuntimeError('Run without -O: assertions enforce acceptance checks.')
ap = argparse.ArgumentParser()
ap.add_argument('parent', type=P.Path)
ap.add_argument('binary', type=P.Path)
ap.add_argument('mode', choices=('bench', 'workspaces', 'soak'))
ap.add_argument('seconds', type=int, nargs='?', default=1800)
ar = ap.parse_args()
if ar.mode == 'soak' and ar.seconds <= 0:
    ap.error('duration must be positive')
q = P.Path(tempfile.mkdtemp(prefix='rift-' + ar.mode + '-', dir='/tmp'))
run = q / 'xdg'
run.mkdir(mode=0o700)
home = q / 'home'
home.mkdir(mode=0o700)
cfg = home / 'cfg'
data = home / 'data'
for z in [cfg / 'rift', cfg / 'kitty', data / 'applications', home / 'cache', home / 'state']:
    z.mkdir(parents=True, exist_ok=True)
# Allowlist rather than inheriting the desktop environment; both D-Bus
# addresses intentionally point to nonexistent sockets inside the private run.
env = dict(
    PATH='/usr/bin', LANG='C.UTF-8', LC_ALL='C.UTF-8', HOME=str(home),
    XDG_RUNTIME_DIR=str(run), XDG_CONFIG_HOME=str(cfg),
    XDG_CACHE_HOME=str(home / 'cache'), XDG_STATE_HOME=str(home / 'state'),
    XDG_DATA_HOME=str(data), XDG_DATA_DIRS=str(home / 'empty-catalog'),
    FLATPAK_SYSTEM_DIR=str(home / 'empty-flatpak'),
    DBUS_SESSION_BUS_ADDRESS='unix:path=' + str(run / 'no-bus'),
    DBUS_SYSTEM_BUS_ADDRESS='unix:path=' + str(run / 'no-system-bus'),
    LIBGL_ALWAYS_SOFTWARE='1', MESA_SHADER_CACHE_DISABLE='true',
    NO_AT_BRIDGE='1', SHELL='/bin/sh', RIFT_RENDERER='pixman')
if 'LD_LIBRARY_PATH' in os.environ:
    env['LD_LIBRARY_PATH'] = os.environ['LD_LIBRARY_PATH']
ps = []
metrics = {}
durations = []
mem = []
report = {
    'format': 1, 'mode': ar.mode, 'binary': str(ar.binary.resolve()),
    'binary_sha256': hashlib.sha256(ar.binary.resolve().read_bytes()).hexdigest(),
    'output': [1280, 720, 60], 'renderer': 'Pixman', 'path': str(q),
    'terminal': 'kitty', 'metrics': metrics, 'pss': mem,
}
print(q, flush=True)
required = {name: shutil.which(name, path=env['PATH'])
            for name in ('kitty', 'vim', 'python3', 'grim', 'touch')}
if not all(required.values()):
    raise RuntimeError('missing installed QA fixture tools: ' + str([k for k, v in required.items() if not v]))

# Distinct backgrounds provide a full-frame negative visibility oracle.
colors = {'a': (18, 75, 101), 'b': (99, 44, 66)}
rec = q / 'term-record.py'
rec.write_text("""import os, pathlib, sys
phase = sys.argv[1]
path = pathlib.Path(os.environ['HOME']) / (phase + '.log')
def log(text):
    with path.open('a') as f: print(text, file=f)
log('socket=' + os.environ['WAYLAND_DISPLAY'])
print('RIFT / ' + phase.upper() + ' / PRIVATE TERMINAL', flush=True)
for line in sys.stdin:
    log(line.rstrip())
    if line.rstrip() == 'exit': break
""")
for n in ('a', 'b', 'edit'):
    c = '#%02x%02x%02x' % colors.get(n, (45, 70, 37))
    (cfg / 'kitty' / (n + '.conf')).write_text('linux_display_server wayland\nconfirm_os_window_close 0\nenable_audio_bell no\ncursor_blink_interval 0\nsync_to_monitor no\nbackground ' + c + '\n')

def kitty(n):
    return f'/usr/bin/kitty --config {cfg}/kitty/{n}.conf --title qa-{n}'
fixture = q / 'draft.txt'
fixture.write_text('private fixture\n')
keys = cfg / 'rift/keys.conf'
keys.write_text('terminal_command = ' + kitty('a') + ' /usr/bin/python3 ' + str(rec) + ' a\n' + 'exec Mod+Shift+1 = /usr/bin/touch ' + str(q / 'legacy-ran') + '\n')
for name, cmd in {'Lilac': kitty('b') + ' /usr/bin/python3 ' + str(rec) + ' b', 'Editor': kitty('edit') + ' /usr/bin/vim -Nu NONE -n -i NONE ' + str(fixture)}.items():
    (data / 'applications' / ('qa-' + name + '.desktop')).write_text('[Desktop Entry]\nType=Application\nName=' + name + '\nExec=' + cmd + '\n')


# All writes and input belong to the newly created child processes.
def stop_requested(_signum, _frame):
    raise KeyboardInterrupt()
signal.signal(signal.SIGTERM, stop_requested)

def start(name, args, e):
    f = (q / (name + '.log')).open('wb')
    p = S.Popen(args, stdin=S.PIPE, stdout=f, stderr=f, env=e, start_new_session=True)
    f.close()
    ps.append(p)
    return p

def wait(check, info='condition', sec=6):
    until = time.monotonic() + sec
    while time.monotonic() < until:
        if any(p.poll() is not None for p in ps):
            raise RuntimeError('process quit ' + str([(p.pid, p.poll()) for p in ps]) + ' ' + info)
        result = check()
        if result:
            return result
        time.sleep(0.025)
    raise RuntimeError('timeout ' + info)

def txt(path):
    return path.read_text(errors='replace') if path.exists() else ''

def capture(name='last'):
    dest = q / (name + '.png')
    assert (run / 'qa-outer').is_socket() and pe['WAYLAND_DISPLAY'] == str(run / 'qa-outer')
    S.run(['grim', '-o', 'HEADLESS-1', str(dest)], env=pe, stdin=S.DEVNULL, check=True, timeout=4, stdout=S.DEVNULL, stderr=S.PIPE)
    with Image.open(dest) as im:
        assert im.size == (1280, 720)
        return im.convert('RGB')

def pix(im):
    counts = {rgb: count for count, rgb in im.getcolors(im.width * im.height)}
    return {n: counts.get(color, 0) for n, color in colors.items()}

def state(expected, name='last'):
    def check():
        vals = pix(capture(name))
        return vals if all((v > 60_000 if n in expected else v == 0)
                           for n, v in vals.items()) else False
    return wait(check, name + ': ' + str(expected))

# Linux evdev codes intentionally go to the test parent's stdin (never /dev/input).
code = {**dict(zip('qwertyuiop', range(16, 26))), **dict(zip('asdfghjkl', range(30, 39))), **dict(zip('zxcvbnm', range(44, 51))), **dict(zip('1234567890', range(2, 12))), ' ': 57, '\n': 28}

def emit(vals):
    assert a.poll() is None and r.poll() is None
    a.stdin.write(bytes(vals))
    a.stdin.flush()

def key(k):
    emit([k | 128, k])

def chord(k, shift=False):
    emit([125 | 128] + ([42 | 128] if shift else []) + [k | 128, k] + ([42] if shift else []) + [125])

def type_(s):
    for ch in s:
        if ch == ':':
            emit([42 | 128, 39 | 128, 39, 42])
        else:
            key(code[ch])

def launch(query):
    chord(57)
    type_(query + '\n')

def sendline(to, s):
    p = home / (to + '.log')
    old = txt(p)
    other = home / (('a' if to == 'b' else 'b') + '.log')
    before = txt(other)
    type_(s + '\n')
    wait(lambda: s in txt(p)[len(old):].splitlines(), f'input {s} -> {to}')
    assert s not in txt(other)[len(before):].splitlines()

def addmem(phase):
    vals = []
    for _ in range(5):
        m = {k: int(v) for k, v in re.findall('^(Rss|Pss|Private_Clean|Private_Dirty):\\s+(\\d+)', P.Path(f'/proc/{r.pid}/smaps_rollup').read_text(), re.M)}
        vals.append([m['Rss'], m['Pss'], m['Private_Clean'] + m['Private_Dirty']])
        time.sleep(0.03)
    row = {
        'phase': phase, 'elapsed_s': round(time.monotonic() - beg, 3),
        'rss_kib': statistics.median(v[0] for v in vals),
        'pss_kib': statistics.median(v[1] for v in vals),
        'private_kib': statistics.median(v[2] for v in vals),
        'fds': len(list(P.Path(f'/proc/{r.pid}/fd').iterdir())),
    }
    mem.append(row)
    print('MEM', json.dumps(row), flush=True)

def timing():
    """In two idle terminals: time pipe dispatch to a new wrapper buffer and the next virtual presentation notification. Reject earlier unrelated activity; no screen capture during the sample."""
    last = txt(q / 'parent.log')
    stamps = re.findall('^B (\\d+) 1280x720$', last, re.M)
    if stamps and time.monotonic_ns() - int(stamps[-1]) < 130_000_000:
        return False
    pos = (q / 'parent.log').stat().st_size
    t = time.monotonic_ns()
    chord(57)

    def outcome():
        with (q / 'parent.log').open('rb') as f:
            f.seek(pos)
            l = f.read().decode()
        return re.search('^B (\\d+) 1280x720$[\\s\\S]*?^P (\\d+) (\\d+)$', l, re.M)
    m = wait(outcome, 'virtual buffer + presentation')
    b, p = map(int, m.groups()[:2])
    assert t <= b <= p
    durations.append(dict(buffer_ms=(b - t) / 1_000_000.0, present_ms=(p - t) / 1_000_000.0))
    key(1)
    return True

def bench():
    for _ in range(14):
        time.sleep(0.21)
        if not timing():
            time.sleep(0.2)
            timing()
    assert len(durations) >= 10, len(durations)
    metrics['input_ms'] = durations
    print('INPUT_TO_FIRST_VIRTUAL_PRESENT_MS', len(durations), statistics.median((v['present_ms'] for v in durations)), max((v['present_ms'] for v in durations)), flush=True)

def check_launcher():
    before = capture()
    chord(57)
    time.sleep(0.18)
    overlay = capture('launcher')
    bbox = ImageChops.difference(overlay, before).crop((250, 160, 1030, 560)).getbbox()
    assert bbox and bbox[2] - bbox[0] > 300 and (bbox[3] - bbox[1] > 100), bbox
    key(1)
    time.sleep(0.2)

def workspace_check():
    """Verify input and full-frame negative visibility; the explicit legacy binding must win."""
    chord(3, True)
    state('a', 'sent-b')
    sendline('a', 'alpha')
    chord(3)
    state('b', 'ws2')
    sendline('b', 'beta')
    chord(2, True)
    wait(lambda: (q / 'legacy-ran').is_file(), 'explicit legacy chord')
    state('b', 'legacy-preserved')
    chord(10)
    state('', 'empty9')
    prior = [txt(home / (n + '.log')) for n in 'ab']
    type_('hidden\n')
    time.sleep(0.25)
    assert prior == [txt(home / (n + '.log')) for n in 'ab']
    chord(2)
    state('a', 'restored-a')
    sendline('a', 'returna')
    chord(3)
    state('b', 'restored-b')
    sendline('b', 'returnb')
    chord(4, True)
    state('', 'vacated2')
    chord(4)
    state('b', 'ws3')
    sendline('b', 'movedb')
    chord(2)
    state('a', 'ws1')

def editor():
    """Launch actual Vim from Eidos and require its write-and-quit result on disk."""
    previous = fixture.read_text()
    launch('editor')
    wait(lambda: sum(k for k, rgb in capture('editor-open').getcolors(1280*720)
                     if rgb == (45, 70, 37)) > 60_000, 'Vim terminal mapped and drawn')
    # Vim may not consume input until it has initialized the PTY; its tty
    # input queue is already available once Kitty's window has been drawn.
    time.sleep(0.15)
    type_('i')
    type_('edited ')
    key(1)
    type_(':wq\n')
    wait(lambda: fixture.read_text() == 'edited ' + previous, 'Vim :wq exact bytes', 8)
    time.sleep(0.25)
    state('a', 'editor-closed')

def soak():
    deadline = time.monotonic() + ar.seconds
    start = deadline - ar.seconds
    n = 0
    editor_saves = 0
    terminal_reopens = 0
    while True:
        chord(4)
        state('b')
        sendline('b', 'cycleb' + str(n))
        chord(2)
        state('a')
        sendline('a', 'cyclea' + str(n))
        chord(57)
        time.sleep(0.07)
        type_('editor')
        time.sleep(0.06)
        key(1)
        if n and n % 10 == 0:
            editor()
            editor_saves += 1
        if n and n % 15 == 0:
            chord(4)
            state('b')
            sendline('b', 'exit')
            state('')
            offset = len(txt(home / 'b.log'))
            launch('lilac')
            wait(lambda: 'socket=rift-' + str(r.pid) in txt(home / 'b.log')[offset:], 'relaunched Kitty on WS3')
            state('b')
            sendline('b', 'reopened' + str(n))
            chord(2)
            state('a')
            terminal_reopens += 1
        if n % 6 == 0:
            chord(50)
            time.sleep(0.18)
            chord(50)
            addmem('soak-' + str(n))
            (q / 'partial.json').write_text(json.dumps(report, indent=2))
        n += 1
        now = time.monotonic()
        if now >= deadline:
            break
        time.sleep(min(deadline - now, max(0, 20 * n - (now - start))))
    metrics['soak_seconds'] = time.monotonic() - start
    metrics['verified_cycles'] = n
    metrics['extra_saved_vim_sessions'] = editor_saves
    metrics['terminal_reopens'] = terminal_reopens
    print('SOAK', metrics['soak_seconds'], n, flush=True)
try:
    a = start('parent', [ar.parent.resolve()], env)
    wait(lambda: (run / 'qa-outer').is_socket(), 'private outer')
    pe = dict(env, WAYLAND_DISPLAY=str(run / 'qa-outer'))
    r = start('rift', [ar.binary.resolve()], pe)
    wait(lambda: (run / f'rift-{r.pid}').is_socket(), 'Rift inner')
    wait(lambda: 'MAPPED' in txt(q / 'parent.log'), 'parent mapped')
    beg = time.monotonic()
    time.sleep(0.36)
    addmem('idle')
    chord(28)
    wait(lambda: 'socket=' in txt(home / 'a.log'), 'first terminal')
    assert P.Path(txt(home / 'a.log').splitlines()[0].removeprefix('socket=')).name == f'rift-{r.pid}'
    state('a', 'one')
    sendline('a', 'first')
    launch('lilac')
    wait(lambda: 'socket=' in txt(home / 'b.log'), 'Eidos launches second terminal')
    assert P.Path(txt(home / 'b.log').splitlines()[0].removeprefix('socket=')).name == f'rift-{r.pid}'
    state('ab', 'two')
    sendline('b', 'second')
    chord(36)
    sendline('a', 'nexta')
    chord(37)
    sendline('b', 'prevb')
    check_launcher()
    time.sleep(0.35)
    addmem('two-kitty')
    bench()
    if ar.mode != 'bench':
        workspace_check()
        editor()
        if ar.mode == 'soak':
            soak()
        chord(4)
        state('b')
        sendline('b', 'exit')
        state('')
        chord(2)
        state('a')
        sendline('a', 'exit')
    else:
        sendline('b', 'exit')
        state('a')
        sendline('a', 'exit')
    state('', 'closed')
    time.sleep(0.37)
    addmem('after-close')
    r.terminate()
    assert r.wait(5) == 0 and not (run / f'rift-{r.pid}').exists()
    a.stdin.close()
    assert a.wait(4) == 0 and not (run / 'qa-outer').exists()
    assert all('assertion' not in txt(q / (x + '.log')).lower() for x in ('rift', 'parent'))
    report['pass'] = True
    print('PASS', q, flush=True)
except BaseException:
    report['pass'] = False
    report['error'] = traceback.format_exc()
    raise
finally:
    for proc in reversed(ps):
        if proc.poll() is None:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                proc.wait(3)
            except S.TimeoutExpired:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                proc.wait(3)
    (q / 'report.json').write_text(json.dumps(report, indent=2))
