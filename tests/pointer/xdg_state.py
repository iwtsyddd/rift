"""Private native-fixture and nested Rift checks; never touches a real seat."""
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

assert __debug__
fixture, rift = map(lambda x: Path(x).resolve(), sys.argv[1:3])
qa = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="rift-xdg-state-") as tmp:
    run = Path(tmp)
    cfg = run/"cfg/rift"
    cfg.mkdir(parents=True)
    (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0 }")
    (cfg/"keys.conf").write_text("focus_follows_mouse=false\n")
    protocols = Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml, stem, hdr in [
        ("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
        ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",protocols/xml,run/hdr], check=True)
        sp.run(["wayland-scanner","private-code",protocols/xml,run/(stem+".c")], check=True)
    sp.run(["cc","-std=c11",qa/"pointer/probe.c",run/"xdg.c",run/"rel.c","-I",run,
            "-lwayland-client","-lxkbcommon","-o",run/"client"],check=True)
    env = dict(PATH=os.environ["PATH"], LANG="C.UTF-8", HOME=tmp, XDG_RUNTIME_DIR=tmp,
               XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(run/"cache"),
               XDG_DATA_HOME=str(run/"data"),XDG_DATA_DIRS=str(run/"empty"),RIFT_RENDERER="pixman",
               LIBSEAT_BACKEND="seatd",SEATD_SOCK=str(run/"no-seat"),
               DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
               DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"))
    if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
    def case(nested):
        children=[]
        def start(name, argv, e):
            f=run/name
            with f.open("wb") as out:
                p=sp.Popen(argv,stdin=sp.PIPE,stdout=out,stderr=out,env=e)
            children.append((p,f))
            return p,f
        def wait(predicate):
            end=time.monotonic()+4
            while time.monotonic()<end:
                if predicate(): return
                time.sleep(.015)
            raise AssertionError([(f.name, p.poll(), f.read_text(errors="replace")[-3000:]) for p,f in children])
        def send(p, cmd):
            p.stdin.write((cmd+"\n").encode())
            p.stdin.flush()
        try:
            outer, out=start("outer",[fixture,"--native"],env)
            sock=run/f"rift-{outer.pid}"
            wait(lambda: sock.is_socket() and "WAYLAND_DISPLAY="+sock.name in out.read_text())
            if nested:
                inner, log=start("inner",[rift],dict(env,WAYLAND_DISPLAY=str(sock),RIFT_MOD="alt"))
                sock=run/f"rift-{inner.pid}"
                wait(lambda: sock.is_socket() and "WAYLAND_DISPLAY="+sock.name in log.read_text())
            for version in (1,2,4,5):
                p,f=start(f"client-{version}",[run/"client","probe","990000"],
                          dict(env,WAYLAND_DISPLAY=str(sock),RIFT_QA_XDG_VERSION=str(version)))
                def log(): return f.read_text(errors="replace")
                def state(tiled,maximized=0,full=0,offset=0):
                    expected=f"TILED {tiled} max={maximized} full={full}"
                    wait(lambda: expected in log()[offset:].splitlines())
                initial=0 if version==1 else 15
                state(initial)
                wait(lambda: "COMMIT root" in log() and "KENTER root" in log())
                if version==5:
                    assert "WM_CAPS 12" in log().splitlines()
                    assert log().index("WM_CAPS 12") < log().index("ACK root")
                else:
                    assert "WM_CAPS" not in log()
                def chord(key):
                    mod=56 if nested else 125
                    for k,v in ((mod,1),(key,1),(key,0),(mod,0)):
                        send(outer,f"key 0 {k} {v}")
                        time.sleep(.03)
                def command(cmd,tiled,maximized=0,full=0):
                    off=len(log());send(p,cmd);state(tiled,maximized,full,off)
                command("maximize",0,1)
                command("unmaximize",initial)
                command("full",0,0,1)
                command("normal",initial)
                if version>=2:
                    off=len(log());chord(47);state(0,offset=off)
                    command("maximize",0,1)
                    command("unmaximize",0)
                    off=len(log());chord(47);state(initial,offset=off)
                send(p,"minimize");send(p,"sync")
                wait(lambda: "SYNC" in log())
                assert p.poll() is None
                send(p,"quit");assert p.wait(4)==0
                print("PASS", "nested" if nested else "native", "xdg",version)
        finally:
            for p,f in reversed(children):
                if p.poll() is None: p.terminate()
                try: p.wait(timeout=3)
                except sp.TimeoutExpired: p.kill();p.wait()
    case(False)
    case(True)
