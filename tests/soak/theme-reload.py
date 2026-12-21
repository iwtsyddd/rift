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
            Image.new("RGB", (4, 4), (42, 63, 84)).save(conf / "before.png")
            Image.new("RGB", (4, 4), (77, 103, 134)).save(conf / "after.png")
            (conf / "bad.png").write_bytes(b"not a PNG" * 10)
            style.write_text('return {background="#123456",height=28,wallpaper={path="before.png"}}\n')
            host = start("parent", [parent], env)
            wait(lambda: (runtime / "qa-outer").is_socket(), "QA parent socket")
            desktop = dict(env, WAYLAND_DISPLAY=str(runtime / "qa-outer"))
            wm = start("rift", [rift], desktop)
            wait(lambda: (runtime / f"rift-{wm.pid}").is_socket() and
                 "MAPPED" in (q / "parent.log").read_text(), "Rift mapped")

            def frame():
                ppm = sp.check_output(["grim", "-o", "HEADLESS-1", "-t", "ppm", "-"],
                                      env=desktop, timeout=3)
                with Image.open(io.BytesIO(ppm)) as im:
                    rgb = im.convert("RGB")
                    return rgb.getpixel((800, 10)), rgb.getpixel((800, 400))

            def reload():
                host.stdin.write(bytes([125 | 128, 19 | 128, 19, 125]))
                host.stdin.flush()

            def configure(panel, wall, shader_body=None):
                shader_key = ""
                if shader_body is not None:
                    shader.write_text(shader_body)
                    shader_key = ',effect="test.frag"'
                wall_key = f',wallpaper={{path="{wall}"}}' if wall else ""
                style.write_text(f'return {{background="#{panel}",height=28{shader_key}{wall_key}}}\n')
                reload()

            def transition(before, after):
                state = frame()
                assert state in (before, after), ("theme applied only partially", state)
                return state == after

            accepted = ((18, 52, 86), (42, 63, 84))
            replacement = ((47, 111, 77), (77, 103, 134))
            restored = ((18, 52, 86), (77, 103, 134))
            valid = "vec4 rift_effect(vec2 p) { return vec4(p, 0.0, 1.0); }"
            riftlog = q / "rift.log"
            wait(lambda: frame() == accepted, "initial panel and PNG")
            configure("992211", "after.png", "this cannot compile")
            wait(lambda: "Eidos theme unchanged: GLSL:" in riftlog.read_text(),
                 "worker rejected invalid GLSL")
            assert frame() == accepted, "invalid GLSL published part of the theme"
            configure("2f6f4d", "after.png", valid)
            wait(lambda: transition(accepted, replacement), "successful GLSL replaces the whole theme")
            configure("ad8639", "before.png", "still invalid GLSL")
            wait(lambda: riftlog.read_text().count("Eidos theme unchanged: GLSL:") >= 2,
                 "second invalid GLSL rejected")
            assert frame() == replacement, "replacement theme was not retained"
            configure("992211", "bad.png", valid)
            wait(lambda: "Eidos theme unchanged: wallpaper:" in riftlog.read_text(), "invalid PNG rejected")
            assert frame() == replacement, "invalid wallpaper published part of the theme"
            configure("123456", "after.png", valid)
            wait(lambda: transition(replacement, restored), "reused GLSL allows a valid theme")
            configure("123456", None)
            wait(lambda: transition(restored, (accepted[0], (0, 0, 0))),
                 "valid theme can remove GLSL and wallpaper")
            print("PASS: live shader and PNG reloads publish the entire theme or retain it on either error")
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
