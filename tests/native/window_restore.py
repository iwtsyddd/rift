"""Private native input fixture; never talks to the user's display, bus or seat."""
import os
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile
import time

fixture = Path(sys.argv[1]).resolve()
render = sys.argv[2] if len(sys.argv)>2 else None
qa = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="rift-window-restore-") as tmp:
    root = Path(tmp)
    env = dict(PATH=os.environ["PATH"], LANG="C.UTF-8", HOME=tmp,
               XDG_RUNTIME_DIR=tmp, XDG_CONFIG_HOME=tmp, XDG_CACHE_HOME=tmp,
               XDG_DATA_HOME=tmp, XDG_DATA_DIRS=tmp, RIFT_RENDERER="vulkan" if render else "pixman",
               RIFT_EIDOS_BUS="0", RIFT_TRACE_WINDOWS="1",
               DBUS_SYSTEM_BUS_ADDRESS="unix:path="+tmp+"/absent", DBUS_SESSION_BUS_ADDRESS="unix:path="+tmp+"/absent")
    if render:
        env["RIFT_QA_RENDER_NODE"]=render
        env["VK_DRIVER_FILES"]=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json")))
    if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
    cfg=root/"rift"; cfg.mkdir()
    (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0 }")
    (cfg/"keys.conf").write_text("focus_follows_mouse=false\n")
    prot=Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml,stem,hdr in [("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
                         ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",prot/xml,root/hdr],check=True)
        sp.run(["wayland-scanner","private-code",prot/xml,root/(stem+".c")],check=True)
    sp.run(["cc",qa/"pointer/probe.c",root/"xdg.c",root/"rel.c","-I",root,
            "-lwayland-client","-lxkbcommon","-o",root/"client"],check=True)
    procs=[]
    def start(name,args,extra=None):
        with (root/name).open("wb") as out:
            p=sp.Popen(args,stdin=sp.PIPE,stdout=out,stderr=out,env=env|(extra or {}))
        procs.append(p)
        return p
    def read(name): return (root/name).read_text(errors="replace")
    def observed(name,off,expr):
        end=time.monotonic()+4
        while time.monotonic()<end:
            if m:=re.search(expr,read(name)[off:],re.M): return m
            time.sleep(.015)
        raise AssertionError((name,expr,read(name)[off:][-3500:],read("server")[-1600:]))
    def send(proc,*lines):
        proc.stdin.write(("".join(s+"\n" for s in lines)).encode()); proc.stdin.flush()
    def chord(): send(server,"key 0 125 1","key 0 47 1","key 0 47 0","key 0 125 0")
    def event(action,flag,rect):
        off=len(read("server")); action()
        return observed("server",off,rf"^rift-window (?:map|layout).*float={flag} .*target={rect} ").group()
    def drop(client):
        off=len(read("server")); send(client,"drop-role")
        observed("server",off,r"^rift-window unmap ")
    try:
        server=start("server",[fixture,"--native"])
        socket=f"rift-{server.pid}"
        observed("server",0,"WAYLAND_DISPLAY="+socket)
        child={"WAYLAND_DISPLAY":socket}
        def client(name): return start(name,[root/"client",name,"aa6644","normal","org.rift.TrayFixture"],child)
        one=client("one"); observed("one",0,"COMMIT root 792x564")
        event(chord,1,"133,123,533x381")
        # Grow top-left from the real border using a synthetic pointer.
        off=len(read("one")); send(server,"warp .1675 .20666667","button 0 272 1","move -25 -17","button 0 272 0")
        observed("one",off,"COMMIT root 558x398")
        off=len(read("server")); send(one,"unmap")
        observed("server",off,"rift-window unmap")
        event(lambda:send(one,"remap"),1,"108,106,558x398")
        drop(one)
        # Another live connection with the exact same app_id cannot consume it.
        other=client("other"); observed("other",0,"COMMIT root 792x564")
        event(lambda:send(one,"new-role"),1,"108,106,558x398")
        send(other,"quit"); assert other.wait(3)==0
        event(chord,0,"4,32,792x564"); drop(one)
        event(lambda:send(one,"new-role"),0,"4,32,792x564")
        event(chord,1,"108,106,558x398"); drop(one)
        off=len(read("server")); send(server,"drop-output","new-output 320 240")
        observed("server",off,"ack new-output 320 240")
        event(lambda:send(one,"new-role"),1,"0,28,320x212")
        # Two independent roots actually coexist on one connection. Neither
        # may supply a handoff for a subsequently-created ambiguous window.
        off=len(read("one")); send(one,"open-peer"); observed("one",off,"PEER_MAPPED")
        off=len(read("server")); send(one,"drop-peer"); observed("server",off,r"^rift-window unmap ")
        drop(one)
        event(lambda:send(one,"new-role"),0,"4,32,312x204")
        send(one,"quit"); assert one.wait(3)==0
        print("PASS Win+V + border resize -> remap AND recreated role; same and different connection peer isolation; manual toggle; output clamp")
    finally:
        for p in reversed(procs):
            if p.poll() is None: p.terminate()
            try: p.wait(2)
            except sp.TimeoutExpired: p.kill(); p.wait()
