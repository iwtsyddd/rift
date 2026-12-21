"""Opt-in visual and idle check on a private headless Wayland parent."""
import argparse
import io
import os
from pathlib import Path
import struct
import subprocess as sp
import tempfile
import time

from PIL import Image

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("parent", type=Path)
ap.add_argument("rift", type=Path)
ap.add_argument("--render-node")
ap.add_argument("--baseline", action="store_true", help="expect the old invisible grab")
args = ap.parse_args()
qa = Path(__file__).resolve().parents[1]
assert __debug__
with tempfile.TemporaryDirectory(prefix="rift-drag-qa-") as tmp:
    run = Path(tmp)
    cfg = run/"cfg/rift"
    cfg.mkdir(parents=True)
    (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0, border_width=2, border_active='#50effa' }")
    (cfg/"keys.conf").write_text("focus_follows_mouse=false\n")
    env=dict(PATH=os.environ["PATH"], LANG="C.UTF-8", HOME=tmp,
             XDG_RUNTIME_DIR=tmp, XDG_CONFIG_HOME=str(cfg.parent),
             XDG_CACHE_HOME=str(run/"cache"), XDG_DATA_HOME=str(run/"data"),
             XDG_DATA_DIRS=str(run/"empty"), DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
             DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-system-bus"),
             RIFT_RENDERER="vulkan" if args.render_node else "pixman", MESA_SHADER_CACHE_DISABLE="true")
    if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
    if args.render_node:
        env["VK_DRIVER_FILES"]=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json")))
    proto=Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml,stem,hdr in [("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
            ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",proto/xml,run/hdr],check=True)
        sp.run(["wayland-scanner","private-code",proto/xml,run/(stem+".c")],check=True)
    sp.run(["cc","-std=c11",qa/"pointer/probe.c",run/"xdg.c",run/"rel.c","-I",run,
            "-lwayland-client","-lxkbcommon","-o",run/"probe"],check=True)
    proc=[]
    def start(name,cmd,e):
        log=run/(name+".log")
        with log.open("wb") as stream:
            p=sp.Popen(cmd,stdin=sp.PIPE,stdout=stream,stderr=stream,env=e,start_new_session=True)
        proc.append((p,log)); return p,log
    def wait(fn):
        deadline=time.monotonic()+4
        while time.monotonic()<deadline:
            assert all(p.poll() is None for p,_ in proc)
            value=fn()
            if value: return value
            time.sleep(.025)
        raise AssertionError("event/frame not observed")
    def send(data):
        parent.stdin.write(data); parent.stdin.flush()
    def pointer(action,x,y=210):
        send(struct.pack("<BHH",0,(action<<14)|x,y))
    def hold(x):
        pointer(3,x); send(bytes([125|128])); pointer(1,x)
    def release(x):
        pointer(2,x); send(bytes([125]))
    def grab():
        ppm=sp.check_output(["grim","-o","HEADLESS-1","-t","ppm","-"],env=outer,timeout=4)
        return Image.open(io.BytesIO(ppm)).convert("RGB")
    accent=(80,239,250); red=(208,44,55); green=(40,180,120)
    def samples():
        i=grab()
        return [i.getpixel(p) for p in [(110,400),(490,400),(412,370)]]
    def paint_is(expect):
        return samples()==expect
    def client(name,color):
        _,out=start(name,[run/"probe",name,color],inner)
        wait(lambda:"COMMIT root " in out.read_text()); return proc[-1][0],out
    def idle():
        time.sleep(.18)
        before=count()
        time.sleep(.28)
        assert count()==before, ("idle redraw",before,count())
    def count():
        return parentlog.read_text().count("\nD ")
    try:
        extra={"RIFT_QA_DAMAGE":"1","RIFT_QA_KEYBOARD":"1"}
        if args.render_node: extra["RIFT_QA_RENDER_NODE"]=args.render_node
        parent,parentlog=start("parent",[args.parent.resolve(),"800x600"],dict(env,**extra))
        wait(lambda:"READY" in parentlog.read_text())
        outer=dict(env,WAYLAND_DISPLAY=str(run/"qa-outer"))
        rift,riftlog=start("rift",[args.rift.resolve()],outer)
        wait(lambda:"WAYLAND_DISPLAY=rift-" in riftlog.read_text())
        inner=dict(env,WAYLAND_DISPLAY=f"rift-{rift.pid}")
        ap_,a=client("left","ffd02c37"); _,b=client("right","ff28b478")
        before=[red,green,green]
        wait(lambda:paint_is(before))
        offsets=[len(f.read_text()) for f in (a,b)]
        hold(110); pointer(3,560)
        if args.baseline:
            time.sleep(.18)
            assert paint_is(before)
            release(560)
            wait(lambda:paint_is([green,red,red]))
            print("old build: no movement or highlight until the swap")
        else:
            wait(lambda:(p:=samples())[0]!=red and p[1:]==[red,accent])
            ap_.stdin.write(b"sub\n"); ap_.stdin.flush()
            wait(lambda:grab().getpixel((520,97))==(136,34,255))
            idle()
            release(560)
            wait(lambda:paint_is([green,red,red]))
            assert all("BTN " not in f.read_text()[off:] for f,off in zip((a,b),offsets))
            print("held: original cell empty, dragged content translated with live subsurface updates, target outline painted before release")
            pos=Path(f"/proc/{rift.pid}/fd")
            def fds(): return len(list(pos.iterdir()))
            def cancellations():
                for cancel in ("gap","escape","focus-loss"):
                    hold(560); pointer(3,110)
                    wait(lambda:(p:=samples())[0]==red and p[1]!=red)
                    if cancel=="gap":
                        pointer(3,400); release(400)
                    elif cancel=="escape":
                        send(bytes([129,1])); release(110)
                    else:
                        send(bytes([128,1])); release(110); send(bytes([128,2]))
                    wait(lambda:paint_is([green,red,red]))
                idle()
            cancellations()  # Allow swapchain/keymap lazy allocations to settle.
            counts=[fds()]
            for _ in range(3):
                cancellations()
                counts.append(fds())
            assert max(counts)<=counts[0], ("FD counts after warmup",counts)
            assert all("BTN " not in f.read_text()[off:] for f,off in zip((a,b),offsets))
            hold(560); pointer(3,110)
            wait(lambda:(p:=samples())[0]==red and p[1]!=red)
            ap_.stdin.write(b"unmap\n"); ap_.stdin.flush()
            wait(lambda:paint_is([green,green,green]))
            release(110); idle()
            assert all("BTN " not in f.read_text()[off:] for f,off in zip((a,b),offsets))
            print("swap, gap, Escape, lost focus and source unmap; no leaked buttons/FDs or idle repaint; FDs",counts)
    except Exception:
        for _,log in proc: print(log.name,log.read_text(errors="replace")[-3500:])
        raise
    finally:
        for p,_ in reversed(proc):
            if p.poll() is None: p.terminate()
            try: p.wait(timeout=3)
            except sp.TimeoutExpired: p.kill(); p.wait()
