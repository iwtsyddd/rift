"""Private 1860x1000 parent -> actual Rift -> four real Kitty Wayland clients.
Usage: tiles.py PARENT RIFT [--render-node /dev/dri/renderD128] [--baseline]
No host display/seat/bus. --baseline asserts the old, anisotropic resize bug.
"""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import signal
import struct
import subprocess as sp
import tempfile
import time
from PIL import Image, ImageChops

if not __debug__:
    raise RuntimeError("run without -O")
ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument("parent", type=Path)
ap.add_argument("rift", type=Path)
ap.add_argument("--render-node")
ap.add_argument("--baseline", action="store_true")
ap.add_argument("--pacing", nargs="?", const="check", choices=("report","check"),
                help="measure wrapper commits and damage without capture; use 'report' for older binaries")
a = ap.parse_args()
q = Path(tempfile.mkdtemp(prefix="rift-tiles-"))
print(q, flush=True)
run, cfg = q/"run", q/"cfg"
run.mkdir(mode=0o700)
(cfg/"rift").mkdir(parents=True)
env = dict(PATH="/usr/bin", LANG="C.UTF-8", HOME=str(q),
           XDG_RUNTIME_DIR=str(run), XDG_CONFIG_HOME=str(cfg), XDG_CACHE_HOME=str(q/"cache"),
           XDG_DATA_HOME=str(q/"data"), XDG_DATA_DIRS=str(q/"empty"),
           DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
           DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-system-bus"),
           SHELL="/bin/sh", LIBGL_ALWAYS_SOFTWARE="1", MESA_SHADER_CACHE_DISABLE="true",
           RIFT_RENDERER="vulkan" if a.render_node else "pixman")
if "LD_LIBRARY_PATH" in os.environ: env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
if a.render_node:
    # Private XDG_DATA_DIRS intentionally hides host desktop applications;
    # tell the loader where the already installed GPU drivers are instead.
    icds = sorted(Path("/usr/share/vulkan/icd.d").glob("*.json"))
    assert icds, "no installed Vulkan ICD"
    env["VK_DRIVER_FILES"] = ":".join(map(str,icds))
(cf := q/"kitty.conf").write_text("linux_display_server wayland\nconfirm_os_window_close 0\n"
    "hide_window_decorations yes\nfont_size 14\nenable_audio_bell no\nsync_to_monitor no\n"
    "window_padding_width 0\nbackground #161616\ninactive_text_alpha 1\n")
# Exactly the same actual glyphs at a fixed terminal cell across all four
# windows. Color identifies a client even after a ghost has left the scene.
(rec := q/"term.py").write_text("""import os, sys, tty
n=sys.argv[1]
log=open(os.environ["HOME"]+"/"+n+".input","a",buffering=1)
assert os.environ["WAYLAND_DISPLAY"].split("/")[-1].startswith("rift-")
tty.setraw(0)
rgb={"a":"255;0;0","b":"0;255;0","c":"0;0;255","d":"255;255;0"}[n]
os.write(1, ("\\033[2J\\033[2;3H\\033[38;2;"+rgb+"mHgjpqHM\\033[0m\\033[?25l\\033[?1000h\\033[?1006h").encode())
print("ready",file=log)
while data:=os.read(0,512):
 print(repr(data),file=log)
 if data==b"x": break
""")
def cmd(n):
    return ["/usr/bin/kitty", "--config", str(cf), "--title", "Tile-"+n, "/usr/bin/python3", str(rec), n]
(cfg/"rift/keys.conf").write_text("terminal_command = "+" ".join(cmd("a"))+"\n")
(cfg/"rift/widgets.lua").write_text('return {{text="tiles"}}')
ps = []
def spawn(name, argv, e):
    with (q/(name+".log")).open("wb") as out:
        p = sp.Popen(argv, env=e, stdin=sp.PIPE, stdout=out, stderr=out, start_new_session=True)
    ps.append(p)
    return p
def wait(check, why):
    end = time.monotonic()+7
    while time.monotonic()<end:
        assert parent.poll() is None, (why, (q/"parent.log").read_text())
        if "wm" in globals(): assert wm.poll() is None, (why, (q/"rift.log").read_text())
        if v:=check(): return v
        time.sleep(.025)
    raise RuntimeError(why)
def send(data):
    parent.stdin.write(data); parent.stdin.flush()
def chord(k): send(bytes([253, k|128, k, 125]))
def click(x,y): send(struct.pack("<BHH",0,x,y))
def shot(region=None):
    cmd=["grim","-t","ppm"]
    if region:
        x,y,w,h=region; cmd+=["-g",f"{x},{y} {w}x{h}"]
    else: cmd+=["-o","HEADLESS-1"]
    data=sp.check_output(cmd+["-"],env=outer,timeout=4)
    return Image.open(io.BytesIO(data)).convert("RGB")
def info(im,n,full=True):
    r,g,b=im.split()
    if n=="a": v=ImageChops.subtract(r,ImageChops.lighter(g,b))
    if n=="b": v=ImageChops.subtract(g,ImageChops.lighter(r,b))
    if n=="c": v=ImageChops.subtract(b,ImageChops.lighter(r,g))
    if n=="d": v=ImageChops.subtract(ImageChops.darker(r,g),b)
    if full: v.paste(0,(0,0,im.width,28))
    # Exclude the colored outline as well as very faint subpixel fringes.
    mask=v.point([0]*100+[255]*156); box=mask.getbbox()
    return (box, mask.crop(box).size if box else None,
            hashlib.sha256(mask.crop(box).tobytes()).hexdigest()[:16] if box else None,
            v.getextrema()[1])
def ready(n):
    f=q/(n+".input")
    wait(lambda:f.exists() and "ready" in f.read_text(), "real kitty "+n)
def snapshot(tag):
    im=shot(); im.save(q/(tag+".png"))
    assert im.size==(1860,1000), im.size
    return {n:info(im,n) for n in "abcd"}
def close_trace(p,n,box,action,tag):
    # Keep the crop small: grim's PPM captures can catch actual intermediate
    # presentations during the normal short close. Include the centered zoom.
    x,y,r,b=box; region=(max(0,x-3),max(29,y-4),r-x+155,b-y+115)
    action(); start=time.monotonic(); samples=[]
    while time.monotonic()-start<1.6:
        im=shot(region); bounds,size,_,peak=info(im,n,False)
        gone=p.poll() is not None
        samples.append([round((time.monotonic()-start)*1000),gone,size,peak])
        if gone and 105<peak<240 and not (q/(tag+".png")).exists(): im.save(q/(tag+".png"))
        if gone and peak<65: break
    assert p.wait(2)==0 and samples[-1][-1]<65, (tag,samples)
    # The border may be chromatic elsewhere, but under these small private
    # crops the eventual frame must no longer contain the departing ink.
    time.sleep(.18)
    assert info(shot(region),n,False)[3] <= 20, (tag,"residual ink")
    report[tag]=samples
    return [s for s in samples if s[1] and s[2] and 105<s[3]<240]
def key(k): send(bytes([k|128,k]))
def measure_motion():
    # The parent measures actual child buffer commits; its virtual vblank is
    # not a physical scan-out or a keyboard-to-photon benchmark.
    (cfg/"rift/style.lua").write_text("return {animations={focus='pulse'}}")
    chord(19); time.sleep(.45)
    results = []
    def sample(kind, action, settle):
        # Main-thread CPU, not time spent by the app / GPU / test parent.
        runtime = Path(f"/proc/{wm.pid}/schedstat")
        cpu = int(runtime.read_text().split()[0])
        start = time.monotonic_ns()
        action()
        time.sleep(settle)
        stop = time.monotonic_ns()
        stamps = [(int(t),int(area)) for t,area in
                  re.findall(r"^D (\d+) (\d+)$", (q/"parent.log").read_text(), re.M)
                  if start <= int(t) < stop]
        assert stamps or kind == "idle", (kind,"no commits from Rift")
        results.append({"event":kind, "rift_main_cpu_ms":round((int(runtime.read_text().split()[0])-cpu)/1e6,3),
            "commits_ms_pixels":[[round((t-start)/1e6,2), area] for t,area in stamps]})
    for _ in range(8): sample("focus",lambda:chord(36),.24)
    for i in range(3):
        sample("close",lambda:chord(16),.49)
        assert clients["d"].wait(2)==0
        (q/"d.input").unlink()
        def open_d():
            clients["d"]=spawn("d-paced-"+str(i),cmd("d"),inner)
            ready("d")
        sample("open",open_d,.48)
    sample("idle",lambda:None,.42)
    assert not results[-1]["commits_ms_pixels"], "unexpected idle redraw"
    report["motion_samples"]=results
    if a.pacing == "check":
        # A pulse on one quarter tile must not repaint the other three.
        for r in results:
            if r["event"] == "focus":
                areas = sorted(area for _, area in r["commits_ms_pixels"])
                assert areas[len(areas)//2] < 1860*1000//2, ("full output for focus",areas)
    (cfg/"rift/style.lua").write_text("return {}")
    chord(19); time.sleep(.28)

report={"renderer":env["RIFT_RENDERER"], "baseline":a.baseline}
try:
    pe=dict(env)
    if a.pacing: pe["RIFT_QA_DAMAGE"]="1"
    if a.render_node: pe["RIFT_QA_RENDER_NODE"]=a.render_node
    parent=spawn("parent",[a.parent.resolve(),"1860x1000"],pe)
    wait(lambda:(run/"qa-outer").is_socket(),"private headless parent")
    outer=dict(env,WAYLAND_DISPLAY=str(run/"qa-outer"))
    wm_env=dict(outer)
    if a.pacing: wm_env["LD_PRELOAD"]=str(a.parent.resolve().with_name("rift-qa-exit-watch.so"))
    wm=spawn("rift",[a.rift.resolve()],wm_env); sock=run/("rift-"+str(wm.pid))
    wait(lambda:sock.is_socket() and "1860x1000" in (q/"parent.log").read_text(),"private Rift")
    if a.render_node: assert "Vulkan renderer active" in (q/"rift.log").read_text()
    inner=dict(env,WAYLAND_DISPLAY=str(sock))
    chord(28); ready("a"); time.sleep(.4)
    ref=snapshot("one")["a"]; assert ref[1] and ref[3]>245,ref
    clients={}
    for n in "bcd":
        clients[n]=spawn(n,cmd(n),inner); ready(n); time.sleep(.32)
        # A child writing "ready" is not a presentation of its glyphs.
        wait(lambda:info(shot(),n)[3]>245,"new Kitty pixels "+n)
        state=snapshot({"b":"two","c":"three","d":"four"}[n])
        if not a.baseline:
            assert all(state[k][1:3]==ref[1:3] for k in "abcd" if state[k][0]), (ref,state)
        if n=="c" and not a.baseline:
            assert state["c"][0][0]<930 and state["c"][0][1]>490 and state["b"][0][1]<100
    report["four"]={n:state[n][:3] for n in "abcd"}
    if not a.baseline: assert state["d"][0][0]>930 and state["d"][0][1]>490
    # Stop only our private Kitty B (including its Wayland dispatch). Close
    # D by Rift's normal shortcut; close C by pressing x in its terminal.
    if a.pacing: measure_motion()
    slow=clients["b"]; slow.send_signal(signal.SIGSTOP)
    dframes=close_trace(clients["d"],"d",state["d"][0],lambda:chord(16),"close-shortcut")
    if not a.baseline: assert dframes,report["close-shortcut"]
    time.sleep(.28)
    third=snapshot("three-after-close")
    cbox=third["c"][0]; click(cbox[0]+5,cbox[1]+4); time.sleep(.04)
    cframes=close_trace(clients["c"],"c",cbox,lambda:key(45),"close-program")
    if not a.baseline: assert cframes,report["close-program"]
    time.sleep(.28)
    delayed=snapshot("stalled"); marker=delayed["b"]
    report["stalled"]={"before":state["b"][:3],"after":marker[:3]}
    if a.baseline:
        assert marker[1] and marker[1][1] > 1.6*state["b"][1][1], report["stalled"]
    else:
        assert marker[1:3]==state["b"][1:3], (state,delayed)
        # A click on a cell of the old buffer must reach B unchanged; one
        # below its committed height (newly exposed blank tile) must not.
        x,y=marker[0][:2]; off=(q/"b.input").stat().st_size
        click(x+5,y+4); click(x+5,840)
    slow.send_signal(signal.SIGCONT); time.sleep(.45)
    if not a.baseline:
        lines=(q/"b.input").read_text()[off:]
        assert len(re.findall(r"\\x1b\[<0;\d+;\d+M",lines))==1 and ";3;2M" in lines,lines
    restored=snapshot("restored"); assert restored["b"][1:3]==ref[1:3], (ref,restored)
    if not a.baseline:
        # Close rapidly during an explicit slow reflow. A custom uniform
        # scale should still run. Hold the ghost pose for reliable geometry.
        (cfg/"rift/style.lua").write_text("""return {animations={open='none',
          retile={duration_ms=1200,keyframes={{at=0},{at=.1,progress=.4},{at=.8,progress=.4},{at=1}}},
          close={duration_ms=750,keyframes={{at=0},{at=.08,opacity=.7,scale=.8},
            {at=.8,opacity=.7,scale=.8},{at=1,opacity=0,scale=.8}}}}}""")
        chord(19); time.sleep(.1)
        c=spawn("c-again",cmd("c"),inner); wait(lambda:info(shot(),"c")[0],"new C active")
        a_box=info(shot(),"a")[0]; click(a_box[0]+5,a_box[1]+4); time.sleep(.03)
        chord(16); time.sleep(.20)
        held=snapshot("custom-close-live")["a"]
        report["custom-ghost"]=[ref[1],held[1]]
        assert held[1] and all(abs(v0*.8-v1)<=2 for v0,v1 in zip(ref[1],held[1])),held
        time.sleep(.8); assert info(shot(),"a")[0] is None
        # Explicit no-motion style must remove the ghost immediately.
        (cfg/"rift/style.lua").write_text("return {animations={close='none',open='none',retile='none'}}")
        chord(19); time.sleep(.12)
        cbox=info(shot(),"c")[0]; click(cbox[0]+4,cbox[1]+4); time.sleep(.03)
        frames=close_trace(c,"c",cbox,lambda:chord(16),"close-disabled")
        assert not frames,frames
    if a.pacing:
        # B remains mapped. Its teardown generates normal xdg unmap events
        # but must not upload status-panel textures after the loop returns.
        wm.terminate(); assert wm.wait(3)==0
        count=re.search(r"^QA post-loop uploads: (\d+)$",(q/"rift.log").read_text(),re.M)
        assert count,"missing exit accounting"
        report["post_loop_uploads"]=int(count[1])
        if a.pacing=="check": assert report["post_loop_uploads"]==0,report["post_loop_uploads"]
    report["passed"]=True
    print(json.dumps(report),flush=True)
finally:
    if "slow" in globals() and slow.poll() is None: slow.send_signal(signal.SIGCONT)
    for p in reversed(ps):
        if p.poll() is None:
            p.terminate()
            try:p.wait(2)
            except sp.TimeoutExpired:p.kill();p.wait()
    (q/"report.json").write_text(json.dumps(report,indent=2))
