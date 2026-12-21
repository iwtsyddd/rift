"""Exercise the actual nested output and seat. No host routing or compositor IPC."""
from PIL import Image


def check_workspaces(ctx, chord, key, send_to):
    fixture, feed, read, wait = (ctx[k] for k in ('fixture','feed','read','wait'))
    snap, move, click = (ctx[k] for k in ('snap','move','click'))
    wrapper=ctx['wrapper']()
    x,y=wrapper['at']; w,h=wrapper['size']
    red,blue,purple=(255,0,0),(0,0,255),(255,0,255)
    an,bn='ws-red','ws-blue'
    log=lambda n: read(n+'.out')

    def visible(tag, *expected):
        def match():
            with Image.open(snap('workspace-'+tag)) as im:
                crop=im.convert('RGB').crop((x,y,x+w,y+h))
            counts={color:n for n,color in crop.getcolors(w*h)}
            return {c for c in (red,blue,purple) if counts.get(c,0)>100} == set(expected)
        wait(match)

    def recipient(who):
        before={n:len(log(n)) for n in (an,bn)}
        key(45)
        if who:
            wait(lambda:'KEY 45 0' in log(who)[before[who]:])
        for n in (an,bn):
            events=log(n)[before[n]:]
            assert events.count('KEY 45 1') == events.count('KEY 45 0') == int(n==who),(n,events)

    a=fixture(an,'ffff0000'); wait(lambda:'KENTER' in log(an))
    b=fixture(bn,'ff0000ff'); wait(lambda:'KENTER' in log(bn))
    visible('both',red,blue)
    left,right=(x+w//4,y+h//2),(x+3*w//4,y+h//2)
    move(*left); recipient(an)
    click(1); chord(3); visible('button-blocks-switch',red,blue)
    move(*right); recipient(an); click(0)
    # A client owns both keyboard and pointer during an explicit popup grab.
    move(*left); click(1); feed(a,'grab'); wait(lambda:'COMMIT menu' in log(an)); click(0)
    off=len(log(an)); chord(3); wait(lambda:'KEY 3 0' in log(an)[off:])
    visible('popup-grab',red,blue,purple)
    move(*right); click(1); click(0); wait(lambda:'POPUP_DONE' in log(an))
    # Like a real toolkit, release the dismissed popup's role and surface.
    feed(a,'dismiss'); wait(lambda:'DISMISSED' in log(an))
    # The first click dismisses, the second may select the other window.
    click(1); click(0); recipient(bn)

    chord(50); chord(33)  # maximize under fullscreen
    feed(b,'menu'); wait(lambda:'COMMIT menu' in log(bn))
    visible('exclusive',blue,purple)
    chord(3); visible('empty'); recipient(None)
    chord(2); visible('restored',blue,purple); recipient(bn)
    chord(33); wait(lambda:'max=1 full=0 active=1' in log(bn).split('MODE ')[-1])
    send_to(3); visible('sent',red); recipient(an)
    # A modal launcher must not allow a workspace dispatch.
    chord(57); chord(3); key(1); recipient(an)
    feed(b,'pause'); feed(b,'unmap'); wait(lambda:'UNMAP' in log(bn))
    visible('hidden-unmap',red)
    feed(b,'remap'); wait(lambda:'REMAP' in log(bn)); feed(b,'resume')
    visible('hidden-remap',red); recipient(an)
    chord(3); visible('right-workspace',blue); recipient(bn)
    chord(2); feed(b,'quit'); assert b.wait(4)==0
    visible('hidden-destroy',red); chord(3); visible('empty-after-destroy')
    chord(2); recipient(an); feed(a,'quit'); assert a.wait(4)==0
    print('workspaces: full output pixels, input, grabs, send, focus, hidden lifetimes PASS',flush=True)
