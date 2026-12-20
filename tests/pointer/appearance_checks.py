"""Private nested output: measure presented pixels, not the easing function."""
from PIL import Image
import io
import subprocess as sp
import time


def check_appearance(ctx, chord):
    theme, fixture, feed, marker = (ctx[k] for k in ('themefile','fixture','feed','marker'))
    x,y = ctx['wrapper']()['at']
    w,h = ctx['wrapper']()['size']
    def pixel(dx, dy):
        raw = sp.check_output(['grim','-t','ppm','-g',f'{x+dx},{y+dy} 1x1','-'],
                              env=ctx['pe'],timeout=3)
        return Image.open(io.BytesIO(raw)).getpixel((0,0))
    def style(width,ms):
        theme.write_text(f'return {{border_width={width},open_duration_ms={ms},open_mode="fade",layout_duration_ms=0,'
                         'border_active="#eeee66",border_inactive="#235678"}')
        chord(19)
    style(3,1000)
    a = fixture('fade-a','ffdc2a14'); marker('fade-a','COMMIT root')
    start = time.monotonic()
    levels = []
    while time.monotonic()-start < 2:
        red = pixel(75,90)[0]
        if red:
            levels.append(red)
            if red == 220: break
    assert levels and levels[-1] == 220 and sum(v not in (0,220) for v in set(levels)) >= 2, levels
    assert levels == sorted(levels), levels
    assert pixel(4,100) == pixel(6,100) == (238,238,102) and pixel(7,100) == (220,42,20)
    # Hot reload changes visible rings but must not replay the settled window.
    style(1,0)
    assert pixel(4,100) == (238,238,102) and pixel(5,100) == (220,42,20)
    before = len(ctx['read']('rift.err'))
    style(9,1000)
    assert 'Eidos theme unchanged:' in ctx['read']('rift.err')[before:]
    b = fixture('fade-b','ff20ac70'); marker('fade-b','COMMIT root')
    # First non-black sample after a disabled map is already the final color.
    pos = (w-35,h//3)
    color = pixel(*pos)
    if color != (32,172,112):
        # The previous frame may still contain full-width A.
        assert color in [(0,0,0),(220,42,20)], color
        color = ctx['wait'](lambda: (p if (p:=pixel(*pos)) not in [(0,0,0),(220,42,20)] else None))
    assert color == (32,172,112), color
    check = lambda: (pixel(4,100),pixel(w-5,100))
    assert check() == ((35,86,120),(238,238,102))
    chord(37)
    assert check() == ((238,238,102),(35,86,120))
    style(0,0)
    assert check() == ((220,42,20),(32,172,112))
    style(3,1000)
    for client in (b,a):
        feed(client,'quit'); assert client.wait(3) == 0
    ctx['wait'](lambda: check() == ((0,0,0),(0,0,0)))
    # Close while an opening is in flight, then check that no ring remains.
    c = fixture('fade-close','ffdc2a14'); marker('fade-close','COMMIT root')
    ctx['wait'](lambda: pixel(4,100) != (0,0,0))
    feed(c,'quit'); assert c.wait(3) == 0
    ctx['wait'](lambda: pixel(4,100) == pixel(75,90) == (0,0,0))
    theme.write_text('return {}'); chord(19)
    print('appearance: presented red samples',levels,
          '; reload/focus, width=0, duration=0, invalid rollback and close damage PASS',flush=True)
