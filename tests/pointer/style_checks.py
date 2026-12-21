"""Live Eidos style checks against the disposable Rift window."""
import io
import re
import subprocess as sp
import time
from pathlib import Path

from PIL import Image, ImageChops


def check_styles(ctx, chord, key):
    wait, read, snap, marker, fixture, feed = (
        ctx[k] for k in ('wait', 'read', 'snap', 'marker', 'fixture', 'feed'))
    move, click = (ctx[k] for k in ('move', 'click'))
    legacy = ctx['themefile']
    theme = legacy.with_name('style.lua')
    assert not theme.exists()
    presets = Path(__file__).resolve().parents[2] / 'themes'
    x, y = ctx['wrapper']()['at']
    w, h = ctx['wrapper']()['size']
    assert w >= 640 and h >= 400, (w, h)  # established smoke test reference size

    def capture(tag):
        with Image.open(snap(tag)) as shot:
            return shot.convert('RGB').crop((x, y, x + w, y + h))

    def pixel(dx, dy):
        raw = sp.check_output(['grim', '-t', 'ppm', '-g', f'{x + dx},{y + dy} 1x1', '-'],
                              env=ctx['pe'], timeout=3)
        return Image.open(io.BytesIO(raw)).getpixel((0, 0))

    def apply(preset):
        off = len(read('rift.err'))
        theme.write_bytes((presets / preset).read_bytes())
        chord(19)
        assert 'Eidos theme unchanged:' not in read('rift.err')[off:]

    probe = fixture('eidos-style-client', 'ff24a070')
    marker('eidos-style-client', 'COMMIT root')
    color = (36, 160, 112)

    def events(): return read('eidos-style-client.out')

    def blocked_at(dx, dy):
        move(x + dx, y + dy)
        start = len(events())
        click(1)
        click(0)
        assert not re.search(r'^BTN ', events()[start:], re.M), events()[start:]

    def hit_at(dx, dy):
        move(x + dx, y + dy)
        start = len(events())
        click(1)
        click(0)
        wait(lambda: 'BTN 272 0' in events()[start:])
        assert 'BTN 272 1' in events()[start:]

    move(1, 1)
    apply('style.lua')
    wait(lambda: pixel(w - 100, 10) == (23, 26, 33) and pixel(40, h - 24) == color)
    blocked_at(40, 24)
    hit_at(40, h - 24)
    move(1, 1)
    graphite = capture('style-graphite-closed')
    chord(57)
    graph_open = capture('style-graphite-open')
    graph_box = ImageChops.difference(graphite, graph_open).getbbox()
    gx, gy = (w - 480)//2, (h - 28 - 234)//2 + 28
    assert graph_box == (gx, gy, gx + 480, gy + 234), graph_box
    graph_open.save(ctx['tmp'] / 'rift-graphite-launcher.png')
    key(1)

    apply('ember.lua')
    wait(lambda: pixel(40, 24) == color and pixel(40, h - 24) == (43, 23, 27))
    assert pixel(40, h - 44) == (43, 23, 27)
    assert pixel(40, h - 45) != (43, 23, 27)
    hit_at(40, 24)
    blocked_at(40, h - 24)
    move(1, 1)
    ember = capture('style-ember-closed')
    chord(57)
    wait(lambda: pixel(w//2, 24) == (234, 162, 111))
    ember_open = capture('style-ember-open')
    ember_box = ImageChops.difference(ember, ember_open).getbbox()
    lx, ly = (w - 580)//2, 24
    rx, ry = lx + 580, ly + 294
    assert ember_box == (lx, ly, rx, ry), ember_box
    assert ember_open.getpixel((lx, ly)) == ember.getpixel((lx, ly)), ember_box
    ember_open.save(ctx['tmp'] / 'rift-ember-launcher.png')

    # A launcher is modal even at transparent corners and outside its bounds.
    start = len(events())
    blocked_at((lx + rx)//2, (ly + ry)//2)
    blocked_at(40, 24)
    blocked_at(lx, ly)
    key(32); key(14)
    move(1, 1)

    # Validation is atomic across panel and launcher. Then reload another
    # preset without a restart or dismissing the modal (the unchanged query
    # and selection are part of the screenshot, not style configuration).
    off = len(read('rift.err'))
    theme.write_text('return {edge="top",background="#ff00ff",launcher={item_radiuz=99}}')
    chord(19)
    wait(lambda: 'Eidos theme unchanged:' in read('rift.err')[off:])
    assert not ImageChops.difference(ember_open, capture('style-ember-kept')).getbbox()
    apply('style.lua')
    assert not ImageChops.difference(graph_open, capture('style-graphite-live')).getbbox()
    key(1)
    assert not re.search(r'^(BTN|KEY) ', events()[start:], re.M), events()[start:]
    start = len(events())
    key(45)
    wait(lambda: 'KEY 45 0' in events()[start:])

    # The longest fade gives the external screenshooter time to read at
    # least two distinct intermediate values, not just the final frame.
    theme.write_text('return {launcher={duration_ms=1000,ease="linear",border="#ff2211"}}')
    chord(19)
    wait(lambda: pixel(w//2, gy) == color)
    chord(57)
    start = time.monotonic()
    levels = []
    while time.monotonic() - start < 2:
        red = pixel(w//2, gy)[0]
        levels.append(red)
        if red == 255:
            break
        time.sleep(.025)
    assert levels[-1] == 255 and len({v for v in levels if color[0] < v < 255}) >= 2, levels
    assert levels == sorted(levels), levels
    key(1)
    wait(lambda: pixel(w//2, gy) == color)

    assert all(p.is_socket() for p in (ctx['child'], ctx['parent'])) and probe.poll() is None
    feed(probe, 'quit')
    assert probe.wait(3) == 0
    theme.unlink()  # fall back to the original theme.lua on the next reload
    legacy.write_text('return {}')
    chord(19)
    wait(lambda: pixel(w - 100, 10) == (23, 26, 33))
    print('style: two presented presets, modal clicks/keys, bottom reserve, invalid rollback, '
          'linear fade samples', levels, 'PASS', flush=True)
