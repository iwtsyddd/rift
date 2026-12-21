"""Verify hot-reload publication in real Rift under an owned headless parent."""
import io
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

from PIL import Image


def main(parent, rift):
    with tempfile.TemporaryDirectory(prefix="rift-theme-reload-") as root:
        q = Path(root)
        runtime = q / "run"
        runtime.mkdir(mode=0o700)
        conf = q / "cfg" / "rift"
        conf.mkdir(parents=True)
        env = dict(PATH="/usr/bin", LANG="C.UTF-8", HOME=root, XDG_RUNTIME_DIR=str(runtime),
                   XDG_CONFIG_HOME=str(conf.parent), XDG_CACHE_HOME=str(q / "cache"),
                   XDG_DATA_HOME=str(q / "data"), XDG_DATA_DIRS=str(q / "empty"),
                   RIFT_RENDERER="pixman", LIBGL_ALWAYS_SOFTWARE="1",
                   DBUS_SESSION_BUS_ADDRESS=f"unix:path={runtime}/absent",
                   DBUS_SYSTEM_BUS_ADDRESS=f"unix:path={runtime}/absent")
        if "LD_LIBRARY_PATH" in os.environ:
            env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
        processes = []

        def start(name, argv, proc_env):
            with (q / (name + ".log")).open("wb") as log:
                proc = sp.Popen(argv, env=proc_env, stdin=sp.PIPE, stdout=log, stderr=log)
            processes.append(proc)
            return proc

        def wait(predicate, label):
            deadline = time.monotonic() + 6
            while time.monotonic() < deadline:
                if any(proc.poll() is not None for proc in processes):
                    break
                if predicate():
                    return
                time.sleep(.025)
            logs = "\n".join(f"{p.name}: {p.read_text(errors='replace')}"
                             for p in sorted(q.glob("*.log")))
            raise AssertionError(f"{label}\n{logs}")

        try:
            style = conf / "style.lua"
            shader = conf / "test.frag"
            style.write_text('return {background="#123456",height=28}\n')
            host = start("parent", [parent], env)
            wait(lambda: (runtime / "qa-outer").is_socket(), "QA parent socket")
            desktop = dict(env, WAYLAND_DISPLAY=str(runtime / "qa-outer"))
            wm = start("rift", [rift], desktop)
            wait(lambda: (runtime / f"rift-{wm.pid}").is_socket() and
                 "MAPPED" in (q / "parent.log").read_text(), "Rift mapped")

            def panel():
                ppm = sp.check_output(["grim", "-o", "HEADLESS-1", "-t", "ppm", "-"],
                                      env=desktop, timeout=3)
                with Image.open(io.BytesIO(ppm)) as im:
                    return im.convert("RGB").getpixel((800, 10))

            def reload():
                host.stdin.write(bytes([125 | 128, 19 | 128, 19, 125]))
                host.stdin.flush()

            def content(rgb, body):
                shader.write_text(body)
                style.write_text(f'return {{background="#{rgb}",height=28,effect="test.frag"}}\n')
                reload()

            accepted = (18, 52, 86)
            replacement = (47, 111, 77)
            wait(lambda: panel() == accepted, "initial panel")
            content("992211", "this cannot compile")
            wait(lambda: "Eidos theme unchanged: GLSL:" in (q / "rift.log").read_text(),
                 "worker rejected invalid GLSL")
            assert panel() == accepted, "invalid GLSL published part of the theme"
            content("2f6f4d", "vec4 rift_effect(vec2 p) { return vec4(p, 0.0, 1.0); }")
            wait(lambda: panel() == replacement, "successful GLSL replaces the whole theme")
            content("ad8639", "still invalid GLSL")
            wait(lambda: (q / "rift.log").read_text().count("Eidos theme unchanged: GLSL:") >= 2,
                 "second invalid GLSL rejected")
            assert panel() == replacement, "replacement theme was not retained"
            style.write_text('return {background="#123456",height=28}\n')
            reload()
            wait(lambda: panel() == accepted, "valid theme can remove GLSL")
            print("PASS: real nested panel retained on GLSL failure and switched on success")
        finally:
            for proc in reversed(processes):
                if proc.poll() is None:
                    proc.terminate()
                    try:
                        proc.wait(2)
                    except sp.TimeoutExpired:
                        proc.kill()
                        proc.wait(2)


if __name__ == "__main__":
    if len(sys.argv) != 3 or not __debug__:
        raise SystemExit("usage: python3 theme-reload.py QA_PARENT RIFT (without -O)")
    main(*(str(Path(path).resolve(strict=True)) for path in sys.argv[1:]))

