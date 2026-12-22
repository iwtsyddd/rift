"""Both launch entry points on a private headless seat; no host display or bus."""
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

fixture, rift = (str(Path(x).resolve()) for x in sys.argv[1:3])
with tempfile.TemporaryDirectory(prefix="rift-child-env-") as tmp:
    root = Path(tmp)
    helper = root / "report.py"
    keys = ["WAYLAND_DISPLAY", "XDG_SESSION_TYPE", "DISPLAY", "WAYLAND_SOCKET",
            "XDG_ACTIVATION_TOKEN", "DESKTOP_STARTUP_ID", "QT_WAYLAND_DISABLE_WINDOWDECORATION"]
    helper.write_text("import json,os,sys,pathlib\n"
                      f"data = [os.environ.get(k) for k in {keys!r}]\n"
                      "out=pathlib.Path(sys.argv[1]);tmp=out.with_suffix('.tmp')\n"
                      "tmp.write_text(json.dumps(data));tmp.replace(out)\n")
    for nested, qt in ((n, q) for n in (False, True) for q in (None, True, False)):
        base = root / (("nested" if nested else "native") + "-" + str(qt))
        base.mkdir(mode=0o700)
        apps = base / "data/applications"
        apps.mkdir(parents=True)
        config = base / "cfg/rift"
        config.mkdir(parents=True)
        if qt is not None:
            (config / "rift.conf").write_text(f"qt_disable_window_decoration={str(qt).lower()}\n")
        (config / "keys.conf").write_text(f"terminal_command = {sys.executable} {helper} {base}/binding\n")
        (apps / "sample.desktop").write_text(
            f"[Desktop Entry]\nType=Application\nName=Environment\nExec={sys.executable} {helper} {base}/menu\n")
        env = dict(PATH=os.environ["PATH"], LANG="C.UTF-8", HOME=str(base),
                   XDG_CONFIG_HOME=str(config.parent), XDG_DATA_HOME=str(apps.parent),
                   XDG_DATA_DIRS=str(base / "empty"), XDG_CACHE_HOME=str(base / "cache"),
                   XDG_RUNTIME_DIR=str(base), RIFT_RENDERER="pixman", RIFT_EIDOS_BUS="0",
                   XDG_SESSION_TYPE="tty", DISPLAY=":unused", XDG_ACTIVATION_TOKEN="stale",
                   DESKTOP_STARTUP_ID="stale", DBUS_SESSION_BUS_ADDRESS="unix:path="+str(base/"absent"),
                   DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(base/"absent"))
        if qt is not None:
            env["QT_WAYLAND_DISABLE_WINDOWDECORATION"] = "0"
        if "LD_LIBRARY_PATH" in os.environ:
            env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
        with open(base/"log","wb") as log:
            ps = []
            def start(argv, env):
                p=sp.Popen(argv,stdin=sp.PIPE,stdout=log,stderr=log,env=env)
                ps.append(p)
                return p
            def until(cond):
                end=time.monotonic()+5
                while not cond():
                    if time.monotonic()>end or any(p.poll() is not None for p in ps):
                        raise AssertionError((base/"log").read_text(errors="replace")[-2000:])
                    time.sleep(.025)
            def key(code, value):
                parent.stdin.write(f"key 0 {code} {value}\n".encode())
                parent.stdin.flush()
            def chord(code):
                for k,v in ((125,1),(code,1),(code,0),(125,0)):key(k,v)
            try:
                # The fixture has no graphical/VT backend; its socket is private.
                parent=start([fixture,"--native"],dict(env,RIFT_MOD="alt" if nested else "super"))
                expected=f"rift-{parent.pid}"
                until(lambda: f"WAYLAND_DISPLAY={expected}\n" in (base/"log").read_text())
                if nested:
                    child=start([rift],dict(env,WAYLAND_DISPLAY=expected,XDG_SESSION_TYPE="x11"))
                    expected=f"rift-{child.pid}"
                    until(lambda: f"WAYLAND_DISPLAY={expected}\n" in (base/"log").read_text())
                    time.sleep(.15)
                expected_env=[expected, "x11" if nested else "wayland", None, None, None, None,
                              None if qt is None else "1" if qt else "0"]
                chord(20)  # Mod+t
                until(lambda: (base/"binding").exists())
                assert json.loads((base/"binding").read_text()) == expected_env
                chord(57)  # Mod+Space; Enter once the asynchronous directory scan is ready.
                def submit():
                    if (base/"menu").exists():return True
                    key(28,1);key(28,0)
                    return False
                until(submit)
                assert json.loads((base/"menu").read_text()) == expected_env
                print("PASS",base.name,"hotkey and menu share isolated child environment",flush=True)
            finally:
                for p in reversed(ps):
                    if p.poll() is None:p.terminate()
                    try:p.wait(timeout=2)
                    except sp.TimeoutExpired:p.kill();p.wait()
