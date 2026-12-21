"""End-to-end autorepeat in a real Wayland terminal without a real seat."""
from pathlib import Path
import subprocess as sp
import sys
import time


def check_kitty(q, env, down, up, wait):
    # The caller always provides the isolated child socket. Do not fall back
    # to the user's WAYLAND_DISPLAY, DISPLAY or active keyboard.
    assert Path(env["WAYLAND_DISPLAY"]).is_socket()
    assert Path(env["XDG_RUNTIME_DIR"]) in Path(env["WAYLAND_DISPLAY"]).parents
    sink = q / "held-terminal-bytes"
    done = q / "held-terminal-finish"
    script = q / "held-terminal-probe.py"
    script.write_text(
        "import os, select, sys, tty\nfrom pathlib import Path\n"
        "tty.setraw(0)\nsink,done=map(Path,sys.argv[1:])\n"
        "with sink.open('wb',buffering=0) as f:\n"
        " while not done.exists():\n"
        "  if select.select([0],[],[],.02)[0]: f.write(os.read(0,4096))\n")
    args = ["/usr/bin/kitty", "--config", "NONE",
            "-o", "linux_display_server=wayland", "-o", "confirm_os_window_close=0",
            "-o", "enable_audio_bell=no", "--title", "Rift hold QA",
            sys.executable, str(script), str(sink), str(done)]
    counts=[]
    with (q / "held-terminal.log").open("w") as out:
        p = sp.Popen(args, env=dict(env, LIBGL_ALWAYS_SOFTWARE="1", SHELL="/bin/sh"),
                     stdin=sp.DEVNULL, stdout=out, stderr=out)
    try:
        wait(sink.exists,"kitty PTY is raw and ready")
        for code, seq in [(57,b" "), (108,b"\x1b[B"), (14,b"\x7f"), (30,b"a")]:
            off=sink.stat().st_size
            down(code); time.sleep(.48); up(code)
            wait(lambda: len(sink.read_bytes()[off:]) >= 3*len(seq), f"kitty repeated {code}")
            # Native toolkit may dequeue its last tick before processing keyup.
            time.sleep(.075)
            data=sink.read_bytes()[off:]
            assert 3 <= len(data)//len(seq) <= 23 and data == seq*(len(data)//len(seq)), (code,data)
            time.sleep(.14)
            assert sink.read_bytes()[off:] == data, (code,"repeat after release")
            counts.append(len(data)//len(seq))
        print("PASS kitty PTY repeat counts Space/Down/Backspace/A:", *counts, flush=True)
    finally:
        done.touch()
        try: p.wait(timeout=3)
        except sp.TimeoutExpired:
            p.terminate()
            p.wait(timeout=3)
