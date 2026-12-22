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
import shutil
import subprocess as sp
import tempfile
import time
import zlib

ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument("fixture",type=Path); ap.add_argument("rift",type=Path)
ap.add_argument("--gpu-parent",type=Path); ap.add_argument("--node",type=Path)
ap.add_argument("--stress", type=int, default=0, help="stress the private native output with N 4K clipboard cycles")
ap.add_argument("--region-stress",action="store_true",help="alternate full and region screenshots during stress")
ap.add_argument("--check-bound", action="store_true", help="fail if stress leaves 12 MiB extra PSS or any FD/VRAM drift after warmup")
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
        if shutil.which("grim") and not args.stress: env["RIFT_FIXTURE_INSPECT_OUTPUT"]="1"
        if args.stress: env["RIFT_FIXTURE_OUTPUT"]="3840x2160"
        if gpu:
            env["RIFT_QA_RENDER_NODE"]=str(args.node)
            env["VK_DRIVER_FILES"]=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json")))
        cfg=run/"cfg/rift";cfg.mkdir(parents=True)
        (cfg/"style.lua").write_text("return { open_duration_ms=0, layout_duration_ms=0 }")
        alt=run/"outer-cfg/rift";alt.mkdir(parents=True)
        (alt/"keys.conf").write_text("screenshot=none\nscreenshot_region=none\n")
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
            def keys(seq):
                if nested and gpu: send(parent,bytes(k+128*state for k,state in seq))
                else: send(parent,"".join(f"key 0 {k} {state}\n" for k,state in seq).encode())
            def begin_region():
                keys([(29,1),(42,1),(31,1),(31,0),(42,0),(29,0)])
            # Parent fixture uses 800x600, private GBM parent takes pixel positions.
            def region_pointer(x,y,action):
                if nested and gpu: send(parent,struct.pack("<BHH",0,x | (action<<14),y))
                else:
                    ow,oh=dims if not nested else (800,600)
                    send(parent,f"warp {x/ow} {y/oh}\n".encode())
                    if action!=3: send(parent,f"button 0 272 {1 if action==1 else 0}\n".encode())
            def recolor(rgb):
                offset=len(log.read_text()); cmd("frame-color "+rgb)
                wait(lambda:"FRAME COLOR "+rgb in log.read_text()[offset:] and "COLOR FRAME DONE" in log.read_text()[offset:])
            def region(reverse=False, change=False):
                off=len(log.read_text()); begin_region()
                ends=[(200,225),(700,375)]
                if reverse: ends.reverse()
                region_pointer(*ends[0],1);region_pointer(*ends[1],3)
                if change:
                    # Key-up reaches the focused client after Rift has processed
                    # the screenshot chord, regardless of relative frame clocks.
                    wait(lambda:"KEY 29 0" in log.read_text()[off:])
                    recolor("27d36b")
                    if shutil.which("grim"):
                        # Read the actual presented overlay on the private headless
                        # output, not the crop buffer. All coordinates here are in
                        # the parent output's space (also for the nested child).
                        def painted():
                            outer="qa-outer" if nested and gpu else f"rift-{parent.pid}"
                            sp.run(["grim",str(run/"overlay.png")],env=dict(env,WAYLAND_DISPLAY=outer),
                                   check=True,stdout=sp.DEVNULL,timeout=3)
                            (ww,hh),data=raster(run/"overlay.png")
                            def rgb(x,y): return int.from_bytes(data[(y*ww+x)*4:(y*ww+x+1)*4],"little")&0xffffff
                            return rgb(200,260)==0x87abd6 and rgb(240,260)==0x993311 and rgb(130,260)!=0x993311
                        wait(painted)
                region_pointer(*ends[1],2)
                wait(lambda:"MIME image/png" in log.read_text()[off:])
                assert "KEY 31 " not in log.read_text()[off:] and "BTN 272 " not in log.read_text()[off:]
            def raster(path=run/"out.png"):
                surface=cairo.cairo_image_surface_create_from_png(os.fsencode(path))
                try:
                    assert not cairo.cairo_surface_status(surface)
                    w,h=cairo.cairo_image_surface_get_width(surface),cairo.cairo_image_surface_get_height(surface)
                    stride=cairo.cairo_image_surface_get_stride(surface)
                    ptr=cairo.cairo_image_surface_get_data(surface)
                    return (w,h),b"".join(C.string_at(ptr+stride*y,w*4) for y in range(h))
                finally: cairo.cairo_surface_destroy(surface)
            if args.stress:
                def m():
                    proc=Path(f"/proc/{parent.pid}")
                    def value(key):
                        return int(re.search("^"+key+r":\s*(\d+)",(proc/"smaps_rollup").read_text(),re.M)[1])
                    drm={}
                    if gpu:
                        for f in (proc/"fdinfo").iterdir():
                            try: fields=dict(line.split(":",1) for line in f.read_text().splitlines() if ":" in line)
                            except FileNotFoundError: continue
                            client=fields.get("drm-client-id")
                            n=fields.get("drm-resident-vram") or fields.get("drm-memory-vram")
                            if client and n:
                                amount, unit=n.split()
                                drm.setdefault((fields.get("drm-pdev"),client),int(amount)*(1024 if unit=="MiB" else 1))
                    return (value("Pss"),value("Pss_Anon"),len(list((proc/"fd").iterdir())),sum(drm.values()) if drm else None)
                def phase(label):
                    print(name, label, m(), flush=True)
                def simple_snap():
                    off=len(log.read_text()); key(99)
                    wait(lambda:"SELECTION 1" in log.read_text()[off:] and "MIME image/png" in log.read_text()[off:])
                before=m()
                phase("baseline_PSS_KiB_Anon_KiB_FD_VRAM_KiB")
                peak=before[0]
                warm_vram=None
                for i in range(args.stress):
                    if args.region_stress and i%2: region(reverse=True)
                    else: simple_snap()
                    phase(f"shot_{i+1}"); now=m(); peak=max(peak,now[0])
                    if gpu and i==2: warm_vram=now[3]
                    if args.check_bound and gpu and i>=2:
                        # Clipboard publication can precede the live desktop's
                        # restore frame. Let submitted GPU imports retire, but
                        # never accept a new steady-state VRAM watermark.
                        wait(lambda:m()[3]==warm_vram)
                    off=len(log.read_text()); cmd("dump"); wait(lambda:"DUMP DONE" in log.read_text()[off:])
                    if i%3==2:
                        off=len(log.read_text()); key(48); wait(lambda:"KEY 48 1" in log.read_text()[off:]); cmd("text")
                        wait(lambda:"MIME text/plain" in log.read_text()[off:])
                        phase(f"replaced_{i+1}")
                time.sleep(.6)
                off=len(log.read_text()); key(48); wait(lambda:"KEY 48 1" in log.read_text()[off:]); cmd("text"); wait(lambda:"MIME text/plain" in log.read_text()[off:])
                phase("final_after_text")
                after=m()
                if args.check_bound:
                    assert max(after[0],peak)-before[0]<12288,(before,after,peak)
                    assert after[2]==before[2],(before,after)
                    if gpu: assert warm_vram is not None and after[3]==warm_vram,(warm_vram,after)
                return
            snap();wait(lambda:"TEXT CANCELED" in log.read_text())
            first=dump("dump",True)
            cmd("file-fd");wait(lambda:"FILE FD" in log.read_text() and (run/"out.png").read_bytes()==first)
            cmd("hold");wait(lambda:"HOLD" in log.read_text())
            # Reader has stalled on a 4 KB pipe: input, render, second capture still work.
            cmd("hide");wait(lambda:"HIDE" in log.read_text());snap()
            assert dump("drain",True)==first
            assert dump("dump",False)!=first
            # Compare the actual PNG bytes as pixels against the cursor-free
            # full screenshot. Texture, theme and any parent offset are unchanged.
            (fw,fh),full=raster()
            for reverse in [False,True]:
                region(reverse,change=True)
                off=len(log.read_text());cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                (rw,rh),part=raster()
                assert (rw,rh)==(501,151),(name,dims,rw,rh)
                start=full.find(part[:rw*4]); assert start>=0 and start%4==0,(name,"first row")
                assert all(full[start+y*fw*4:start+(y*fw+rw)*4]==part[y*rw*4:(y+1)*rw*4] for y in range(rh)),name
                # After the modal has gone the same client really is green.
                # This catches a stopped event loop as well as a stale client.
                snap()
                oo=len(log.read_text());cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[oo:])
                (ww,hh),live=raster(); i=(hh//3*ww+ww//4)*4
                assert int.from_bytes(live[i:i+4],"little")&0xffffff==0x27d36b
                recolor("993311")
            off=len(log.read_text()); begin_region(); region_pointer(220,225,1)
            if not (nested and gpu): send(parent,b"button 0 273 1\n")
            key(1);region_pointer(300,325,2)
            if not (nested and gpu): send(parent,b"button 0 273 0\n")
            key(46)
            wait(lambda:"KEY 46 1" in log.read_text()[off:])
            assert all(event not in log.read_text()[off:] for event in ["KEY 1 ","BTN 272 ","BTN 273 ","MIME image/png"])
            # A click alone also cancels, then ordinary Ctrl+S reaches the client.
            off=len(log.read_text()); begin_region(); region_pointer(225,225,1);region_pointer(225,225,2)
            keys([(29,1),(31,1),(31,0),(29,0)])
            wait(lambda:"KEY 31 0" in log.read_text()[off:])
            assert "KEY 31 1" in log.read_text()[off:] and "MIME image/png" not in log.read_text()[off:]
            if not nested:
                # Clipping to both far edges should not discard the final pixel.
                # A physically stationary x with y motion selects a 1px column.
                for (ax,ay,bx,by) in [(0,0,dims[0]-1,dims[1]-1),(420,500,420,340)]:
                    off=len(log.read_text()); begin_region(); region_pointer(ax,ay,1)
                    region_pointer(bx,by,3);region_pointer(bx,by,2)
                    wait(lambda:"MIME image/png" in log.read_text()[off:])
                    off=len(log.read_text());cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                    size,data=raster(); assert size==(abs(ax-bx)+1,abs(ay-by)+1),(name,size)
                    # The desktop status panel may update between snapshots.
                    if ax==bx:
                        assert data==b"".join(full[(y*fw+ax)*4:(y*fw+ax+1)*4] for y in range(by,ay+1)),name
                # A deliberate drag out and back selects one pixel, unlike a bare click.
                off=len(log.read_text()); begin_region();region_pointer(240,260,1)
                region_pointer(241,260,3);region_pointer(240,260,2)
                wait(lambda:"MIME image/png" in log.read_text()[off:])
                off=len(log.read_text());cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                size,data=raster();assert size==(1,1) and data==full[(260*fw+240)*4:(260*fw+241)*4]
                off=len(log.read_text()); begin_region();region_pointer(200,225,1)
                send(parent,b"active 0\nactive 1\n")
                wait(lambda:"KENTER root" in log.read_text()[off:])
                region_pointer(300,375,2);key(46);wait(lambda:"KEY 46 1" in log.read_text()[off:])
                # Focus re-entry re-offers the existing selection, so compare
                # its payload rather than counting MIME announcements.
                off=len(log.read_text()); cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                assert raster()==(size,data)
            # Restore full image for the delayed / abandoned transfer cases below.
            snap()
            cmd("abandon");key(48);wait(lambda:"KEY 48 1" in log.read_text())
            cmd("text");wait(lambda:log.read_text().count("MIME text/plain")>=2)
            if not nested:
                # A screenshot service and selection on the same display
                # continue to work after the KMS output object was replaced.
                off=len(log.read_text())
                begin_region(); region_pointer(225,225,1)
                wait(lambda:"KEY 29 0" in log.read_text()[off:])
                send(parent,b"drop-output\nactive 0\nactive 1\nnew-output 800 600\n")
                wait(lambda:"KENTER root" in log.read_text()[off:])
                region_pointer(300,375,2);key(46);wait(lambda:"KEY 46 1" in log.read_text()[off:])
                assert "MIME image/png" not in log.read_text()[off:]
                snap()
                assert dump("dump",False) != first
            if not nested:
                # The old image must survive an accepted slow transfer,
                # then both reference and compositor write FD disappear at its
                # deadline even though the receiver keeps its read FD open.
                pfd=Path(f"/proc/{parent.pid}/fd")
                def open_pngs():
                    n=0
                    for fd in pfd.iterdir():
                        try: n+=os.readlink(fd).startswith("/memfd:rift-clipboard-png")
                        except FileNotFoundError: pass
                    return n
                off=len(log.read_text()); cmd("hold")
                wait(lambda:"HOLD" in log.read_text()[off:])
                off=len(log.read_text());key(48); wait(lambda:"KEY 48 1" in log.read_text()[off:])
                cmd("text");wait(lambda:"MIME text/plain" in log.read_text()[off:])
                assert open_pngs()==1  # only the accepted transfer owns it
                wait(lambda:open_pngs()==0)
                off=len(log.read_text());cmd("drain");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                assert 0 < (run/"out.png").stat().st_size <= 4096
            assert "screenshot unavailable" not in (clog if nested else plog).read_text()
            if nested and gpu:
                # The virtual parent logs every submitted child buffer (B).
                time.sleep(.2);n=plog.read_text().count("\nB ");time.sleep(.25)
                assert plog.read_text().count("\nB ")==n
            print("PASS",name,dims,len(first),"bytes; full and cropped PNGs, frozen client recolor, exact reverse drag, modal cancel, normal shortcuts and clipboard transfers",flush=True)
        except Exception:
            for log in logs: print(log.name,log.read_text(errors="replace")[-3500:])
            raise
        finally:
            for p in reversed(ps):
                if p.poll() is None: p.terminate()
                try: p.wait(timeout=2)
                except sp.TimeoutExpired:p.kill();p.wait()
    case("native-fixture-pixman",False,False)
    if not args.stress: case("nested-pixman",True,False)
    if args.node:
        case("native-fixture-vulkan",False,True)
        if not args.stress: case("nested-vulkan",True,True)
