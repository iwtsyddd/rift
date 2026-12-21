"""Public keyboard/config and XDG states must describe the same visible geometry."""
import re
from PIL import Image, ImageChops


def check_maximize(ctx, chord, key):
    wait, read, feed, fixture, move = (ctx[k] for k in ('wait','read','feed','fixture','move'))
    w,h = ctx['wrapper']()['size']
    x,y = ctx['wrapper']()['at']
    keys = ctx['keysfile']
    old_keys = keys.read_text()
    an,bn = 'max-a','max-b'
    def log(n): return read(n+'.out')
    def mode(n, offset, maxed, full, active, size=r'\d+x\d+'):
        return wait(lambda: re.search(rf'^MODE {size} max={maxed} full={full} active={active}$', log(n)[offset:], re.M))
    def act(n, fn, maxed, full, size=r'\d+x\d+'):
        mark = len(log(n))
        fn()
        return mode(n, mark, maxed, full, 1, size)
    max_size = f'{w}x{h-28}'
    full_size = f'{w}x{h}'
    red = (211,39,30)
    def red_area(top):
        im = Image.open(ctx['snap']('maximize-work-area')).convert('RGB').crop((x,y+top,x+w,y+h))
        return not ImageChops.difference(im,Image.new('RGB',im.size,red)).getbbox()

    a = fixture(an,'ffd3271e','maximized')
    assert re.search(rf'^MODE {max_size} max=1 full=0 active=0$', mode(an,0,1,0,0)[0])
    mode(an,0,1,0,1,max_size)
    # Explicit maximize on a mapped client holds its exclusive mode. A pre-map
    # restore alone instead yields to the next normal tile (native-seat test).
    act(an,lambda:feed(a,'maximize'),1,0,max_size)
    b = fixture(bn,'ff22b269','maximized')
    mode(bn,0,0,0,0)
    wait(lambda:'COMMIT root' in log(bn))
    offset = len(log(bn))
    feed(b,'maximize')
    mode(bn,offset,0,0,0)
    move(1,1)
    wait(lambda: red_area(28))
    ctx['check_strip']('max-top-panel',2)
    offset = len(log(an))
    move(x+8,y+7); ctx['click'](1); ctx['click'](0)
    key(45)
    wait(lambda:'KEY 45 0' in log(an)[offset:])
    assert 'BTN ' not in log(an)[offset:]
    move(1,1)

    act(an,lambda:chord(33),0,1,full_size)         # M -> F
    wait(lambda:red_area(0))
    act(an,lambda:chord(33),1,0,max_size)           # F -> M
    tile = act(an,lambda:chord(50),0,0)             # M -> tiled
    tiled_size = re.search(r'MODE (\d+x\d+)',tile[0])[1]
    assert int(tiled_size.split('x')[0]) < w
    act(an,lambda:chord(33),0,1,full_size)
    act(an,lambda:chord(50),1,0,max_size)           # Direct F -> M
    act(an,lambda:feed(a,'unmaximize'),0,0,tiled_size)
    act(an,lambda:feed(a,'maximize'),1,0,max_size)
    act(an,lambda:feed(a,'full'),0,1,full_size)
    act(an,lambda:feed(a,'unmaximize'),0,1,full_size)  # Only the restoration mode changes
    act(an,lambda:feed(a,'normal'),0,0,tiled_size)

    keys.write_text('toggle_maximize = Mod+F9, Mod+F10\n')
    chord(19)
    act(an,lambda:chord(67),1,0,max_size)
    act(an,lambda:chord(68),0,0,tiled_size)
    act(an,lambda:chord(68),1,0,max_size)
    offset = len(log(bn))
    chord(36)                                        # Select another client leaves M
    mode(bn,offset,0,0,1)
    act(bn,lambda:chord(67),1,0,max_size)
    offset = len(log(an))
    chord(16); assert b.wait(4) == 0                 # Q still closes independently
    mode(an,offset,0,0,1)
    feed(a,'quit'); assert a.wait(4) == 0
    keys.write_text('')  # Restore defaults before restoring an intentionally invalid fixture file.
    chord(19)
    keys.write_text(old_keys)
    print('maximize: XDG initial + request/deny, exact panel/pixels/input, fullscreen restore, bindings/close PASS',flush=True)

def check_kitty_maximized(ctx, chord):
    x,y = ctx['wrapper']()['at']
    w,h = ctx['wrapper']()['size']
    def fills_edges(tag):
        img = Image.open(ctx['snap'](tag)).convert('RGB')
        return all(img.getpixel((px,py)) == (57,76,68)
                   for px,py in ((x+w-1,y+28),(x+w-1,y+h-1),(x,y+h-1)))
    ctx['move'](1,1)
    chord(50)
    ctx['wait'](lambda:fills_edges('kitty-maximized'))
    ctx['check_strip']('kitty-maximized-panel',1)
    chord(50)
    ctx['wait'](lambda:not fills_edges('kitty-maximized-restored'))
    print('real kitty Mod+M work-area edges, panel, and restore PASS',flush=True)
