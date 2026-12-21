"""Opt-in live panel acceptance via the private parent in smoke.py."""
import subprocess as sp
from PIL import Image, ImageChops


def setup_widgets(cfg, env):
    env['RIFT_TRUST_PYTHON_WIDGETS'] = '1'
    adapters = cfg / 'widgets'
    adapters.mkdir()
    data = cfg / 'value'
    data.write_text('PY-A')
    (adapters / 'demo.py').write_text(f'from pathlib import Path\nprint(Path({str(data)!r}).read_text())\n')
    (cfg / 'widgets.lua').write_text("""
        return {{icon='wifi',state='off'}, {icon='bluetooth',state='on'},
                {text='LUA'..(7*10)}, {python='demo.py',every=5}}
    """)


def check_widgets(ctx):
    x, y = ctx['wrapper']()['at']
    w, _ = ctx['wrapper']()['size']
    region = (w//2, 0, w, 28)
    for expected in ('PY-A', 'PY-B'):
        if expected == 'PY-B':
            ctx['themefile'].with_name('value').write_text(expected)
        ref = ctx['tmp'] / (expected + '.ppm')
        sp.run([ctx['D']/'rift-widgets-test', ref, str(w), expected], check=True)
        with Image.open(ref) as im:
            right = im.convert('RGB').crop(region)

        def matches():
            with Image.open(ctx['snap']('widgets-'+expected)) as shot:
                actual = shot.convert('RGB').crop((x, y, x+w, y+28)).crop(region)
            return not ImageChops.difference(actual, right).getbbox()

        # 5s poll cadence is deliberately slower than the ordinary input checks.
        import time
        until = time.monotonic() + 10
        while not matches():
            assert time.monotonic() < until, expected
            time.sleep(.12)
        print('presented exact Wi-Fi + Bluetooth + Lua + async Python', expected, flush=True)
