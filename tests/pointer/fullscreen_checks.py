"""Private nested protocol, pixels, input routing and output presentation."""
import re
import time

from PIL import Image, ImageChops


def check_fullscreen(ctx, chord, key):
    move, click, wait, read, feed = (ctx[k] for k in ('move', 'click', 'wait', 'read', 'feed'))
    snap, fixture, wrapper, strip = (ctx[k] for k in ('snap', 'fixture', 'wrapper', 'check_strip'))
    themefile = ctx['themefile']
    x, y = wrapper()['at']
    w, h = wrapper()['size']
    red, green = (219, 44, 31), (34, 178, 98)
    an, bn, cn = 'full-a', 'full-b', 'full-c'

    def log(name):
        return read(name + '.out')

    def after(name, start, pattern):
        return wait(lambda: re.search(pattern, log(name)[start:], re.M))

    def status(name, start, full, active, dimensions=r'\d+x\d+'):
        return after(name, start, rf'^TOP {dimensions} fullscreen={full} active={active}$')

    # Match the wrapper's actual output wl_surface; cursor surfaces don't
    # count, nor do callback-only commits, requests from clients or grim.
    parent_xdg = wait(lambda: re.search(r'get_xdg_surface\([^,]+, wl_surface[#@](\d+)\)', read('rift.err')))
    attach = re.compile(rf'wl_surface[#@]{parent_xdg[1]}\.attach\(wl_buffer[#@]\d+,')

    def presents():
        return len(attach.findall(read('rift.err')))

    def idle(where):
        move(1, 1)
        time.sleep(.45)
        start = presents()
        assert start > 0, 'not observing the output wl_surface'
        time.sleep(1.0)
        end = presents()
        assert end == start, (where, 'buffer attaches while idle', end-start)
        print(f'{where}: 0 new parent buffer attaches in 1.0 s', flush=True)

    def solid(tag, color):
        box = Image.open(snap(tag)).convert('RGB').crop((x, y, x+w, y+h))
        return not ImageChops.difference(box, Image.new('RGB', box.size, color)).getbbox()

    def full_hit(px, py, who):
        start = {n: len(log(n)) for n in (an, bn, cn)}
        move(px, py)
        click(1)
        click(0)
        after(who, start[who], r'^BTN 272 0$')
        assert not any('BTN' in log(n)[off:] for n, off in start.items() if n != who)

    def check_key(name):
        start = {n: len(log(n)) for n in (an, bn, cn)}
        key(45)
        for k in (1, 0):
            after(name, start[name], rf'^KEY 45 {k}$')
        assert not any('KEY 45 ' in log(n)[off:] for n, off in start.items() if n != name)

    idle('empty nested output')
    a = fixture(an, 'ffdb2c1f', 'fullscreen')
    first = after(an, 0, r'^TOP .*$')
    assert first[0].startswith(f'TOP {w}x{h} fullscreen=1 '), first[0]
    status(an, 0, 1, 1, f'{w}x{h}')
    wait(lambda: solid('fullscreen-initial', red))
    b = fixture(bn, 'ff22b262', 'fullscreen')
    status(bn, 0, 0, 0)
    after(bn, 0, r'^COMMIT root')
    start = len(log(bn))
    feed(b, 'full')
    status(bn, start, 0, 0)
    assert 'fullscreen=1' not in log(bn)
    check_key(an)
    assert solid('fullscreen-occludes-other', red)
    # This is inside the top Eidos strip and a rounded-away tiled corner.
    full_hit(x+2, y+2, an)

    # Move the panel edge while hidden. The new strip remains available to
    # the fullscreen client until fullscreen actually exits.
    themefile.write_text('return {edge="bottom",height=36,background="#14465aff",foreground="#ffda8b",'
                         'open_duration_ms=0,layout_duration_ms=0}')
    chord(19)
    full_hit(x+w-3, y+h-3, an)
    idle('fullscreen static client')

    assert ctx['ctl']('eval', 'hl.config({general={gaps_out=36}})') == 'ok'
    wait(lambda: wrapper()['size'][0] < w)
    nw, nh = wrapper()['size']
    status(an, 0, 1, 1, f'{nw}x{nh}')
    assert ctx['ctl']('eval', 'hl.config({general={gaps_out=20}})') == 'ok'
    wait(lambda: tuple(wrapper()['size']) == (w, h))
    wait(lambda: solid('fullscreen-resize-restored', red))

    start = len(log(an))
    feed(a, 'normal')
    status(an, start, 0, 1)
    strip('fullscreen-panel-restored-bottom', 2, True, 36, '14465aff', 'ffda8bff')
    start = {n: len(log(n)) for n in (an, bn)}
    move(x+w//3, y+h-12)
    click(1)
    click(0)
    assert not any('BTN ' in log(n)[off:] for n, off in start.items())
    check_key(an)

    # Explicitly cycling focus restores both tiles and activates the next client.
    start = len(log(an))
    chord(33)  # F
    status(an, start, 1, 1, f'{w}x{h}')
    move(1, 1)
    wait(lambda: solid('fullscreen-mod-f', red))
    start = len(log(an))
    chord(36)  # J
    status(an, start, 0, 0)
    check_key(bn)
    idle('two static tiled clients')

    start = len(log(bn))
    feed(b, 'full')
    status(bn, start, 1, 1, f'{w}x{h}')
    feed(b, 'unmap')
    after(bn, start, r'^UNMAP$')
    check_key(an)
    strip('fullscreen-panel-restored-unmap', 1, True, 36, '14465aff', 'ffda8bff')
    start = len(log(bn))
    feed(b, 'remap')
    status(bn, start, 0, 1)
    check_key(bn)
    start = len(log(bn))
    chord(33)
    status(bn, start, 1, 1, f'{w}x{h}')

    c = fixture(cn, 'ff274ec6')
    status(cn, 0, 0, 0)
    after(cn, 0, r'^COMMIT root')
    wait(lambda: solid('fullscreen-new-map-hidden', green))
    check_key(bn)
    chord(16)  # Q: close the fullscreen owner
    assert b.wait(4) == 0
    check_key(cn)  # successor of B
    strip('fullscreen-panel-restored-close', 2, True, 36, '14465aff', 'ffda8bff')
    for client in (a, c):
        feed(client, 'quit')
        assert client.wait(4) == 0
    # A client is allowed to ignore the offered dimensions. Center its native
    # buffer on black, and never route clicks in the letterbox to that client.
    small_name = 'full-small'
    small_color = (151, 92, 48)
    small = fixture(small_name, 'ff975c30', 'small')
    after(small_name, 0, r'^COMMIT root 80x50$')
    status(small_name, 0, 0, 1)
    feed(small, 'full')
    status(small_name, 0, 1, 1, f'{w}x{h}')
    move(1, 1)

    def letterbox():
        actual = Image.open(snap('fullscreen-letterbox')).convert('RGB').crop((x, y, x+w, y+h))
        expected = Image.new('RGB', actual.size, (0, 0, 0))
        left, top = (w-80)//2, (h-50)//2
        expected.paste(small_color, (left, top, left+80, top+50))
        return not ImageChops.difference(actual, expected).getbbox()

    wait(letterbox)
    start = len(log(small_name))
    move(x+5, y+5)
    click(1)
    click(0)
    assert 'BTN ' not in log(small_name)[start:]
    move(x+(w-80)//2+2, y+(h-50)//2+2)
    click(1)
    click(0)
    after(small_name, start, r'^ENTER root 2\.0 2\.0$')
    after(small_name, start, r'^BTN 272 0$')
    feed(small, 'quit')
    assert small.wait(4) == 0
    themefile.write_text('return {}')
    chord(19)
    strip('fullscreen-panel-restored-top', 0)
    print('xdg fullscreen: first configure, on demand, edges, click-through, resize, focus and lifecycle PASS',
          flush=True)


def check_kitty_fullscreen(ctx, chord):
    x, y = ctx['wrapper']()['at']
    w, h = ctx['wrapper']()['size']
    bg = (57, 76, 68)  # The real Kitty B from seat_checks.
    ctx['move'](1, 1)

    def reaches_corners(tag):
        im = Image.open(ctx['snap'](tag)).convert('RGB')
        return all(im.getpixel((px, py)) == bg for px, py in [(x, y), (x+w-1, y+h-1)])

    chord(33)
    ctx['wait'](lambda: reaches_corners('kitty-fullscreen'))
    chord(33)
    ctx['wait'](lambda: not reaches_corners('kitty-fullscreen-restored'))
    ctx['check_strip']('kitty-fullscreen-panel-restored', 1)
    print('real kitty Mod+F enters and exits fullscreen PASS', flush=True)
