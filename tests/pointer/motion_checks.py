"""Measure actual nested screen geometry, not the timeline implementation."""
import io
import re
import subprocess as sp
import time
from PIL import Image


def check_motion(ctx, chord):
    f, fixture, feed, marker, wait = (ctx[k] for k in ('themefile','fixture','feed','marker','wait'))
    x,y = ctx['wrapper']()['at']
    w,h = ctx['wrapper']()['size']
    def set_motion(mode, opening=1000, layout=1000):
        f.write_text(f'return {{open_mode="{mode}",open_duration_ms={opening},layout_duration_ms={layout},border_width=0,animations={{close="none"}}}}')
        chord(19)

    def stripe(dx=0, dy=h//2, width=w):
        raw = sp.check_output(['grim','-t','ppm','-g',f'{x+dx},{y+dy} {width}x1','-'],
                              env=ctx['pe'],timeout=3)
        return list(Image.open(io.BytesIO(raw)).getdata())

    red, green, blue = (220,42,20),(32,172,112),(52,72,218)
    def span(col, row=None):
        row = stripe() if row is None else row
        a = [i for i,p in enumerate(row) if p == col]
        return (a[0],a[-1]+1) if a else None

    def once_between(col, low, high):
        return wait(lambda: pair if (pair:=span(col)) and low < pair[1]-pair[0] < high else None)

    ctx['move'](1,1)
    set_motion('scale')
    a = fixture('motion-a','ffdc2a14'); marker('motion-a','COMMIT root')
    first = once_between(red, w//2, w-8)
    assert abs(first[0]+first[1]-w) <= 2, first
    wait(lambda: span(red) == (4,w-4))
    # A withholds its resized buffer; verify under scaling and after a grow.
    feed(a,'pause'); marker('motion-a','PAUSE')
    b = fixture('motion-b','ff20ac70'); marker('motion-b','COMMIT root')
    left_final, right_start = w//2-5, w//2+5
    def in_flight():
        row = stripe()
        ra, rb = span(red,row), span(green,row)
        if not ra or not rb or ra[1] == left_final or rb[0] == right_start: return None
        return ra, rb
    left, right = wait(in_flight)
    assert left[0] == 4 and right[0] > right_start and right[1] < w-4, (left,right)
    assert abs(right[0]+right[1] - (right_start+w-4)) <= 2, right
    # A pointer in B's center must report B's center in surface coordinates
    # even while B is substantially smaller than its configured extent.
    ctx['move'](x+(right_start+w-4)//2,y+(32+h-4)//2)
    marker('motion-b','ENTER root')
    enter = re.search(r'ENTER root ([-.\d]+) ([-.\d]+)',ctx['read']('motion-b.out'))
    assert enter and abs(float(enter[1]) - (w-4-right_start)/2) <= 3, enter
    ctx['click'](1); ctx['click'](0)
    marker('motion-b','BTN 272 0')
    ctx['move'](1,1)
    wait(lambda: span(red)==(4,left_final) and span(green)==(right_start,w-4))
    # Adopt the actual small buffer, then stall A's larger buffer after B closes.
    feed(a,'resume'); marker('motion-a',f'COMMIT root {left_final-4}x{h-36}')
    feed(a,'pause'); wait(lambda: ctx['read']('motion-a.out').count('PAUSE') >= 2)
    feed(b,'quit'); assert b.wait(3)==0
    wait(lambda: span(green) is None)
    # The tile expands, but a client withholding the new buffer must not:
    # its old pixels retain native scale throughout and after the animation.
    for _ in range(5):
        assert span(red) == (4,left_final)
        time.sleep(.21)
    feed(a,'resume')
    wait(lambda: span(red)==(4,w-4))
    # Unmap/remap the same surface, then reverse direction again during motion.
    c = fixture('motion-c','ff3448da'); marker('motion-c','COMMIT root')
    once_between(blue, (w-4-right_start)//2, w-4-right_start)
    feed(c,'unmap'); marker('motion-c','UNMAP')
    wait(lambda: span(blue) is None)
    feed(c,'remap'); marker('motion-c','REMAP')
    once_between(blue, 10, w-4-right_start)
    feed(c,'quit'); assert c.wait(3)==0
    wait(lambda: span(red)==(4,w-4) and span(blue) is None)
    set_motion('fade-scale',0,0)
    d = fixture('motion-immediate','ff20ac70'); marker('motion-immediate','COMMIT root')
    def immediate():
        row = stripe()
        return row if row[w*3//4] not in [red,(0,0,0)] else None
    row = wait(immediate)
    assert span(red,row)==(4,left_final) and span(green,row)==(right_start,w-4)
    for client in (d,a):
        feed(client,'quit'); assert client.wait(3)==0
    wait(lambda: span(red) is None and span(green) is None)
    assert set(re.findall(r'ACK root \d+ (\d+x\d+)',ctx['read']('motion-a.out'))) == {
        f'{w-8}x{h-36}',f'{left_final-4}x{h-36}'} # no configure for intermediate sizes
    f.write_text('return {}'); chord(19)
    print('motion:', first, '-> full; split intermediate', left, right, 'grow held native until commit',
          '; live input, stalled buffer, unmap/remap/reverse, disabled/reload PASS',flush=True)

    from custom_motion_checks import check_custom_motion
    check_custom_motion(ctx,chord)
    # The optional EGL renderer test target exists only when built with GLSL.
    if (ctx['D']/'rift-effect-test').exists():
        from effect_checks import check_effect
        check_effect(ctx,chord)
    else:
        from effect_checks import check_no_effect
        check_no_effect(ctx,chord)
