"""Sample actual window pixels while holding keyframes long enough for CI."""
from PIL import Image


def check_custom_motion(ctx, chord):
    f, fixture, feed, marker, wait = (ctx[k] for k in ('themefile','fixture','feed','marker','wait'))
    x, y = ctx['wrapper']()['at']
    w, h = ctx['wrapper']()['size']
    def points(tag, *xs):
        with Image.open(ctx['snap'](tag)) as im:
            return tuple(im.convert('RGB').getpixel((x+px,y+h//2)) for px in xs)
    red, green, black = (220,42,20), (32,172,112), (0,0,0)
    ctx['move'](1,1)
    f.write_text("""return {border_width=0,animations={
      open={duration_ms=850,keyframes={{at=0,opacity=.25},{at=.65,opacity=.25},{at=1}}},
      retile={duration_ms=1000,ease='linear',keyframes={{at=0},{at=.1,progress=.45},{at=.75,progress=.45},{at=1}}},
      focus={duration_ms=700,keyframes={{at=0,opacity=.5},{at=.65,opacity=.5},{at=1}}},
      close={duration_ms=1100,keyframes={{at=0},{at=.1,scale=.65,opacity=.5},{at=.76,scale=.65,opacity=.5},{at=1,opacity=0,scale=.6}}}
    }}""")
    chord(19)
    a=fixture('custom-a','ffdc2a14'); marker('custom-a','COMMIT root')
    # wlroots' Vulkan renderer uses linear-light blending with gamma-2.2 output;
    # Pixman blends the encoded byte channels. Check actual RGB in each space.
    linear=ctx['rift_env'].get('RIFT_RENDERER')=='vulkan'
    def decode(v):
        u=v/255.
        return u**2.2 if linear else u
    def encode(v):
        u=v**(1/2.2) if linear else v
        return round(255*u)
    def matches(c, original, factor, under=black):
        expected=tuple(encode(factor*decode(a)+(1-factor)*decode(b)) for a,b in zip(original,under))
        return all(abs(v-e)<4 for v,e in zip(c,expected))
    wait(lambda: matches(points('custom-open',w//2)[0],red,.25))
    wait(lambda: points('custom-open-done',w//2)==(red,))
    # Keep A's full-size content while testing overlap of the moving clip.
    # An immediately committed smaller buffer correctly leaves no red here.
    feed(a,'pause'); marker('custom-a','PAUSE')
    b=fixture('custom-b','ff20ac70'); marker('custom-b','COMMIT root')
    # A holds ~77.5% of the full tile while B overlaps it. B is only 25%
    # opaque; sample near the right edge of A where both are visible.
    wait(lambda: matches(points('custom-retile',w*7//10)[0],green,.25,red))
    wait(lambda: points('custom-split',w//4,w*3//4)==(red,green))
    feed(a,'resume')
    chord(36)
    wait(lambda: matches(points('custom-focus',w//4)[0],red,.5))
    wait(lambda: points('custom-focus-done',w//4)==(red,))
    feed(b,'quit'); assert b.wait(4)==0
    wait(lambda: points('custom-expand',w*3//4)==(red,))
    feed(a,'quit'); assert a.wait(4)==0
    wait(lambda: matches((px:=points('custom-close',w//2,w//12))[0],red,.5) and px[1]==black)
    wait(lambda: points('custom-close-done',w//2)==(black,))
    f.write_text('return {}'); chord(19)
    print('custom motion: held keyframes sampled on open, retile, focus and close after client exit PASS',flush=True)
