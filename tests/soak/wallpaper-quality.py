"""Pixel equality for wallpaper storage changes, using an unmodified Rift reference.
Usage: python3 wallpaper-quality.py QA_PARENT REFERENCE RIFT [--render-node /dev/dri/renderD128 --icd PATH]
All pictures, sockets and input are private. No VRAM measurement is implied.
"""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess as sp
import tempfile
import time
from PIL import Image, ImageChops, ImageDraw

assert __debug__
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('parent', type=Path)
ap.add_argument('reference', type=Path)
ap.add_argument('candidate', type=Path)
ap.add_argument('--render-node')
ap.add_argument('--icd')
ap.add_argument('--check-qualities', action='store_true',
                help='also hot-reload economy/original in the candidate and resize with the source absent')
args = ap.parse_args()
q = Path(tempfile.mkdtemp(prefix='rift-wallpaper-quality-'))
print(q, flush=True)
# Checker/hairline details, gradients and alpha silhouettes exercise different
# pitches and fractional cover origins. The synthetic source uses all 3840x2160 pixels.
sw, sh = 3840, 2160
small = Image.new('RGBA', (257, 313)); small.putdata([
    ((x * 31 + y * 17) & 255, (x * 13 + y * 59) & 255, (x * 67 + y * 43) & 255,
     255 if x < 128 else (x * 29 + y * 23) & 255)
    for y in range(313) for x in range(257)
])
source = Image.new('RGBA', (sw, sh))
for y in range(0, sh, 313):
    for x in range(0, sw, 257):
        source.paste(small, (x, y))
draw = ImageDraw.Draw(source)
for i in range(9):
    draw.line((14 + i*11, 65 + i*29, sw - 90, 1600 + i*37), fill=(251, 237, 86, 255), width=1 + i%3)
path = q/'pattern.png'; source.save(path); del source
assert path.stat().st_size < 6*1024*1024
# First check 2x reduction. Then odd and portrait crops. Finally native 4K.
states = [(1920,1080), (1293,763), (859,963), (2560,1440), (3840,2160), (1920,1080)]
results = {}


def measure(label, binary):
    scratch = q/label; scratch.mkdir()
    run = scratch/'run'; run.mkdir(mode=0o700)
    cfg = scratch/'config'/'rift'; cfg.mkdir(parents=True)
    asset = cfg/'pattern.png'; asset.write_bytes(path.read_bytes())
    (cfg/'style.lua').write_text("return {wallpaper={path='pattern.png',color='#406080'},background='#213957'}\n")
    (cfg/'widgets.lua').write_text("return {{text='qa'},quick={'battery'}}\n")
    env = dict(PATH='/usr/bin', LANG='C.UTF-8', HOME=str(scratch), XDG_RUNTIME_DIR=str(run),
               XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(scratch/'cache'),
               XDG_DATA_HOME=str(scratch/'data'), XDG_DATA_DIRS=str(scratch/'empty'),
               DBUS_SESSION_BUS_ADDRESS='unix:path='+str(run/'absent-user'),
               DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(run/'absent-system'),
               RIFT_RENDERER='vulkan' if args.render_node else 'pixman')
    if 'LD_LIBRARY_PATH' in os.environ: env['LD_LIBRARY_PATH'] = os.environ['LD_LIBRARY_PATH']
    if args.icd: env['VK_DRIVER_FILES'] = args.icd
    penv = env.copy()
    if args.render_node: penv['RIFT_QA_RENDER_NODE'] = args.render_node
    ps = []
    def start(name, argv, e):
        with (scratch/(name+'.log')).open('wb') as f:
            proc = sp.Popen(argv, env=e, stdin=sp.PIPE, stdout=f, stderr=f)
        ps.append(proc)
        return proc
    def wait(test, why):
        end = time.monotonic() + 8
        while time.monotonic() < end:
            assert all(p.poll() is None for p in ps), why
            if val := test(): return val
            time.sleep(.015)
        raise AssertionError(why)
    def log(): return (scratch/'parent.log').read_text()
    def shot():
        b = sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'], env=outer, timeout=5)
        return Image.open(io.BytesIO(b)).convert('RGB')
    def size(w,h):
        pos = len(log()); sent = time.monotonic_ns()
        host.stdin.write(struct.pack('<BHH', 255, w, h)); host.stdin.flush()
        def commit():
            # The first same-sized wrapper buffer may only acknowledge the
            # configure (blank). Wait for the actual painted buffer as well.
            commits = [ln for ln in log()[pos:].splitlines()
                       if ln.startswith('B ') and ln.endswith(f' {w}x{h}')]
            if len(commits) >= 2: return int(commits[1].split()[1])
        return round((wait(commit,f'painted private configure {w}x{h}')-sent)/1e6, 2)
    try:
        host = start('parent', [args.parent.resolve(),'3840x2160'], penv)
        wait(lambda: (run/'qa-outer').is_socket(),'parent')
        outer = dict(env, WAYLAND_DISPLAY=str(run/'qa-outer'))
        began = time.monotonic_ns()
        wm = start('rift', [binary.resolve()], outer)
        wait(lambda: 'MAPPED' in log() and ' 3840x2160' in log(), 'initial private wrapper')
        if args.render_node: assert 'Vulkan renderer active' in (scratch/'rift.log').read_text()
        size(*states[0])
        wait(lambda:shot().getpixel((40,0)) == (33,57,87),'initial wallpaper/theme')
        timings = []; hashes = []; startup_ms=(time.monotonic_ns()-began)/1e6
        if args.check_qualities and label == 'candidate':
            w,h = states[0]
            def digest(w,h):
                return hashlib.sha256(shot().crop((0,32,w,h)).tobytes()).hexdigest()
            def reload(quality, bg):
                pos = (scratch/'rift.log').stat().st_size
                (cfg/'style.lua').write_text(f"return {{wallpaper={{path='pattern.png',color='#406080',quality='{quality}'}},background='#{bg}'}}")
                # EV_KEY left meta + R to the private wrapper only.
                host.stdin.write(bytes([125|128,19|128,19,125])); host.stdin.flush()
                if quality == 'invalid':
                    wait(lambda: 'wallpaper.quality' in (scratch/'rift.log').read_text()[pos:], 'reject invalid mode')
                else:
                    wait(lambda: shot().getpixel((40,0)) == tuple(bytes.fromhex(bg)), 'publish '+quality)
            original = digest(w,h)
            reload('original','224567'); assert digest(w,h) == original
            reload('economy','345678'); economy = digest(w,h); assert economy != original
            reload('invalid','124578'); assert digest(w,h) == economy
            # Resize non-proportionally without access to the source file. Each
            # result must still match once the same output dimensions return.
            hidden = asset.with_suffix('.hidden'); asset.rename(hidden)
            seen = {(w,h): economy}
            for shape in [states[1],states[2],states[3],states[1],states[2],states[0]]:
                size(*shape); got = digest(*shape)
                if shape in seen: assert got == seen[shape], shape
                seen[shape] = got
            hidden.rename(asset)
            reload('original','213957'); assert digest(w,h) == original
            print('PASS: original/economy/invalid/original reload plus cached economy resize', flush=True)
        for i, (w,h) in enumerate(states):
            if i:
                if i == 2: asset.write_bytes(b'changed source without Mod+R'*32)
                timings.append(size(w,h))
            im=shot().crop((0,32,w,h))
            hashes.append(hashlib.sha256(im.tobytes()).hexdigest())
            im.save(scratch/f'{i}-{w}x{h}.png')
        results[label]={'hashes':hashes,'virtual_configure_ms':timings,'startup_to_sample_upper_ms':startup_ms}
        wm.terminate(); assert wm.wait(5)==0
        host.stdin.close(); assert host.wait(5)==0
    finally:
        for p in reversed(ps):
            if p.poll() is None:
                p.terminate()
                try: p.wait(2)
                except sp.TimeoutExpired: p.kill(); p.wait(2)


for label,exe in [('reference',args.reference),('candidate',args.candidate)]:
    measure(label,exe)
(q/'results.json').write_text(json.dumps(results,indent=2)+'\n')
for i,(w,h) in enumerate(states):
    a,b=(Image.open(q/label/f'{i}-{w}x{h}.png') for label in ('reference','candidate'))
    d=ImageChops.difference(a,b)
    assert not d.getbbox(), (w,h,d.getbbox(),d.getextrema(),q)
print(f'PASS: {len(states)} pixel-identical wallpaper states (opaque and alpha detail, odd crop, portrait, native 4K, resize from the previous source)', flush=True)
