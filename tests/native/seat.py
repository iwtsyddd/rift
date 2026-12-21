"""Private headless output with synthetic wlroots devices (no real seat or parent)."""
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

if not __debug__:
    raise RuntimeError("run without -O: assertions enforce the checks")

fixture = Path(sys.argv[1]).resolve()
render_node = sys.argv[3] if len(sys.argv)==4 and sys.argv[2]=="--render-node" else None
if len(sys.argv)!=2 and not render_node: raise SystemExit("fixture [--render-node /dev/dri/renderDNNN]")
renderer = "vulkan" if render_node else "pixman"
qa = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="rift-native-test-") as tmp:
    run = Path(tmp)
    env = dict(PATH=os.environ["PATH"], LANG="C.UTF-8", HOME=tmp,
               XDG_RUNTIME_DIR=tmp, XDG_CONFIG_HOME=str(run/"cfg"), XDG_CACHE_HOME=str(run/"cache"),
               XDG_DATA_HOME=str(run/"data"), XDG_DATA_DIRS=str(run/"empty"), RIFT_RENDERER="pixman",
               LIBSEAT_BACKEND="seatd", SEATD_SOCK=str(run/"no-seat"),
               DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-system-bus"),
               DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run/"no-session-bus"))
    if render_node:
        env.update(RIFT_QA_RENDER_NODE=render_node,RIFT_RENDERER=renderer,
                   VK_DRIVER_FILES=":".join(map(str,Path("/usr/share/vulkan/icd.d").glob("*.json"))))
    if "LD_LIBRARY_PATH" in os.environ:
        env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
    cfg = run/"cfg/rift"
    cfg.mkdir(parents=True)
    (cfg/"rift.conf").write_text("xkb_layout=us,ru\nxkb_options=grp:alt_shift_toggle\n")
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
    children = []
    def start(name, argv, e):
        with (run/name).open("wb") as out:
            p = sp.Popen(argv,stdin=sp.PIPE,stdout=out,stderr=out,env=e)
        children.append(p)
        return p
    def log(name):
        return (run/name).read_text(errors="replace") if (run/name).exists() else ""
    def wait(fn, proc=None, log_name="server"):
        end=time.monotonic()+3
        while time.monotonic()<end:
            if fn(): return
            assert (proc or p).poll() is None, log(log_name)
            time.sleep(.015)
        raise AssertionError("event not observed")
    def commands(*lines):
        for line in lines: p.stdin.write((line+"\n").encode())
        p.stdin.flush()
    def key(code, value, device=0):
        commands(f"key {device} {code} {value}")
    def tap(code):
        key(code,1); key(code,0)
    def event(row, offset=0):
        wait(lambda: row+"\n" in log("a")[offset:])
    try:
        blocked = start("no-keyboard",[fixture,"--native"],dict(env,RIFT_FIXTURE_NO_KEYBOARD="1"))
        assert blocked.wait(timeout=3)==1 and "no usable keyboard" in log("no-keyboard")
        assert not (run/f"rift-{blocked.pid}").exists()
        print("PASS seat without a keyboard fails cleanly and releases its socket")
        p = start("server",[fixture,"--native"],dict(env,RIFT_TRACE_WINDOWS="1",RIFT_TRACE_LIFECYCLE="1"))
        socket=run/f"rift-{p.pid}"
        wait(lambda: socket.is_socket() and "WAYLAND_DISPLAY="+socket.name in log("server"))
        # Query via the compositor's socket rather than peeking into another PID.
        cli=fixture.with_name("rift")
        for display in [socket.name,str(socket)]:
            stat=sp.run([cli,"--stats"],env=dict(env,WAYLAND_DISPLAY=display),capture_output=True,text=True,timeout=4)
            assert stat.returncode==0 and f"Rift PID {p.pid} | renderer {renderer} | PSS " in stat.stdout,stat
            assert int(stat.stdout.split("(")[1].split()[0])>0
            if render_node:
                assert "VRAM resident (DRM) unavailable" not in stat.stdout,stat
            else:
                assert "VRAM resident (DRM) unavailable" in stat.stdout,stat
        alias=run/"rift-1"; alias.symlink_to(socket)
        stat=sp.run([cli,"--stats"],env=dict(env,WAYLAND_DISPLAY=alias.name),capture_output=True,text=True,timeout=4)
        assert stat.returncode!=0 and not stat.stdout
        print("PASS per-session PSS query and mismatched socket identity rejection")
        app=start("a",[run/"client","probe","990000"],dict(env,WAYLAND_DISPLAY=str(socket)))
        event("KENTER root"); event("CAP 3")
        # Test the real grouped-keyboard/seat path with fake libinput devices.
        # Neither the active TTY nor host keyboard is ever opened.
        sys.path.insert(0,str(qa/"soak"))
        from key_repeat_checks import check_repeat
        def repeat_wait(ready, description):
            until=time.monotonic()+4
            while time.monotonic()<until:
                if result:=ready(): return result
                assert p.poll() is None, (description,log("server"))
                time.sleep(.015)
            raise AssertionError(description)
        def chord(code): key(125,1); tap(code); key(125,0)
        check_repeat(run,run,cfg,lambda c:key(c,1),lambda c:key(c,0),tap,chord,
                     repeat_wait,log,peers=("a",),client_env=dict(env,WAYLAND_DISPLAY=str(socket)))
        # A newly added member must not replace the configured group policy.
        (cfg/"style.lua").write_text("return {keyboard={repeat_rate=37,repeat_delay_ms=180}}")
        off=len(log("a")); chord(19); event("REPEAT 37 180",off)
        commands("add 1 1")
        (cfg/"style.lua").write_text("return {keyboard={repeat_rate=38,repeat_delay_ms=181}}")
        off=len(log("a")); chord(19); event("REPEAT 38 181",off)
        off=len(log("a")); commands("del 1 0")
        key(30,1,1);key(30,0,1);event("KEY 30 0",off)
        assert not any(row.startswith("REPEAT ") and row!="REPEAT 38 181" for row in log("a")[off:].splitlines())
        commands("add 1 0","del 1 1")
        (cfg/"style.lua").write_text("return {open_duration_ms=0,layout_duration_ms=0}")
        off=len(log("a"));chord(19);event("REPEAT 25 400",off)
        print("PASS native live repeat settings survive physical-member replacement")
        tap(30); event("SYM 30 a")
        key(56,1); key(42,1); key(42,0); key(56,0)
        tap(30); event("SYM 30 Cyrillic_ef")
        print("PASS native XKB layout and normal Wayland key delivery")
        # A compositor shortcut consumes both halves of the chord.
        off=len(log("a")); key(125,1); tap(3); key(125,0); event("KLEAVE",off)
        key(125,1); tap(2); key(125,0); event("KENTER root",off)
        assert not any(line.startswith(("KEY 125 ", "KEY 2 ", "KEY 3 ")) for line in log("a")[off:].splitlines())
        print("PASS native shortcut changes workspace without leaking its chord")
        commands("warp .6 .6","move 8 7","button 0 272 1","scroll","button 0 272 0")
        for marker in ["REL 8.0 7.0 8.0 7.0","BTN 272 1","AXIS 0 15.0","BTN 272 0"]:
            event(marker)
        print("PASS pointer absolute/relative motion, click, wheel and release")
        off=len(log("a"))
        commands("add 1 1","add 0 1","key 0 45 1","key 1 45 1","key 1 45 0","key 0 45 0",
                 "button 0 272 1","button 1 272 1","del 0 1","button 0 272 0")
        event("BTN 272 0",off)
        for marker in ["KEY 45 1","KEY 45 0","BTN 272 1","BTN 272 0"]:
            assert log("a")[off:].splitlines().count(marker)==1, marker
        print("PASS shared key and button lifetime across two devices")
        off=len(log("a"))
        commands("del 1 1","del 1 0"); event("CAP 1",off); event("KLEAVE",off)
        commands("add 1 0"); event("CAP 3",off); event("KENTER root",off)
        tap(16); event("KEY 16 1",off)
        print("PASS last keyboard removal and hotplug restore focus/capability")
        commands("reject-present")
        wait(lambda: "native presentation rejected" in log("server"))
        off=len(log("a")); commands("active 0"); event("KLEAVE",off)
        commands("key 0 17 1","key 0 17 0","button 0 272 1","button 0 272 0","move 9 9","active 1")
        event("KENTER root",off)
        assert "KEY 17 " not in log("a")[off:] and "BTN 272 " not in log("a")[off:] and "REL 9.0" not in log("a")[off:]
        print("PASS inactive seat suppresses input and refocuses on resume")
        # KDE/Qt can restore a saved maximized state before a first buffer.
        # It must not hide an existing tile, including when two startup hints
        # arrive in the opposite order. No real file manager or user config.
        def chord(code):
            key(125,1); tap(code); key(125,0)
        def peer(name, initial="normal"):
            return start(name,[run/"client",name,"aa6644",initial],dict(env,WAYLAND_DISPLAY=str(socket)))
        def mode(name, row, offset=0):
            wait(lambda: "MODE "+row+"\n" in log(name)[offset:])
        b=peer("restore-second","maximized")
        mode("restore-second","391x564 max=0 full=0 active=1")
        mode("a","391x564 max=0 full=0 active=0")
        # Plain drag on the seam grows the left tile, Mod+left swaps peers.
        commands("warp .5 .5","button 0 272 1","move 80 0","button 0 272 0")
        mode("a","471x564 max=0 full=0 active=0")
        mode("restore-second","311x564 max=0 full=0 active=1")
        off=len(log("server"))
        commands("warp .3 .5","key 0 125 1","button 0 272 1","warp .8 .5","button 0 272 0","key 0 125 0")
        wait(lambda: any(f" pid={app.pid} " in line and "target=485,32,311x564 " in line
                         for line in log("server")[off:].splitlines()))
        mode("a","311x564 max=0 full=0 active=1")
        off=len(log("server"))
        commands("warp .8 .5","key 0 125 1","button 0 272 1","warp .3 .5","button 0 272 0","key 0 125 0")
        wait(lambda: any(f" pid={app.pid} " in line and "target=4,32,471x564 " in line
                         and "active=1 " in line for line in log("server")[off:].splitlines()))
        off=len(log("restore-second"))
        commands("warp .6 .5","button 0 272 1","move -80 0","button 0 272 0",
                 "warp .8 .5","button 0 272 1","button 0 272 0")
        mode("restore-second","391x564 max=0 full=0 active=1",off)
        print("PASS real clients resize via unmodified seam and exchange tiles via Mod+left")
        # Float via Win+V, then the ordinary left button claims the edge.
        chord(47)
        mode("restore-second","533x381 max=0 full=0 active=1")
        def mark():
            return len(log("restore-second"))
        def observed(text, offset):
            wait(lambda: text+"\n" in log("restore-second")[offset:])
        def warp(x,y):
            commands(f"warp {x/800} {y/600}")
        def press():
            commands("button 0 272 1")
        def release():
            commands("button 0 272 0")
        def send(client, msg):
            client.stdin.write((msg+"\n").encode())
            client.stdin.flush()
        # A popup straddling a border still gets its own click.
        send(b,"seam")
        observed("COMMIT menu 48x32",0)
        off=mark(); warp(667,126); press(); release()
        wait(lambda: "ENTER menu " in log("restore-second")[off:])
        observed("BTN 272 0",off)
        send(b,"dismiss")
        observed("DISMISSED",off)
        # Grow top/left while preserving the original bottom-right corner.
        off=mark(); a_start=len(log("a")); warp(134,124); press()
        observed("RESIZING 1 533x381",off)
        commands("move -25 -17")
        observed("COMMIT root 558x398",off)
        release()
        observed("RESIZING 0 558x398",off)
        wait(lambda: any(f" pid={b.pid} " in line and "target=108,106,558x398 " in line
                         for line in log("server").splitlines()))
        # Fixed width disables the side handle, while the bottom edge clamps
        # at the app's max height and never escapes the work area.
        send(b,"limits 558 300 558 440")
        observed("LIMITS",off)
        off=mark(); warp(350,503); press()
        observed("RESIZING 1 558x398",off)
        commands("move 0 450")
        observed("COMMIT root 558x440",off)
        # Switching away ends the drag; its later release doesn't reach the
        # client or turn into a live resize on reactivation.
        commands("active 0")
        observed("RESIZING 0 558x440",off)
        commands("active 1")
        observed("CAP 3",off)
        send(b,"sync")
        observed("SYNC",off)
        release()
        assert "BTN " not in log("restore-second")[off:] and "BTN " not in log("a")[a_start:]
        # Body clicks and right-button app actions are still ordinary events.
        off=mark(); warp(350,350); press(); release()
        observed("BTN 272 0",off)
        commands("button 0 273 1","button 0 273 0")
        observed("BTN 273 0",off)
        send(b,"limits 0 0 0 0")
        observed("LIMITS",off)
        off=mark(); chord(47)
        mode("restore-second","391x564 max=0 full=0 active=1",off)
        print("PASS floating corner/edge drag, client limits, popup and seat-loss isolation")
        # A regular post-map request or shortcut remains exclusive.
        mark=len(log("restore-second")); b.stdin.write(b"maximize\n"); b.stdin.flush()
        mode("restore-second","800x572 max=1 full=0 active=1",mark)
        c=peer("behind")
        wait(lambda: "COMMIT root" in log("behind"))
        assert "KENTER root" not in log("behind")
        chord(16); assert b.wait(timeout=3)==0
        send(c,"quit"); assert c.wait(timeout=3)==0
        # Move to an empty workspace. The first client may recover its size,
        # but a subsequent regular tile must not be hidden behind that hint.
        chord(3)
        first=peer("restore-first","maximized")
        mode("restore-first","800x572 max=1 full=0 active=1")
        second=peer("ordinary")
        mode("restore-first","391x564 max=0 full=0 active=0")
        mode("ordinary","391x564 max=0 full=0 active=1")
        mark=len(log("ordinary")); chord(33)
        mode("ordinary","800x600 max=0 full=1 active=1",mark)
        mark=len(log("ordinary")); chord(33)
        mode("ordinary","391x564 max=0 full=0 active=1",mark)
        chord(16); assert second.wait(timeout=3)==0
        chord(16); assert first.wait(timeout=3)==0
        chord(2)
        print("PASS restored maximize tiles in both opening orders; explicit maximize/fullscreen/close still work")
        trace = [line for line in log("server").splitlines() if line.startswith("rift-window ")]
        assert any(line.startswith("rift-window map ") and f" pid={b.pid} " in line and
                   "target=405,32,391x564 " in line for line in trace)
        assert any(line.startswith("rift-window wm-close ") and f" pid={b.pid} " in line for line in trace)
        assert all("restore-second" not in line and "rift.lifecycle-probe" not in line for line in trace)
        assert len(trace) <= 257
        print("PASS opt-in window trace identifies layout and shortcuts without title or app ID")
        off=len(log("a")); key(29,1); key(56,1); tap(60)
        wait(lambda:"switch 2" in log("server"))
        # Exercise only the fixture's VT callback, never a kernel operation.
        assert "KEY 60 " not in log("a")[off:]
        key(29,0); key(56,0)
        # Reproduce the observed KMS teardown *before* libseat announces
        # inactivity. Existing clients, PID and WAYLAND_DISPLAY must survive.
        off=len(log("a")); life_at=len(log("server"))
        commands("drop-output")
        event("KLEAVE",off); event("CAP 2",off)
        wait(lambda: "output detached" in log("server")[life_at:])
        assert "seat active=0" not in log("server")[life_at:]
        tap(46); commands("warp .6 .6","button 0 272 1","button 0 272 0")
        stat=sp.run([cli,"--stats"],env=dict(env,WAYLAND_DISPLAY=socket.name),capture_output=True,text=True,timeout=4)
        assert f"Rift PID {p.pid} | renderer {renderer} | PSS " in stat.stdout
        commands("active 0","new-output 960 640")
        wait(lambda: "ack new-output 960 640" in log("server")[life_at:])
        assert "output restored" not in log("server")[life_at:]
        commands("active 1")
        mode("a","952x604 max=0 full=0 active=1",off)
        event("KENTER root",off); event("CAP 3",off)
        assert "KEY 46 " not in log("a")[off:] and "BTN 272 " not in log("a")[off:]
        off=len(log("a")); tap(19)
        commands("warp .6 .6","button 0 272 1","button 0 272 0")
        event("KEY 19 1",off); event("BTN 272 1",off)
        print("PASS destroyed connector before VT pause preserves clients and stats; new mode and input restored")
        # Also handle new_output arriving after active, as with a later hotplug.
        life_at=len(log("server"))
        commands("active 0","drop-output","active 1")
        wait(lambda: "ack active 1" in log("server")[life_at:])
        assert "output restored" not in log("server")[life_at:]
        commands("new-output 800 600")
        wait(lambda: "output restored" in log("server")[life_at:])
        key(29,1); key(56,1); key(1,1)
        assert p.wait(timeout=3)==0 and not socket.exists()
        life=[line for line in log("server").splitlines() if line.startswith("rift-lifecycle ")]
        assert "rift-lifecycle request-vt target=2" in life
        assert "rift-lifecycle seat active=0" in life and "rift-lifecycle seat active=1" in life
        assert life[-2:]==["rift-lifecycle exit reason=native-emergency-shortcut","rift-lifecycle event-loop-stopped"],life
        q=start("signals",[fixture,"--native"],dict(env,RIFT_TRACE_LIFECYCLE="1"))
        wait(lambda: "WAYLAND_DISPLAY=rift-"+str(q.pid) in log("signals"), q, "signals")
        q.terminate()
        assert q.wait(timeout=3)==0 and "rift-lifecycle exit reason=sigterm" in log("signals")
        gone=start("backend-loss",[fixture,"--native"],dict(env,RIFT_TRACE_LIFECYCLE="1"))
        wait(lambda: "WAYLAND_DISPLAY=rift-"+str(gone.pid) in log("backend-loss"), gone, "backend-loss")
        gone.stdin.write(b"drop-backend\n"); gone.stdin.flush()
        assert gone.wait(timeout=3)==1 and "exit reason=backend-destroyed" in log("backend-loss")
        print("PASS VT dispatch and explicit termination: shortcut, SIGTERM and nonrecoverable backend destruction")
    except Exception:
        print("server:",log("server"),"client:",log("a"),"restore-second:",log("restore-second"),file=sys.stderr)
        raise
    finally:
        for proc in reversed(children):
            if proc.poll() is None:
                proc.terminate()
                try: proc.wait(timeout=2)
                except sp.TimeoutExpired: proc.kill(); proc.wait()
