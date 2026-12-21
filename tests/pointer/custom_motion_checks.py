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
    def halfish(c,original,factor):
        return all(abs(v-factor*o)<3 for v,o in zip(c,original))
    wait(lambda: halfish(points('custom-open',w//2)[0],red,.25))
    wait(lambda: points('custom-open-done',w//2)==(red,))
    b=fixture('custom-b','ff20ac70'); marker('custom-b','COMMIT root')
    # A holds ~77.5% of the full tile while B overlaps it. B is only 25%
    # opaque; sample near the right edge of A where both are visible.
    wait(lambda: all(abs(v-e)<4 for v,e in zip(points('custom-retile',w*7//10)[0],(173,75,43))))
    wait(lambda: points('custom-split',w//4,w*3//4)==(red,green))
    chord(36)
    wait(lambda: halfish(points('custom-focus',w//4)[0],red,.5))
    wait(lambda: points('custom-focus-done',w//4)==(red,))
    feed(b,'quit'); assert b.wait(4)==0
    wait(lambda: points('custom-expand',w*3//4)==(red,))
    feed(a,'quit'); assert a.wait(4)==0
    wait(lambda: halfish((px:=points('custom-close',w//2,w//12))[0],red,.5) and px[1]==black)
    wait(lambda: points('custom-close-done',w//2)==(black,))
    f.write_text('return {}'); chord(19)
    print('custom motion: held keyframes sampled on open, retile, focus and close after client exit PASS',flush=True)
