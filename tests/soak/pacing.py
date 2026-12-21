"""Private real Kitty + less. Use a disposable seat, home, IPC and render node only."""
import argparse
import os,subprocess as sp,statistics as st,math,time,re,threading,struct,signal,json
from pathlib import Path
import tempfile
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("baseline",type=Path,help="build directory containing rift and rift-native-fixture")
parser.add_argument("candidate",type=Path)
parser.add_argument("parent",type=Path,help="rift-qa-parent from build-parent.sh")
parser.add_argument("--render-node",type=Path,help="optional numbered render node for Vulkan")
parser.add_argument("--mode",choices=("fixture","nested"),action="append")
parser.add_argument("--renderer",choices=("vulkan","pixman"),action="append")
parser.add_argument("--seconds",type=float,default=18)
parser.add_argument("--refresh-mhz",type=int,default=60000,help="nested headless timer only")
args=parser.parse_args()
if not __debug__: parser.error("run without -O; acceptance checks use assert")
if not 1<=args.seconds<=120 or not 60000<=args.refresh_mhz<=260000: parser.error("duration or refresh outside safe range")
args.parent=args.parent.resolve()
watch=args.parent.with_name("rift-qa-pacing-watch.so")
if not watch.is_file(): parser.error("build the QA parent and observer first")
if args.render_node and (not re.fullmatch(r"/dev/dri/renderD[0-9]{3}",str(args.render_node))
                        or not 128<=int(args.render_node.name[7:])<=255):
    parser.error("only numbered render nodes are supported")
for path in (args.baseline,args.candidate):
    if not (path/"rift").is_file(): parser.error("missing Rift build")
    if (args.mode is None or 'fixture' in args.mode) and not (path/'rift-native-fixture').is_file():
        parser.error("missing private native fixture; build with tests enabled")

def run(mode,renderer,phase):
    q=Path(tempfile.mkdtemp(prefix="rift-fp-kitty-")); home=q/"home"; home.mkdir()
    run=q/"run";run.mkdir(mode=0o700);cfg=home/"cfg"/"rift";cfg.mkdir(parents=True)
    (cfg/"widgets.lua").write_text('return {{text="bench"}}')
    (cfg/"style.lua").write_text('return {animations={focus="pulse"}}')
    env=dict(PATH="/usr/bin",LANG="C.UTF-8",HOME=str(home),XDG_RUNTIME_DIR=str(run),
        XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(home/"cache"),XDG_DATA_HOME=str(home/"data"),
        XDG_DATA_DIRS=str(home/"empty"),RIFT_RENDERER=renderer,LIBSEAT_BACKEND="seatd",SEATD_SOCK=str(run/"no-seat"),
        LD_LIBRARY_PATH=os.getenv("LD_LIBRARY_PATH",""),LIBGL_ALWAYS_SOFTWARE="1",
        DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-bus"),DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
        VK_DRIVER_FILES=os.getenv("VK_DRIVER_FILES") or ":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json"))),SHELL="/bin/sh")
    env["RIFT_QA_REFRESH_MHZ"]=str(args.refresh_mhz)
    base=(args.baseline if phase=="before" else args.candidate).resolve()
    processes=[]
    def spawn(name,cmd,e):
        with (q/(name+".log")).open('wb') as f:p=sp.Popen(cmd,env=e,stdin=sp.PIPE,stdout=f,stderr=f,start_new_session=True)
        processes.append(p);return p
    def wait(fn):
        lim=time.monotonic()+7
        while time.monotonic()<lim:
            if fn():return
            assert all(p.poll() is None for p in processes),(q,[p.poll() for p in processes])
            time.sleep(.015)
        raise TimeoutError(q)
    def send(proc,s):proc.stdin.write(s);proc.stdin.flush()
    try:
        private=dict(env)
        if mode=="nested":
            host=spawn("parent",[args.parent],dict(env,RIFT_QA_AXIS="1",**({"RIFT_QA_RENDER_NODE":str(args.render_node)} if renderer=="vulkan" else {})))
            wait(lambda:(run/"qa-outer").is_socket());private["WAYLAND_DISPLAY"]=str(run/"qa-outer")
        direct=mode=="fixture"
        wm=spawn("rift",([base/"rift-native-fixture","--native"] if direct else [base/"rift"]),
                 dict(private,LD_PRELOAD=str(watch),RIFT_FRAME_TRACE="1",**({"RIFT_QA_HEADLESS_RENDER_NODE":str(args.render_node)} if direct and renderer=="vulkan" else {})))
        inner=dict(env,WAYLAND_DISPLAY=str(run/f"rift-{wm.pid}"));wait(lambda:Path(inner["WAYLAND_DISPLAY"]).is_socket())
        f=q/"text"; f.write_text(''.join(f'{i:06d}  scrolling a real document in Kitty + less\n' for i in range(50000)))
        cfgk=q/"kitty.conf";cfgk.write_text("linux_display_server wayland\nconfirm_os_window_close 0\nenable_audio_bell no\ncursor_blink_interval 0\nfont_size 12\n")
        kitty=spawn("kitty",["kitty","--config",str(cfgk),"less","--mouse","-X",str(f)],inner)
        time.sleep(.8);assert kitty.poll() is None,q
        if direct: send(wm,b"warp .35 .35\n")
        else: send(host,struct.pack("<BHH",0,0xC000|300,250))
        samples=[]; stop=threading.Event()
        # Match the selected render node. An unrelated GPU is not this workload's GPU.
        amd=Path('/sys/class/drm')/args.render_node.name/'device' if args.render_node else None
        if amd and not (amd/'gpu_busy_percent').is_file(): amd=None
        def sample():
            prev=None
            while not stop.is_set():
                try:
                    stat=Path(f"/proc/{wm.pid}/stat").read_text().rsplit(")",1)[1].split()
                    cpu=(int(stat[11])+int(stat[12]))/os.sysconf('SC_CLK_TCK');t=time.monotonic()
                    ram=Path(f"/proc/{wm.pid}/smaps_rollup").read_text()
                    vals={k:int(re.search(r'^'+k+r':\s+(\d+)',ram,re.M)[1])/1024 for k in ('Pss','Rss')}
                    if prev: vals['CPU_one_core_pct']=(cpu-prev[1])*100/(t-prev[0])
                    prev=t,cpu
                    if amd: vals['GPU_whole_card_pct']=int((amd/'gpu_busy_percent').read_text())
                    vals['when']=time.monotonic_ns();samples.append(vals)
                except (FileNotFoundError,ProcessLookupError): return
                stop.wait(.24)
        th=threading.Thread(target=sample,daemon=True);th.start()
        phases={}
        # Down on native; alternating traces in nested mode generate actual client wheel scrolls.
        start=time.monotonic_ns(); target=time.monotonic()
        dur=args.seconds
        while time.monotonic_ns()-start<dur*1e9:
            send(wm,b"scroll\n") if direct else send(host,b"\xfe")
            target+=.0125; time.sleep(max(0,target-time.monotonic()))

        phases['scroll']=[start,time.monotonic_ns()]
        time.sleep(.4); phases['idle']=[time.monotonic_ns(),0];time.sleep(.42);phases['idle'][1]=time.monotonic_ns()
        start=time.monotonic_ns()
        for i in range(4):
            k=spawn('other-'+str(i),["kitty","--config",str(cfgk),"sleep","30"],inner);time.sleep(.31);k.terminate();k.wait(3);processes.remove(k);time.sleep(.38)
        phases['motion']=[start,time.monotonic_ns()]
        stop.set();th.join();wm.terminate();assert wm.wait(5)==0
        log=(q/"rift.log").read_text();presents=[int(t) for t in re.findall(r"^QAP (\d+)",log,re.M)]
        assert re.search(r"QA pacing observed=\d+ lost=0",log), "missing or truncated observation"
        assert ("Vulkan renderer active" in log)==(renderer=="vulkan")
        metrics={}
        for name,(start,end) in phases.items():
            ts=[t for t in presents if start<=t<=end];ivals=sorted((b-a)/1e6 for a,b in zip(ts,ts[1:]))
            metrics[name]=dict(n=len(ivals),frames=len(ts),p=[round(ivals[math.ceil(len(ivals)*x)-1],3) for x in (.5,.95,.99,.999,1)] if ivals else [])
            for k in ("CPU_one_core_pct","GPU_whole_card_pct","Pss","Rss"):
                vv=[s[k] for s in samples if start<=s['when']<=end and k in s]
                if vv:metrics[name][k]=[round(st.median(vv),2),round(max(vv),2)]
        if metrics['scroll']['frames']<20:raise RuntimeError(('no real scroll updates',q,metrics))
        print(json.dumps(dict(mode=mode,renderer=renderer,phase=phase,dir=str(q),windows=phases,metrics=metrics)),flush=True)
    finally:
        if "stop" in locals(): stop.set()
        for p in reversed(processes):
            if p.poll() is None:
                try:os.killpg(p.pid,signal.SIGTERM);p.wait(2)
                except ProcessLookupError: pass
                except sp.TimeoutExpired: os.killpg(p.pid,signal.SIGKILL);p.wait()
for mode in args.mode or ("fixture","nested"):
    for renderer in args.renderer or (("vulkan","pixman") if args.render_node else ("pixman",)):
        if renderer=="vulkan" and not args.render_node: parser.error("Vulkan requires --render-node")
        for phase in ("before","after"): run(mode,renderer,phase)
