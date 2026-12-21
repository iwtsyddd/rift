"""Use only the virtual keyboard and a kitty on smoke.py's private nested seat."""
def check_launcher_tools(chord, key, mods, send, record, wait, snap, wrapper):
    from PIL import Image
    def capture(tag):
        target = snap(tag)
        window = wrapper()
        x,y = window['at']
        w,h = window['size']
        with Image.open(target) as source:
            source.crop((x,y,x+w,y+h)).save(target.with_name('rift-'+target.name))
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
