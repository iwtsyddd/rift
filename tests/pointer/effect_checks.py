"""Opt-in shader pixel checks; caller must own the verified private parent."""
from PIL import Image


def check_effect(ctx, chord):
    theme = ctx['themefile']
    effect = theme.with_name('pixel-test.frag')
    fixture, feed, marker, wait = (ctx[k] for k in ('fixture', 'feed', 'marker', 'wait'))
    x, y = ctx['wrapper']()['at']
    w, h = ctx['wrapper']()['size']
    assert ctx['parent'].parent == ctx['tmp'] and ctx['parent'] != ctx['hostsocket']
    ctx['move'](1, 1)
    original, blue, green = (220, 42, 20), (0, 0, 255), (0, 255, 0)
    theme.write_text('return {open_duration_ms=0,layout_duration_ms=0}')
    chord(19)
    client = fixture('effect-client', 'ffdc2a14')
    marker('effect-client', 'COMMIT root')

    def pixels(tag):
        img = Image.open(ctx['snap'](tag)).convert('RGB')
        points = [(w//3, h//3), (w//3, 3*h//4), (4, h//2), (4, 32)]
        return tuple(img.getpixel((x+px, y+py)) for px, py in points)

    off = (original, original, (135, 171, 214), (0, 0, 0))
    on = (blue, green, off[2], off[3])
    wait(lambda: pixels('effect-disabled') == off)
    effect.write_text('vec4 rift_effect(vec2 p) { return p.y < 0.5 ? '
                      'vec4(0.0,0.0,1.0,1.0) : vec4(0.0,1.0,0.0,1.0); }')
    theme.write_text('return {open_duration_ms=0,layout_duration_ms=0,effect="pixel-test.frag"}')
    chord(19)
    wait(lambda: pixels('effect-enabled') == on)
    feed(client, 'full')
    wait(lambda: pixels('effect-fullscreen') == (original,) * 4)
    feed(client, 'normal')
    wait(lambda: pixels('effect-restored') == on)
    effect.write_text('broken GLSL')
    chord(19)
    assert pixels('effect-invalid-retained') == on
    theme.write_text('return {open_duration_ms=0,layout_duration_ms=0}')
    chord(19)
    wait(lambda: pixels('effect-removed') == off)
    feed(client, 'quit')
    assert client.wait(3) == 0
    wait(lambda: pixels('effect-client-closed') == ((0, 0, 0),) * 4)
    # Keep the window opaque and stationary so a color change can only
    # come from selection of a different pre-baked flipbook frame.
    effect.write_text('// rift: flipbook\nvec4 rift_effect(vec2 p) { '
                      'return rift_phase < 0.5 ? vec4(0.0,0.0,1.0,1.0) : '
                      'vec4(0.0,1.0,0.0,1.0); }')
    theme.write_text('return {animations={open={duration_ms=1400,keyframes={{at=0},{at=1,ease="linear"}}}},'
                     'effect="pixel-test.frag"}')
    chord(19)
    animated = fixture('effect-animated', 'ffdc2a14')
    marker('effect-animated', 'COMMIT root')
    wait(lambda: pixels('effect-frame-motion')[0] == blue)
    wait(lambda: pixels('effect-frame-idle')[0] == green)
    feed(animated, 'quit')
    assert animated.wait(3) == 0
    theme.write_text('return {}')
    chord(19)
    print('GLSL: presented orientation, clipping, fullscreen bypass, invalid reload rollback and event phases PASS', flush=True)
