"""Use only the virtual keyboard and a kitty on smoke.py's private nested seat."""
def check_launcher_tools(ctx, chord, key, mods, send, record):
    import re
    import shutil
    import time
    from pathlib import Path
    from PIL import Image, ImageChops
    wait, snap, wrapper = (ctx[k] for k in ('wait','snap','wrapper'))
    def capture(tag):
        target = snap(tag)
        window = wrapper()
        x,y = window['at']
        w,h = window['size']
        with Image.open(target) as source:
            pic=source.convert('RGB').crop((x,y,x+w,y+h))
            pic.save(target.with_name('rift-'+target.name))
            return pic
    expected = list(record('term-b'))
    def paste(want):
        # kitty's own Ctrl+Shift+V requests text from Rift's wl_data_device.
        # Nothing gets typed automatically; the paste gesture is a separate action.
        send(29,1); send(42,1); mods(5); key(47)
        send(42,0); send(29,0); mods(0); key(28)
        expected.append(want)
        wait(lambda: record('term-b') == expected)
    chord(66)
    key(13); key(4); key(53); key(3)  # =3/2
    capture('launcher-calculator')
    key(28); paste('1.5')
    chord(66)
    send(42,1); mods(1); key(39); send(42,0); mods(0)  # :
    capture('launcher-emoji-browse')
    for code in (17,30,47,18): key(code)  # wave
    capture('launcher-emoji')
    key(28); paste('👋')
    # A non-result does not seize the clipboard or accidentally launch an app.
    chord(66)
    key(13); key(3); key(53); key(11)  # =2/0
    key(28); key(1); paste('👋')
    print('launcher: real nested kitty pasted 1.5 then 👋; divide-by-zero preserved selection PASS',flush=True)

    def colon():
        send(42,1); mods(1); key(39); send(42,0); mods(0)

    # Close the focused client while the palette is still up. Jump keys
    # belong to the palette; Enter copies, then the surviving kitty can paste.
    probe=ctx['fixture']('launcher-vanishing-client','ff24a070')
    ctx['marker']('launcher-vanishing-client','COMMIT root')
    chord(66); colon(); key(109); key(108); key(103)
    ctx['feed'](probe,'quit')
    assert probe.wait(4)==0
    key(107); key(28); paste('🏳️‍🌈')
    chord(66); colon(); key(107); key(102); key(28); paste('😀')
    chord(66); colon(); key(109); key(28); paste('🔥')  # default launcher shows five rows
    chord(66); colon(); key(109); key(104); key(28); paste('😀')

    # Both shipped Lua presets: constrain only the launcher width to exercise
    # its narrow layout. A changed last digit in a long, unmatched query must
    # change the input pixels; results and footer remain byte-identical.
    themes=Path(__file__).resolve().parents[2]/'themes'
    private=ctx['themefile']
    old=private.read_bytes()
    shutil.copytree(themes/'effects',private.parent/'effects',dirs_exist_ok=True)
    for name in ('kiln','meniscus'):
        preset=(themes/(name+'.lua')).read_text()
        narrow,n=re.subn(r'(launcher=\{\s*width=)\d+',r'\g<1>224',preset)
        assert n==1
        private.write_text(narrow)
        off=len(ctx['read']('rift.err')); chord(19)
        assert 'Eidos theme unchanged:' not in ctx['read']('rift.err')[off:]
        chord(66)
        for _ in range(18): key(17)  # w
        key(2)
        time.sleep(.15)
        first=capture(name+'-narrow-1')
        key(14); key(3)
        second=capture(name+'-narrow-2')
        x=(first.width-224)//2
        y=40+22 if name=='kiln' else first.height-36-16-302
        # The background outside the shell can legitimately redraw (clock,
        # terminal caret). Only compare the narrow launcher, excluding those.
        shell=(x,y,x+224,y+(316 if name=='kiln' else 302))
        changed=ImageChops.difference(first.crop(shell),second.crop(shell)).getbbox()
        assert changed and 0<changed[1]<64 and changed[2]-changed[0]<32 and changed[3]<64, (name,changed)
        key(1)
    private.write_bytes(old); chord(19)
    print('launcher: real kitty received first/last emoji and forward/back page; focus restored '
          'after client close; narrow Kiln and Meniscus show the typed tail PASS',flush=True)
