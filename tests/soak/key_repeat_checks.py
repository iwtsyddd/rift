"""Functional checks inside keyboard.py's isolated headless Wayland session."""
from pathlib import Path
import os
import re
import time


def check_repeat(q, home, cfg, down, up, key, chord, wait, log, *, peers=("a", "b"), client_env=None):
    appdir = home / "data/applications"
    appdir.mkdir(parents=True, exist_ok=True)
    # Each harmless fixture records which real launcher result was chosen.
    marker = q / "repeat-choice"
    def app(id_, name):
        (appdir / f"repeat-{id_}.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName={name}\n"
            f"Exec=/usr/bin/touch {marker}-{id_}\n")
    def chosen(id_): return Path(f"{marker}-{id_}")
    app("single", "a single")
    app("letters", "z " + "a" * 60)
    app("single-space", "x single")
    app("spaces", "z x" + " " * 60 + "z")
    app("erased", "jgoal")
    app("tap", "zx")
    for i in range(25): app(f"nav{i:02}", f"n{i:02}-result")
    style = cfg / "style.lua"
    original = style.read_text() if style.exists() else None
    def timing(rate, delay):
        # The private parent explicitly advertises zero; our policy must win.
        off = len(log("a"))
        style.write_text("local s=(function()\n" + (original or "return {}") +
                         f"\nend)(); s.keyboard={{repeat_rate={rate},repeat_delay_ms={delay}}}; return s")
        chord(19)
        wait(lambda: f"REPEAT {rate} {delay}\n" in log("a")[off:], "updated client repeat_info")
    def launch(id_):
        if chosen(id_).exists(): chosen(id_).unlink()
        key(28)
        wait(chosen(id_).exists, f"launcher chose {id_}")
    def hold(code, seconds=.55):
        down(code); time.sleep(seconds); up(code)
    try:
        # The probe receives just a physical down/up; sending timer presses to
        # external clients as well as repeat_info would duplicate text in toolkits.
        assert all("REPEAT 25 400\n" in log(peer) for peer in peers)
        timing(20, 90)
        for code in (57, 108, 14, 30):
            off = len(log("a"))
            hold(code,.35)
            part = wait(lambda: log("a")[off:] if f"KEY {code} 0\n" in log("a")[off:] else "",
                        f"released {code}")
            assert part.count(f"KEY {code} 1\n")==part.count(f"KEY {code} 0\n")==1, part
        # Exercise the actual toolkit timer in an optional installed kitty; the
        # wire-level probe above intentionally does not generate client repeats.
        if os.environ.get("RIFT_QA_KEY_REPEAT_KITTY") == "1":
            from key_repeat_terminal import check_kitty
            assert client_env is not None
            check_kitty(q,client_env,down,up,wait)
        # Distinguish one character/space from many without screen OCR.
        chord(57); hold(30); launch("letters")
        chord(57); key(45); hold(57); launch("spaces")
        chord(57)
        for _ in range(5): key(30)
        hold(14); key(36); launch("erased")
        # A tap must not leak its timer after release.
        chord(57); key(44); time.sleep(.25); key(45); launch("tap")
        # Navigation actually moves across multiple matching applications.
        chord(57); key(49); hold(108); key(28)
        wait(lambda: any(chosen(f"nav{i:02}").exists() for i in range(2,25)),
             "held Down selected beyond the second row")
        # A navigation key can itself be the configured reload shortcut. Do
        # not arm the overlay repeat clock for the consumed action below.
        keys = cfg / "keys.conf"
        orig_keys = keys.read_text() if keys.exists() else None
        text = re.sub(r"(?m)^\s*reload\s*=.*$", "", orig_keys or "")
        keys.write_text(text+"\nreload = Mod+Down\n")
        chord(19)
        try:
            chord(57); key(49)
            down(125); down(108); time.sleep(.31); up(125); time.sleep(.2); up(108)
            launch("nav00")
        finally:
            if orig_keys is None: keys.unlink()
            else: keys.write_text(orig_keys)
            chord(108)
        # Reopening with a physically held old edit key cannot mutate a new
        # modal before its first press, nor leak its eventual release.
        chord(57); down(30); key(1); chord(57)
        time.sleep(.28); up(30); key(36); launch("erased")
        timing(0,90)
        chord(57); key(49); hold(108); launch("nav01")
        print("PASS real repeat_info defaults, Lua reload/disable, balanced client events, "
              "Eidos letters/Space/Backspace/Down, release and one-shot launch", flush=True)
    finally:
        if original is None:
            # Loading an empty table intentionally resets the current settings.
            style.write_text("return {}")
        else: style.write_text(original)
        chord(19)
        wait(lambda: log("a").rfind("REPEAT 25 400\n") > log("a").rfind("REPEAT 0 90\n"), "restored defaults")
        if original is None: style.unlink()
