"""Private native-fixture and real nested Rift Eidos D-Bus + pixels + clicks."""
import ctypes as C
import ctypes.util
import os
from pathlib import Path
import re
import shutil
import struct
import zlib
import subprocess as sp
import sys
import tempfile
import time

# Always create a separate private bus, even when a caller forgot dbus-run-session.
if "--private-bus-child" not in sys.argv:
    os.execvp("dbus-run-session", ["dbus-run-session", "--", sys.executable,
              __file__, *sys.argv[1:], "--private-bus-child"])
fixture, rift = map(lambda p: Path(p).resolve(),sys.argv[1:3])
node=sys.argv[sys.argv.index("--node")+1] if "--node" in sys.argv else None
assert node is None or re.fullmatch(r"/dev/dri/renderD[0-9]{3}",node)
assert __debug__ and os.environ.get("DBUS_SESSION_BUS_ADDRESS")
qa=Path(__file__).resolve().parent
TRAY = r"""
#include <systemd/sd-bus.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define I "org.kde.StatusNotifierItem"
#define P "/StatusNotifierItem"
#define W "org.kde.StatusNotifierWatcher"
#define N "org.freedesktop.Notifications"
#define M "com.canonical.dbusmenu"
#define MP "/Menu"
static int status(sd_bus*b,const char*p,const char*i,const char*k,sd_bus_message*r,void*d,sd_bus_error*e) {
    return sd_bus_message_append(r,"s","Active");
}
static int pix(sd_bus*b,const char*p,const char*i,const char*k,sd_bus_message*m,void*d,sd_bus_error*e) {
    unsigned char px[32*32*4];
    for(int i=0;i<32*32;i++) {px[4*i]=255;px[4*i+1]=0x17;px[4*i+2]=0xed;px[4*i+3]=0x43;}
    assert(sd_bus_message_open_container(m,'a',"(iiay)")>=0);
    assert(sd_bus_message_open_container(m,'r',"iiay")>=0);
    assert(sd_bus_message_append(m,"ii",32,32)>=0);
    assert(sd_bus_message_append_array(m,'y',px,sizeof(px))>=0);
    assert(sd_bus_message_close_container(m)>=0);
    return sd_bus_message_close_container(m);
}
static int action(sd_bus_message*m,void*d,sd_bus_error*e) {
    int x,y; assert(sd_bus_message_read(m,"ii",&x,&y)>0);
    printf("%s %d %d\n",sd_bus_message_get_member(m),x,y); fflush(stdout);
    return sd_bus_reply_method_return(m,"");
}
static int menu_prop(sd_bus*b,const char*p,const char*i,const char*k,sd_bus_message*m,void*d,sd_bus_error*e) {
    return sd_bus_message_append(m,"o",MP);
}
#define OK(x) assert((x)>=0)
static int about(sd_bus_message*m,void*d,sd_bus_error*e) {
    return sd_bus_reply_method_return(m,"b",0);
}
static int layout(sd_bus_message*m,void*d,sd_bus_error*e) {
    sd_bus_message* reply=NULL;
    OK(sd_bus_message_new_method_return(m,&reply));
    OK(sd_bus_message_append(reply,"u",1));
    OK(sd_bus_message_open_container(reply,'r',"ia{sv}av"));
    OK(sd_bus_message_append(reply,"i",0));
    OK(sd_bus_message_open_container(reply,'a',"{sv}"));
    OK(sd_bus_message_close_container(reply));
    OK(sd_bus_message_open_container(reply,'a',"v"));
    for(int n=0;n<3;++n) {
        int id=n==0?101:n==1?103:102;
        OK(sd_bus_message_open_container(reply,'v',"(ia{sv}av)"));
        OK(sd_bus_message_open_container(reply,'r',"ia{sv}av"));
        OK(sd_bus_message_append(reply,"i",id));
        OK(sd_bus_message_open_container(reply,'a',"{sv}"));
        OK(sd_bus_message_open_container(reply,'e',"sv"));
        if(id==103) OK(sd_bus_message_append(reply,"sv","type","s","separator"));
        else OK(sd_bus_message_append(reply,"sv","label","s",id==101?"First entry":"Disabled entry"));
        OK(sd_bus_message_close_container(reply));
        OK(sd_bus_message_open_container(reply,'e',"sv"));
        OK(sd_bus_message_append(reply,"sv","enabled","b",id==101));
        OK(sd_bus_message_close_container(reply));
        OK(sd_bus_message_close_container(reply));
        OK(sd_bus_message_open_container(reply,'a',"v"));
        OK(sd_bus_message_close_container(reply));
        OK(sd_bus_message_close_container(reply));
        OK(sd_bus_message_close_container(reply));
    }
    OK(sd_bus_message_close_container(reply));
    OK(sd_bus_message_close_container(reply));
    OK(sd_bus_send(NULL,reply,NULL));
    sd_bus_message_unref(reply);
    puts("LAYOUT");fflush(stdout);
    return 1;
}
static int event(sd_bus_message*m,void*d,sd_bus_error*e) {
    int32_t id;const char* action;
    assert(sd_bus_message_read(m,"is",&id,&action)>0);
    printf("MENU %d %s\\n",id,action);fflush(stdout);
    return sd_bus_reply_method_return(m,"");
}
static int invoked(sd_bus_message*m,void*d,sd_bus_error*e) {
    uint32_t id; const char*key;
    assert(sd_bus_message_read(m,"us",&id,&key)>0);
    printf("INVOKED %u %s\n",id,key);fflush(stdout);return 0;
}
static int closed(sd_bus_message*m,void*d,sd_bus_error*e) {
    uint32_t id,why;assert(sd_bus_message_read(m,"uu",&id,&why)>0);
    printf("CLOSED %u %u\n",id,why);fflush(stdout);return 0;
}
int main(int argc,char** argv) {
    sd_bus* bus=NULL;
    assert(sd_bus_open_user(&bus)>=0);
    if(argc>1 && strcmp(argv[1],"compete")==0) {
        assert(sd_bus_request_name(bus,W,0)>0);
        assert(sd_bus_request_name(bus,N,0)>0);
        const char* owner=NULL;
        assert(sd_bus_get_unique_name(bus,&owner)>=0);
        printf("OWNER %s\n",owner);fflush(stdout);
        for(;;) {int r=sd_bus_process(bus,NULL);if(r<0)return 1;if(r==0)assert(sd_bus_wait(bus,1000000)>=0);}
    }

    const sd_bus_vtable t[]={SD_BUS_VTABLE_START(0),
        SD_BUS_PROPERTY("Status","s",status,0,SD_BUS_VTABLE_PROPERTY_CONST),
        SD_BUS_PROPERTY("IconPixmap","a(iiay)",pix,0,SD_BUS_VTABLE_PROPERTY_CONST),
        SD_BUS_METHOD("Activate","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("ContextMenu","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    const sd_bus_vtable t_with_menu[]={SD_BUS_VTABLE_START(0),
        SD_BUS_PROPERTY("Status","s",status,0,SD_BUS_VTABLE_PROPERTY_CONST),
        SD_BUS_PROPERTY("IconPixmap","a(iiay)",pix,0,SD_BUS_VTABLE_PROPERTY_CONST),
        SD_BUS_PROPERTY("Menu","o",menu_prop,0,SD_BUS_VTABLE_PROPERTY_CONST),
        SD_BUS_METHOD("Activate","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("ContextMenu","ii","",action,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    const sd_bus_vtable menu[]={SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("AboutToShow","i","b",about,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("GetLayout","iias","u(ia{sv}av)",layout,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Event","isvu","",event,SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_VTABLE_END};
    assert(sd_bus_add_object_vtable(bus,NULL,P,I,argc>1?t_with_menu:t,NULL)>=0);
    if(argc>1) assert(sd_bus_add_object_vtable(bus,NULL,MP,M,menu,NULL)>=0);
    assert(sd_bus_match_signal(bus,NULL,N,"/org/freedesktop/Notifications",N,"ActionInvoked",invoked,NULL)>=0);
    assert(sd_bus_match_signal(bus,NULL,N,"/org/freedesktop/Notifications",N,"NotificationClosed",closed,NULL)>=0);
    sd_bus_error er=SD_BUS_ERROR_NULL;
    assert(sd_bus_call_method(bus,W,"/StatusNotifierWatcher",W,"RegisterStatusNotifierItem",&er,NULL,"s",P)>=0);
    puts("READY"); fflush(stdout);
    for(;;) {int r=sd_bus_process(bus,NULL);if(r<0)return 1;if(r==0)assert(sd_bus_wait(bus,1000000)>=0);}
}
"""

cairo=C.CDLL(ctypes.util.find_library("cairo"))
cairo.cairo_image_surface_create_from_png.argtypes=[C.c_char_p]
cairo.cairo_image_surface_create_from_png.restype=C.c_void_p
for method in ("surface_status","image_surface_get_width","image_surface_get_height","image_surface_get_stride","image_surface_get_data","surface_destroy"):
    fn=getattr(cairo,"cairo_"+method);fn.argtypes=[C.c_void_p]
cairo.cairo_image_surface_get_data.restype=C.c_void_p
def pixels(path):
    s=cairo.cairo_image_surface_create_from_png(os.fsencode(path))
    try:
        assert not cairo.cairo_surface_status(s)
        w,h=cairo.cairo_image_surface_get_width(s),cairo.cairo_image_surface_get_height(s)
        stride=cairo.cairo_image_surface_get_stride(s);base=cairo.cairo_image_surface_get_data(s)
        return w,h,[[C.c_uint32.from_address(base+y*stride+x*4).value & 0xFFFFFF for x in range(w)] for y in range(h)]
    finally:cairo.cairo_surface_destroy(s)

with tempfile.TemporaryDirectory(prefix="rift-eidos-desktop-") as tmp:
    root=Path(tmp)
    proto=Path(sp.check_output(["pkg-config","--variable=pkgdatadir","wayland-protocols"],text=True).strip())
    for xml,stem,hdr in [("stable/xdg-shell/xdg-shell.xml","xdg","xdg-shell-client-protocol.h"),
            ("unstable/relative-pointer/relative-pointer-unstable-v1.xml","rel","relative-pointer-client.h")]:
        sp.run(["wayland-scanner","client-header",proto/xml,root/hdr],check=True)
        sp.run(["wayland-scanner","private-code",proto/xml,root/(stem+".c")],check=True)
    sp.run(["cc","-DRIFT_QA_CLIPBOARD","-std=c11",qa/"pointer/probe.c",root/"xdg.c",root/"rel.c","-I",root,
            "-lwayland-client","-lxkbcommon","-o",root/"probe"],check=True)
    (root/"tray.c").write_text(TRAY)
    sp.run(["cc","-std=c11",root/"tray.c","-lsystemd","-o",root/"tray"],check=True)

    def case(nested, rich=False, restart=False):
        run=root/(("nested" if nested else "native")+("-rosewood" if rich else ""));run.mkdir(mode=0o700)
        env=dict(PATH=os.environ["PATH"],LANG="C.UTF-8",HOME=str(run),XDG_RUNTIME_DIR=str(run),
            XDG_CONFIG_HOME=str(run/"cfg"),XDG_CACHE_HOME=str(run/"cache"),
            XDG_DATA_HOME=str(run/"data"),XDG_DATA_DIRS=str(run/"empty"),RIFT_RENDERER="pixman",
            DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run/"no-bus"),
            DBUS_SESSION_BUS_ADDRESS=os.environ["DBUS_SESSION_BUS_ADDRESS"],
            RIFT_QA_DUMP=str(run/"out.png"),RIFT_EIDOS_BUS="1")
        if restart:
            env["DBUS_SESSION_BUS_ADDRESS"]="unix:path="+str(run/"restart-bus")
        if "LD_LIBRARY_PATH" in os.environ:env["LD_LIBRARY_PATH"]=os.environ["LD_LIBRARY_PATH"]
        if node:
            env.update(RIFT_QA_RENDER_NODE=node,RIFT_RENDERER="vulkan",MESA_SHADER_CACHE_DISABLE="true",
                VK_DRIVER_FILES=":".join(str(p) for p in Path("/usr/share/vulkan/icd.d").glob("radeon_icd*.json")))
        cfg=run/"cfg/rift";cfg.mkdir(parents=True)
        (cfg/"style.lua").write_text('return {open_duration_ms=0,layout_duration_ms=0,notifications={width=240,margin=8,anchor="end",background="#1133dd"},tray_menu={hover="#224466",separator="#557788"}}')
        if rich:
            shutil.copyfile(qa.parent/"themes/rosewood.lua",cfg/"style.lua")
            # A local, trusted theme basename with known pixels. No real app icon or
            # personal data is used. RGB PNG written with stdlib only.
            icons=run/"data/icons/hicolor/32x32/apps";icons.mkdir(parents=True)
            def chunk(kind,data):
                return struct.pack(">I",len(data))+kind+data+struct.pack(">I",zlib.crc32(kind+data)&0xffffffff)
            (icons/"rift-eidos-fixture.png").write_bytes(b"\x89PNG\r\n\x1a\n"+
                chunk(b"IHDR",struct.pack(">IIBBBBB",32,32,8,2,0,0,0))+
                chunk(b"IDAT",zlib.compress((b"\0"+b"\x1d\x7d\xe3"*32)*32))+chunk(b"IEND",b""))
        alt=run/"outer-cfg/rift";alt.mkdir(parents=True)
        (alt/"keys.conf").write_text("screenshot=none\n")
        (alt/"style.lua").write_text("return {open_duration_ms=0,layout_duration_ms=0}")
        ps=[];logs=[];broker=None
        def start(tag,argv,e):
            f=run/tag; logs.append(f)
            with f.open("wb") as stream:p=sp.Popen(argv,stdin=sp.PIPE,stdout=stream,stderr=stream,env=e)
            ps.append(p);return p,f
        def wait(cond):
            end=time.monotonic()+7
            while time.monotonic()<end:
                if cond():return
                if any(p.poll() is not None for p in ps):break
                time.sleep(.015)
            raise AssertionError("event not observed")
        def send(p,data):p.stdin.write(data);p.stdin.flush()
        def bus(method,*args):
            return sp.check_output(["gdbus","call","--session","--dest","org.freedesktop.Notifications","--object-path",
                "/org/freedesktop/Notifications","--method","org.freedesktop.Notifications."+method,*args],env=env,text=True,timeout=4)
        def start_broker():
            nonlocal broker
            broker=sp.Popen(["dbus-daemon","--session","--nofork","--address="+env["DBUS_SESSION_BUS_ADDRESS"],
                "--print-address=1"],stdout=sp.PIPE,stderr=sp.DEVNULL,env=env)
            assert broker.stdout.readline().startswith(b"unix:path=")
        def stop_broker():
            nonlocal broker
            if broker is not None:
                broker.terminate();broker.wait(timeout=2);broker.stdout.close();broker=None
        def owner(name):
            try:
                reply=sp.check_output(["gdbus","call","--session","--dest","org.freedesktop.DBus",
                    "--object-path","/org/freedesktop/DBus","--method","org.freedesktop.DBus.GetNameOwner",name],
                    env=env,text=True,timeout=1,stderr=sp.DEVNULL)
                return re.search(r"'([^']+)'",reply)[1]
            except (sp.CalledProcessError,sp.TimeoutExpired):return None
        def notify(app="Fixture", icon="", summary="Eidos smoke", body="Real D-Bus toast",
                   actions="['default','Open']", hints="{}", timeout="0"):
            reply=bus("Notify",app,"0",icon,summary,body,actions,hints,timeout)
            return int(re.search(r"uint32 (\d+)",reply)[1])
        try:
            e=dict(env,RIFT_EIDOS_BUS="0",XDG_CONFIG_HOME=str(alt.parent)) if nested else env
            parent,plog=start("parent",[fixture,"--native"],e)
            sock=run/f"rift-{parent.pid}"; wait(lambda:"WAYLAND_DISPLAY="+sock.name in plog.read_text())
            if nested:
                child,clog=start("child",[rift],dict(env,WAYLAND_DISPLAY=str(sock)))
                sock=run/f"rift-{child.pid}";wait(lambda:"WAYLAND_DISPLAY="+sock.name in clog.read_text())
            p,log=start("client",[root/"probe","clip","993311"],dict(env,WAYLAND_DISPLAY=str(sock)))
            wait(lambda:"COMMIT root" in log.read_text() and "KENTER root" in log.read_text())
            dims=tuple(map(int,re.findall(r"^OUTPUT (\d+)x(\d+)$",log.read_text(),re.M)[-1]))
            w,h=dims
            def offset(x,y):
                return (x + (800-w)//2,y + 32) if nested else (x,y)
            def warp(x,y):
                x,y=offset(x,y)
                send(parent,f"warp {x/800:.7f} {y/600:.7f}\n".encode())
                time.sleep(.08)
            def click(x,y,button=272):
                warp(x,y)
                send(parent,f"button 0 {button} 1\nbutton 0 {button} 0\n".encode())
                time.sleep(.12)
            def key(code):send(parent,f"key 0 {code} 1\nkey 0 {code} 0\n".encode())
            def cmd(line):send(p,(line+"\n").encode())
            warp(w//2,h//2);wait(lambda:"ENTER root " in log.read_text())
            key(30);wait(lambda:"KEY 30 1" in log.read_text())
            cmd("text");wait(lambda:"MIME text/plain" in log.read_text())
            def snap():
                off=len(log.read_text());key(99)
                wait(lambda:"MIME image/png" in log.read_text()[off:] and "SELECTION 1" in log.read_text()[off:])
                off=len(log.read_text());cmd("dump");wait(lambda:"DUMP DONE" in log.read_text()[off:])
                ww,hh,rgb=pixels(run/"out.png")
                assert (ww,hh)==dims
                return rgb
            if restart:
                # The compositor starts with no broker at all. Keyboard/clipboard
                # above already work; start a private daemon on its configured path.
                start_broker()
                wait(lambda:owner("org.freedesktop.Notifications") and owner("org.kde.StatusNotifierWatcher"))
            tray,tlog=start("tray",[root/"tray"],env);wait(lambda:"READY" in tlog.read_text())
            time.sleep(.35)
            if rich:
                # Toasts in this phase are real notifications with an icon theme
                # lookup and raw image-data. Use unmistakable synthetic icon colors.
                regular=notify("Example messenger","rift-eidos-fixture","Build complete",
                    "The test finished successfully. All artifacts are ready to inspect.",
                    "['default','Open','details','View details']")
                raw="[byte 0x46, 0xE2, 0xA1, 0xFF, 0x46, 0xE2, 0xA1, 0xFF, 0x46, 0xE2, 0xA1, 0xFF, 0x46, 0xE2, 0xA1, 0xFF]"
                critical=notify("Example monitor","","System alert","A synthetic critical notification.",
                    "['default','Open']","{'urgency': <byte 2>, 'image-data': <(2, 2, 8, true, 8, 4, "+raw+")>}")
                time.sleep(.3);shot=snap()
                preview=os.environ.get("RIFT_QA_ROSEWOOD_PREVIEW")
                if preview and not nested:
                    shutil.copyfile(run/"out.png",preview)
                def palette(color):
                    # The probe stipples its right edge so a lone matching pixel
                    # cannot be treated as part of a card or button.
                    result=[]
                    for yy in range(49,h):
                        xs=[xx for xx in range(w) if shot[yy][xx]==color]
                        if len(xs)>6:result.extend((xx,yy) for xx in xs)
                    return result
                first,second=palette(0x402624),palette(0x2b1d1b)
                assert len(first)>1500 and len(second)>1500,(len(first),len(second))
                assert len(palette(0x1d7de3))>200,"theme icon missing"
                assert len(palette(0x46e2a1))>200,"image-data icon missing"
                bottom=max(yy for xx,yy in first);top=min(yy for xx,yy in second)
                assert top-bottom>=8,(bottom,top)
                # Transparent stack gap must preserve the window's pointer click.
                mid_x=w-12-356//2;gap_y=(bottom+top)//2
                off=len(log.read_text());click(mid_x,gap_y)
                wait(lambda:"BTN 272 1" in log.read_text()[off:])
                assert f"CLOSED {critical} " not in tlog.read_text()
                assert f"CLOSED {regular} " not in tlog.read_text()
                if not nested:
                    # Physical output replacement with identical size must recreate
                    # the toast textures/hit maps, not just keep the logical list.
                    off=len(log.read_text());life=len(plog.read_text())
                    send(parent,b"drop-output\nactive 0\nactive 1\nnew-output 800 600\n")
                    wait(lambda:"ack new-output 800 600" in plog.read_text()[life:])
                    wait(lambda:"KENTER root" in log.read_text()[off:])
                    time.sleep(.25);warp(w//2,h//2);shot=snap()
                    assert len(palette(0x402624))>1500 and len(palette(0x2b1d1b))>1500
                    assert len(palette(0x1d7de3))>200 and len(palette(0x46e2a1))>200
                # Close critical by right click; normal card slides into its place.
                click(mid_x,(min(yy for xx,yy in first)+bottom)//2,273)
                wait(lambda:f"CLOSED {critical} 2" in tlog.read_text())
                time.sleep(.28);warp(w//2,h//2);shot=snap()
                assert not palette(0x402624) and not palette(0x46e2a1)
                card=palette(0x2b1d1b)
                assert card,"remaining notification missing after removal"
                card_bottom=max(yy for xx,yy in card)
                action_pixels=[(xx,yy) for xx,yy in palette(0xffb4a9)
                               if xx>w-12-356+40 and xx<w-12-40 and 49<=yy<=card_bottom]
                assert len(action_pixels)>200,"action button background missing"
                action_y=max(yy for xx,yy in action_pixels)-6
                click(mid_x,action_y)
                wait(lambda:f"INVOKED {regular} details" in tlog.read_text() and f"CLOSED {regular} 2" in tlog.read_text())
                time.sleep(.25);warp(w//2,h//2);shot=snap()
                assert not palette(0x1d7de3) and not palette(0x2b1d1b)
                print("PASS",run.name,dims,"Rosewood urgency colors, app-icon + image-data, gap click-through, action and animated dismissal",flush=True)
                return
            before=snap()
            coords=[(x,y) for y in range(28) for x in range(w) if before[y][x]==0x17ed43]
            assert len(coords)>100,len(coords)
            x=sum(x for x,y in coords)//len(coords);y=sum(y for x,y in coords)//len(coords)
            tx,ty=x,y
            click(x,y);wait(lambda:"Activate " in tlog.read_text())
            click(x,y,273);wait(lambda:"ContextMenu " in tlog.read_text())
            warp(w//2,h//2)
            ident=notify()
            time.sleep(.15)
            toast=snap()
            coords=[(x,y) for y in range(28,h) for x in range(w) if toast[y][x]==0x1133dd]
            assert len(coords)>3000,len(coords)
            x=min(x for x,y in coords);y=min(y for x,y in coords)
            x2=max(x for x,y in coords)
            if restart:
                # Leave a persistent toast and registered SNI on the dead bus.
                ps.remove(tray);stop_broker();tray.wait(timeout=2)
                time.sleep(.45);warp(w//2,h//2);gone=snap()
                assert not any(px==0x1133dd for row in gone[28:] for px in row)
                assert not any(px==0x17ed43 for row in gone[:28] for px in row)
                off=len(log.read_text());click(x+30,y+20)
                wait(lambda:"BTN 272 1" in log.read_text()[off:])
                # Wait offline so the next connection attempts are backoff-limited.
                # A pending reconnect must not prevent ordinary input.
                def cpu_time():
                    fields=Path(f"/proc/{parent.pid}/stat").read_text().rpartition(") ")[2].split()
                    return (int(fields[11])+int(fields[12]))/os.sysconf("SC_CLK_TCK")
                before_cpu=cpu_time();time.sleep(2)
                print("Offline CPU seconds over two-second idle:",cpu_time()-before_cpu,flush=True)
                off=len(log.read_text());key(30)
                wait(lambda:"KEY 30 1" in log.read_text()[off:])
                # A competitor already holding both names must retain them.
                start_broker()
                compete,clog=start("competitor",[root/"tray","compete"],env)
                wait(lambda:"OWNER " in clog.read_text())
                unique=re.search(r"OWNER (:[^\s]+)",clog.read_text())[1]
                def registered_host():
                    names=sp.check_output(["gdbus","call","--session","--dest","org.freedesktop.DBus",
                        "--object-path","/org/freedesktop/DBus","--method","org.freedesktop.DBus.ListNames"],
                        env=env,text=True,timeout=1)
                    return f"org.kde.StatusNotifierHost-{parent.pid}-" in names
                wait(registered_host)
                assert owner("org.freedesktop.Notifications")==unique
                assert owner("org.kde.StatusNotifierWatcher")==unique
                ps.remove(compete);stop_broker();compete.wait(timeout=2)
                time.sleep(.5)
                start_broker()
                wait(lambda:owner("org.freedesktop.Notifications") and owner("org.kde.StatusNotifierWatcher"))
                tray,tlog=start("new-tray",[root/"tray","menu"],env);wait(lambda:"READY" in tlog.read_text())
                ident=notify()
                time.sleep(.3);warp(w//2,h//2);restored=snap()
                assert sum(px==0x17ed43 for row in restored[:28] for px in row)>100
                assert restored[y+2][x+2]==0x1133dd
                click(x+30,y+20)
                wait(lambda:f"INVOKED {ident} default" in tlog.read_text() and f"CLOSED {ident} 2" in tlog.read_text())
                # Disconnect again with a pending retry, then stop within normal
                # teardown bounds. The same fixture must not create another bus.
                click(tx,ty,273);wait(lambda:"LAYOUT" in tlog.read_text())
                time.sleep(.2);menu=snap()
                menu_x=max(0,min(w-240,tx-120))
                assert menu[32][menu_x+4]==0x171a21
                ps.remove(tray);stop_broker();tray.wait(timeout=2)
                time.sleep(.3);warp(w//2,h//2);gone=snap()
                assert gone[32][menu_x+4]!=0x171a21
                off=len(log.read_text());click(tx-80,50)
                wait(lambda:"BTN 272 1" in log.read_text()[off:])
                parent.terminate();assert parent.wait(timeout=2)==0
                print("PASS",run.name,"missing broker at startup, stale toast/menu pixels and click-through, competitor owner retained, recovered actions, shutdown offline",flush=True)
                return
            click(x+30,y+20)
            wait(lambda:f"INVOKED {ident} default" in tlog.read_text() and f"CLOSED {ident} 2" in tlog.read_text())
            warp(w//2,h//2);assert snap()[y+2][x+2]!=0x1133dd
            ident=notify();time.sleep(.12)
            click(x2-19,y+18)
            wait(lambda:f"CLOSED {ident} 2" in tlog.read_text())
            assert f"INVOKED {ident} " not in tlog.read_text()
            warp(w//2,h//2);assert snap()[y+2][x+2]!=0x1133dd
            # Replace the legacy SNI client by one exporting a real DBusMenu.
            tray.terminate();tray.wait(timeout=2);ps.remove(tray)
            time.sleep(.18)
            tray,tlog=start("menu",[root/"tray","menu"],env)
            wait(lambda:"READY" in tlog.read_text())
            time.sleep(.35)
            before=snap()
            coords=[(xx,yy) for yy in range(28) for xx in range(w) if before[yy][xx]==0x17ed43]
            assert len(coords)>100
            tx=sum(xx for xx,yy in coords)//len(coords);ty=sum(yy for xx,yy in coords)//len(coords)
            ident=notify()
            time.sleep(.12)
            toast=snap()
            assert toast[y+2][x+2]==0x1133dd
            click(tx,ty,273)
            wait(lambda:"LAYOUT" in tlog.read_text())
            time.sleep(.25)
            # PrintScreen is non-modal and must capture the popup without dismissing it.
            popup=snap()
            menu_x=max(0,min(w-240,tx-120))
            assert popup[32][menu_x+4]==0x171a21
            assert popup[y+2][x+2]!=0x1133dd
            assert popup[67][menu_x+100]==0x557788
            warp(menu_x+20,50);time.sleep(.12)
            hovered=snap();assert hovered[50][menu_x+220]==0x224466
            warp(menu_x+20,75);time.sleep(.12)
            unhovered=snap();assert unhovered[50][menu_x+220]==0x171a21
            assert unhovered[75][menu_x+220]!=0x224466
            key(1);time.sleep(.12)
            restored=snap()
            assert restored[y+2][x+2]==0x1133dd
            click(tx,ty,273)
            wait(lambda:tlog.read_text().count("LAYOUT")>=2)
            time.sleep(.2)
            # The second row is disabled and can never send a menu event.
            click(tx-80,75);time.sleep(.15)
            assert "MENU 102 " not in tlog.read_text()
            warp(w//2,h//2);assert snap()[y+2][x+2]==0x1133dd
            click(tx,ty,273)
            wait(lambda:tlog.read_text().count("LAYOUT")>=3)
            time.sleep(.2)
            # Menu occupies panel edge + 10px top pad + 25px first row.
            click(tx-80,50)
            wait(lambda:"MENU 101 clicked" in tlog.read_text())
            assert "ContextMenu " not in tlog.read_text()
            warp(w//2,h//2)
            restored=snap()
            assert restored[y+2][x+2]==0x1133dd
            click(x+30,y+20)
            wait(lambda:f"INVOKED {ident} default" in tlog.read_text() and f"CLOSED {ident} 2" in tlog.read_text())
            warp(w//2,h//2);assert snap()[y+2][x+2]!=0x1133dd
            print("PASS",run.name,dims,"tray pixmap / left & right actions / toast pixels / action and dismissal / DBusMenu / restored toast action",flush=True)
        except Exception:
            for log in logs:print(log.name,log.read_text(errors="replace")[-3500:])
            raise
        finally:
            for p in reversed(ps):
                if p.poll() is None:p.terminate()
                try:p.wait(timeout=2)
                except sp.TimeoutExpired:p.kill();p.wait()
            stop_broker()
    rich="--rich" in sys.argv
    restart="--restart-bus" in sys.argv
    case(False,rich,restart)
    if not node and not restart:case(True,rich) # Vulkan nested needs an external GPU-capable parent.
