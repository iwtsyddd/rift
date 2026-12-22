"""Real client wire events, first direct to the native fixture then via nested Rift.
No physical seat/display. Optionally add --parent PATH --render-node /dev/dri/renderD128
to exercise the nested Vulkan path with tests/soak/build-parent.sh's virtual parent.
"""
import argparse
import os
from pathlib import Path
import struct
import subprocess as sp
import tempfile
import time

if not __debug__:
    raise RuntimeError("run without -O")

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument("fixture", type=Path)
ap.add_argument("rift", type=Path)
ap.add_argument("--parent", type=Path)
ap.add_argument("--render-node", type=Path)
ap.add_argument("--native-render-node", type=Path, help="also test headless Vulkan directly on this render node")
ap.add_argument("--workload", action="store_true", help="four clients, 120 partial-damage bursts at 25ms intervals")
args=ap.parse_args()
if args.native_render_node:
    import re
    assert re.fullmatch(r"/dev/dri/renderD[0-9]{3}", str(args.native_render_node))
qa=Path(__file__).resolve().parents[1]
# Each tuple: timestamp, axis, signed wl_fixed_t delta, value120, direction.
expected=[
    (0,[(200,0,3840,120,0)]),
    (0,[(210,0,480,15,1),(211,0,480,15,1)]),
    (1,[(220,0,-320,0,1),(220,1,96,0,0)]),
    (1,[(221,0,0,0,None),(221,1,32,0,0)]),
    (1,[(222,1,0,0,None)]),
    (2,[(230,0,128,0,0)]),(2,[(231,0,0,0,None)]),
    (0,[(240,0,480,15,0),(241,0,-480,-15,0)]),
]

def decode(text):
    result=[]; source=None; steps={}; dirs={}; items=[]
    for row in text.splitlines():
        bits=row.split(); kind=bits[0] if bits else ""
        if kind=="FRAME":
            if items:
                result.append((source,items)); source=None; items=[]
            assert not steps and not dirs, (steps,dirs)
        elif kind=="SOURCE":
            assert source is None
            source=int(bits[1])
        elif kind in ("DIR","V120"):
            a,n=map(int,bits[1:]); (dirs if kind=="DIR" else steps)[a]=n
        elif kind in ("QAX","STOP"):
            t,a=map(int,bits[1:3])
            items.append((t,a,int(bits[3]) if kind=="QAX" else 0,steps.pop(a,0),dirs.pop(a,None)))
    return result

with tempfile.TemporaryDirectory(prefix="rift-scroll-qa-") as tmp:
    run=Path(tmp); cfg=run/"cfg"/"rift"; cfg.mkdir(parents=True)
    (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0 }")
    proto=Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml,stem,hdr in [("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
            ("stable/presentation-time/presentation-time.xml","pres","presentation-client.h"),
            ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",proto/xml,run/hdr],check=True)
        sp.run(["wayland-scanner","private-code",proto/xml,run/(stem+".c")],check=True)
    sp.run(["cc","-std=c11","-DRIFT_TEST_PRESENTATION",qa/"pointer/probe.c",run/"pres.c",run/"xdg.c",run/"rel.c","-I",run,
            "-lwayland-client","-lxkbcommon","-o",run/"client"],check=True)
    env=dict(PATH=os.environ["PATH"],LANG="C.UTF-8",HOME=tmp,XDG_RUNTIME_DIR=tmp,
        XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(run/"cache"),
        XDG_DATA_HOME=str(run/"data"),XDG_DATA_DIRS=str(run/"empty"),RIFT_RENDERER="pixman",
        RIFT_QA_AXIS="1",RIFT_SCROLL_STATS="1",LIBSEAT_BACKEND="seatd",SEATD_SOCK=str(run/"no-seat"),
        DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-bus"),DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"))
    if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
    if os.environ.get("RIFT_QA_TRACE_DIR"):
        trace_dir=Path(os.environ["RIFT_QA_TRACE_DIR"]).resolve()
        trace_dir.mkdir(exist_ok=True)
        env["RIFT_FRAME_TRACE"]="1"
    else: trace_dir=None
    def case(name, nested, gpu=False, native_gpu=False):
        ps=[]; logs=[]
        def start(role,cmd,e):
            f=run/(name+role); logs.append(f)
            with f.open("wb") as out:
                p=sp.Popen(cmd,env=e,stdin=sp.PIPE,stdout=out,stderr=out)
            ps.append(p); return p,f
        def wait(predicate):
            end=time.monotonic()+4
            while time.monotonic()<end:
                if predicate(): return
                if any(p.poll() is not None for p in ps): break
                time.sleep(.01)
            raise AssertionError("event not observed")
        def send(p,data):
            p.stdin.write(data);p.stdin.flush()
        try:
            if gpu:
                assert args.render_node and args.parent
                e=dict(env,RIFT_QA_RENDER_NODE=str(args.render_node),
                       VK_DRIVER_FILES=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json"))))
                outer,olog=start("outer",[args.parent.resolve()],e)
                wait(lambda:"READY" in olog.read_text())
                out_socket=run/"qa-outer"
            else:
                e=dict(env,RIFT_QA_RENDER_NODE=str(args.native_render_node),
                        RIFT_RENDERER="vulkan",MESA_SHADER_CACHE_DISABLE="true",
                        VK_DRIVER_FILES=":".join(str(p) for p in Path("/usr/share/vulkan/icd.d").glob("radeon_icd*.json"))) if native_gpu else env
                outer,olog=start("outer",[args.fixture.resolve(),"--native"],e)
                out_socket=run/f"rift-{outer.pid}"
                wait(lambda:"WAYLAND_DISPLAY="+out_socket.name in olog.read_text())
            sock=out_socket
            if nested:
                child,clog=start("nested",[args.rift.resolve()],dict(e,WAYLAND_DISPLAY=str(sock),
                                                   RIFT_RENDERER="vulkan" if gpu else "pixman"))
                sock=run/f"rift-{child.pid}"
                wait(lambda:"WAYLAND_DISPLAY="+sock.name in clog.read_text())
            client,log=start("client",[run/"client","scroll","990000"],dict(e,WAYLAND_DISPLAY=str(sock),RIFT_QA_AXIS_DAMAGE="1"))
            wait(lambda:"COMMIT root" in log.read_text())
            wait(lambda:"CLOCK_ID " in log.read_text())
            send(client,b"feedback-root\n"); wait(lambda:"PRESENTED 1 " in log.read_text())
            # Two commits before the next presentation; superseded feedback must
            # never be attached to a later buffer. Low-rate clients can request
            # a frame callback without submitting any damage or a new buffer.
            send(client,b"feedback-replace\n")
            wait(lambda:"DISCARDED 2" in log.read_text() and "PRESENTED 3 " in log.read_text())
            send(client,b"callback-only\n"); wait(lambda:"CALLBACK " in log.read_text())
            send(client,b"menu\n"); wait(lambda:"COMMIT menu" in log.read_text())
            send(client,b"feedback-menu\n");wait(lambda:"PRESENTED 4 " in log.read_text())
            send(client,b"dismiss\n");wait(lambda:"DISMISSED" in log.read_text())
            send(client,b"cover-root\n"); wait(lambda:"COVER" in log.read_text())
            send(client,b"feedback-root\n");wait(lambda:"DISCARDED 5" in log.read_text())
            assert "PRESENTED 5 " not in log.read_text()
            send(client,b"uncover-root\n");wait(lambda:"UNCOVER" in log.read_text())
            send(client,b"feedback-root\n");wait(lambda:"PRESENTED 6 " in log.read_text())
            send(client,b"translucent-cover\n");wait(lambda:"TRANSCOVER" in log.read_text())
            send(client,b"feedback-root\n");wait(lambda:"PRESENTED 7 " in log.read_text())
            assert "DISCARDED 7" not in log.read_text()
            send(client,b"opaque-claim\n");wait(lambda:"OPAQUECLAIM" in log.read_text())
            send(client,b"feedback-root\n");wait(lambda:"DISCARDED 8" in log.read_text())
            assert "PRESENTED 8 " not in log.read_text()
            send(client,b"uncover-root\n");wait(lambda:log.read_text().count("UNCOVER")==2)
            if not nested and not gpu:
                for mode,ticket,event in [(0,9,"PRESENTED"),(1,10,"DISCARDED"),(2,11,"PRESENTED")]:
                    send(outer,f"feedback-toast {mode}\n".encode())
                    wait(lambda:f"ack feedback-toast {mode}" in olog.read_text())
                    send(client,b"feedback-root\n")
                    wait(lambda:f"{event} {ticket}" in log.read_text())
                    opposite="DISCARDED" if event=="PRESENTED" else "PRESENTED"
                    assert f"{opposite} {ticket}" not in log.read_text()
                send(outer,b"feedback-toast-clear\n")
                wait(lambda:"ack feedback-toast-clear" in olog.read_text())
            print("PASS",name,"ARGB translucency and opaque declarations / toast atlas feedback (native)",flush=True)
            peers=[log]
            if args.workload:
                for i in range(3):
                    other,path=start("peer"+str(i),[run/"client","peer"+str(i),"445566"],dict(e,
                        WAYLAND_DISPLAY=str(sock),RIFT_QA_AXIS_DAMAGE="1"))
                    wait(lambda:"COMMIT root" in path.read_text());peers.append(path)
                time.sleep(.25)
            offs=[len(f.read_text()) for f in peers]
            coord=(float(.18) if args.workload else .53)
            send(outer,struct.pack("<BHH",0,0xC000|int(1280*coord),300) if gpu else f"warp {coord} .5\n".encode())
            # If the pointer was already there this is a MOVE rather than ENTER.
            def recipient():
                for index,f in enumerate(peers):
                    if any(row.startswith(("MOVE ","ENTER root ")) for row in f.read_text()[offs[index]:].splitlines()):
                        return f
                return None
            wait(recipient); log=recipient()
            offset=len(log.read_text())
            send(outer,b"\xfe" if gpu else b"axis-trace\n")
            wait(lambda:log.read_text()[offset:].count("SOURCE ")>=len(expected) and log.read_text().endswith("FRAME\n"))
            events=decode(log.read_text()[offset:])
            assert events==expected,(name,events,expected)
            print("PASS",name,"8 logical frames with exact source/time/delta/V120/direction/stops",flush=True)
            if args.workload:
                for _ in range(120):
                    send(outer,b"\xfe" if gpu else b"axis-trace\n")
                    time.sleep(.025)
            else:
                time.sleep(.045)
                send(outer,b"\xfe" if gpu else b"axis-trace\n")
                wait(lambda:log.read_text()[offset:].count("SOURCE ")>=2*len(expected))
            time.sleep(.1)
            measured,mlog=(child,clog) if nested else (outer,olog)
            measured.terminate();assert measured.wait(timeout=3)==0
            if trace_dir: (trace_dir/(name+".log")).write_bytes(mlog.read_bytes())
            stats=[row for row in mlog.read_text().splitlines() if row.startswith("rift: scroll ")]
            assert any(row.startswith("rift: scroll axis_frames="+str((121 if args.workload else 2)*8)+" ") for row in stats),stats
            import re
            for metric in ("present_interval","render_commit_wall"):
                assert any(re.match("rift: scroll "+metric+r" n=[1-9]",row) for row in stats),stats
            if args.workload: print(name,*stats,sep="\n",flush=True)
        except Exception:
            for log in logs: print(log.name, log.read_text()[-4800:])
            raise
        finally:
            for p in reversed(ps):
                if p.poll() is None: p.terminate()
                try: p.wait(timeout=2)
                except sp.TimeoutExpired: p.kill();p.wait()
    case("native-fixture",False)
    case("nested-pixman",True)
    if args.render_node: case("nested-vulkan",True,True)
    if args.native_render_node: case("native-vulkan",False,native_gpu=True)
