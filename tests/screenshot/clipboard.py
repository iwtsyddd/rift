"""Private, synthetic-output round trip. Optional --gpu-parent PATH --node /dev/dri/renderD128
also runs both GPU variants. No connections to the user's seat, desktop or clipboard.
"""
import argparse
import ctypes as C
import ctypes.util
import os
from pathlib import Path
import re
import struct
import subprocess as sp
import tempfile
import time
import zlib

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument("fixture",type=Path); ap.add_argument("rift",type=Path)
ap.add_argument("--gpu-parent",type=Path); ap.add_argument("--node",type=Path)
args=ap.parse_args()
assert __debug__ and bool(args.node)==bool(args.gpu_parent)
qa=Path(__file__).resolve().parents[1]
# Parse/check every PNG chunk's framing and checksum; decode using Cairo
# (already linked by Rift) without requiring Python image packages.
cairo=C.CDLL(ctypes.util.find_library("cairo"))
cairo.cairo_image_surface_create_from_png.argtypes=[C.c_char_p]
cairo.cairo_image_surface_create_from_png.restype=C.c_void_p
for method in ("surface_status","image_surface_get_width","image_surface_get_height","image_surface_get_stride","image_surface_get_data","surface_destroy"):
    fn=getattr(cairo,"cairo_"+method);fn.argtypes=[C.c_void_p]
cairo.cairo_image_surface_get_data.restype=C.c_void_p
def pixels(path,want,green):
    buf=path.read_bytes()
    assert buf.startswith(b"\x89PNG\r\n\x1a\n") and len(buf)>8192
    i=8
    while i<len(buf):
        n=struct.unpack_from(">I",buf,i)[0]
        data=buf[i+4:i+8+n]
        assert zlib.crc32(data)==struct.unpack_from(">I",buf,i+8+n)[0]
        i+=12+n
    assert i==len(buf) and data==b"IEND"
    s=cairo.cairo_image_surface_create_from_png(os.fsencode(path))
    try:
        assert not cairo.cairo_surface_status(s)
        w,h=cairo.cairo_image_surface_get_width(s),cairo.cairo_image_surface_get_height(s)
        assert (w,h)==want, ((w,h),want)
        stride=cairo.cairo_image_surface_get_stride(s); base=cairo.cairo_image_surface_get_data(s)
        def rgb(x,y): return C.c_uint32.from_address(base+y*stride+x*4).value & 0xFFFFFF
        assert rgb(w//4,h//3)==0x993311 and rgb(w//4,h*2//3)==0x4278de, (hex(rgb(w//4,h//3)),hex(rgb(w//4,h*2//3)))
        assert rgb(w//4,1)!=0x993311  # includes the Rift shell above the client
        raw=C.string_at(base,stride*h)
        # Our opaque 12x12 green cursor is independent of the host cursor.
        count=raw.count(b"\x22\xfe\x11")
        assert (count>=144)==green,(count,green)
    finally: cairo.cairo_surface_destroy(s)
    return buf

with tempfile.TemporaryDirectory(prefix="rift-screenshot-") as tmp:
    root=Path(tmp); proto=Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml,stem,hdr in [("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
            ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",proto/xml,root/hdr],check=True)
        sp.run(["wayland-scanner","private-code",proto/xml,root/(stem+".c")],check=True)
    sp.run(["cc","-DRIFT_QA_CLIPBOARD","-std=c11",qa/"pointer/probe.c",root/"xdg.c",root/"rel.c","-I",root,
            "-lwayland-client","-lxkbcommon","-o",root/"probe"],check=True)
    def case(name,nested,gpu):
        run=root/name; run.mkdir(mode=0o700)
        env=dict(PATH=os.environ["PATH"],LANG="C.UTF-8",HOME=str(run),XDG_RUNTIME_DIR=str(run),
            XDG_CONFIG_HOME=str(run/"cfg"),XDG_CACHE_HOME=str(run/"cache"),
            XDG_DATA_HOME=str(run/"data"),XDG_DATA_DIRS=str(run/"empty"),RIFT_RENDERER="vulkan" if gpu else "pixman",
            DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-bus"),DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
            RIFT_QA_DUMP=str(run/"out.png"),MESA_SHADER_CACHE_DISABLE="true")
        if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
        if gpu:
            env["RIFT_QA_RENDER_NODE"]=str(args.node)
            env["VK_DRIVER_FILES"]=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json")))
        cfg=run/"cfg/rift";cfg.mkdir(parents=True)
        (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0 }")
        alt=run/"outer-cfg/rift";alt.mkdir(parents=True)
        (alt/"keys.conf").write_text("screenshot=none\n")
        ps=[]; logs=[]
        def start(tag,argv,e):
            f=run/tag; logs.append(f)
            with f.open("wb") as stream:
                p=sp.Popen(argv,stdin=sp.PIPE,stdout=stream,stderr=stream,env=e)
            ps.append(p);return p,f
        def wait(cond):
            end=time.monotonic()+7
            while time.monotonic()<end:
                if cond(): return
                if any(p.poll() is not None for p in ps): break
                time.sleep(.015)
            raise AssertionError("event not observed")
        def send(p,data): p.stdin.write(data);p.stdin.flush()
        try:
            if nested and gpu:
                parent,plog=start("parent",[args.gpu_parent.resolve(),"801x601"],env)
                wait(lambda:"READY" in plog.read_text());sock=run/"qa-outer"
            else:
                parent,plog=start("parent",[args.fixture.resolve(),"--native"],dict(env,XDG_CONFIG_HOME=str(alt.parent) if nested else str(cfg.parent)))
                sock=run/f"rift-{parent.pid}"; wait(lambda:"WAYLAND_DISPLAY="+sock.name in plog.read_text())
            if nested:
                child,clog=start("child",[args.rift.resolve()],dict(env,WAYLAND_DISPLAY=str(sock)))
                sock=run/f"rift-{child.pid}";wait(lambda:"WAYLAND_DISPLAY="+sock.name in clog.read_text())
            p,log=start("client",[root/"probe","clip","993311"],dict(env,WAYLAND_DISPLAY=str(sock)))
            wait(lambda:"COMMIT root" in log.read_text() and "KENTER root" in log.read_text())
            dims=tuple(map(int,re.findall(r"^OUTPUT (\d+)x(\d+)$",log.read_text(),re.M)[-1]))
            def key(code):
                send(parent,bytes([128+code,code]) if nested and gpu else f"key 0 {code} 1\nkey 0 {code} 0\n".encode())
            def cmd(line): send(p,(line+"\n").encode())
            if nested and gpu: send(parent,struct.pack("<BHH",0,0xC000|400,300))
            else: send(parent,b"warp .5 .5\n")
            wait(lambda:"ENTER root " in log.read_text())
            cmd("show");wait(lambda:"SHOW" in log.read_text())
            key(30);wait(lambda:"KEY 30 1" in log.read_text())
            cmd("text");wait(lambda:"MIME text/plain" in log.read_text())
            def snap():
                off=len(log.read_text());key(99)
                wait(lambda:"MIME image/png" in log.read_text()[off:] and "SELECTION 1" in log.read_text()[off:])
                assert "KEY 99 " not in log.read_text()[off:] and "MIME text/" not in log.read_text()[off:]
            def dump(cmd_name,green):
                off=len(log.read_text());cmd(cmd_name);wait(lambda:"DUMP DONE" in log.read_text()[off:])
                return pixels(run/"out.png",dims,green)
            snap();wait(lambda:"TEXT CANCELED" in log.read_text())
            first=dump("dump",True)
            cmd("file-fd");wait(lambda:"FILE FD" in log.read_text() and (run/"out.png").read_bytes()==first)
            cmd("hold");wait(lambda:"HOLD" in log.read_text())
            # Reader has stalled on a 4 KB pipe: input, render, second capture still work.
            cmd("hide");wait(lambda:"HIDE" in log.read_text());snap()
            assert dump("drain",True)==first
            assert dump("dump",False)!=first
            cmd("abandon");key(48);wait(lambda:"KEY 48 1" in log.read_text())
            cmd("text");wait(lambda:log.read_text().count("MIME text/plain")>=2)
            if not nested:
                # A screenshot service and selection on the same display
                # continue to work after the KMS output object was replaced.
                off=len(log.read_text())
                send(parent,b"drop-output\nactive 0\nactive 1\nnew-output 800 600\n")
                wait(lambda:"KENTER root" in log.read_text()[off:])
                snap()
                assert dump("dump",False) != first
            assert "screenshot unavailable" not in (clog if nested else plog).read_text()
            if nested and gpu:
                # The virtual parent logs every submitted child buffer (B).
                time.sleep(.2);n=plog.read_text().count("\nB ");time.sleep(.25)
                assert plog.read_text().count("\nB ")==n
            print("PASS",name,dims,len(first),"bytes; PNG pixel/alpha-channel order, cursor, stalled paste through replacement, abandoned paste, restored text",flush=True)
        except Exception:
            for log in logs: print(log.name,log.read_text(errors="replace")[-3500:])
            raise
        finally:
            for p in reversed(ps):
                if p.poll() is None: p.terminate()
                try: p.wait(timeout=2)
                except sp.TimeoutExpired:p.kill();p.wait()
    case("native-fixture-pixman",False,False);case("nested-pixman",True,False)
    if args.node:
        case("native-fixture-vulkan",False,True);case("nested-vulkan",True,True)
