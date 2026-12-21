"""Rift wallpaper on a private 1080p headless parent, with synthetic assets only.
Usage: python3 tests/soak/wallpaper.py QA_PARENT RIFT
"""
import argparse
import ctypes
import io
import json
import os
from pathlib import Path
import statistics
import struct
import subprocess as sp
import tempfile
import time
import zlib
from PIL import Image, ImageDraw

assert __debug__
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("parent", type=Path)
parser.add_argument("rift", type=Path)
parser.add_argument("--render-node", help="use private Vulkan instead of Pixman")
parser.add_argument("--icd", type=Path, help="installed Vulkan ICD manifest for the isolated env")
args = parser.parse_args()
if args.icd and not args.render_node:
    parser.error("--icd needs --render-node")
parent, rift = args.parent.resolve(), args.rift.resolve()
q = Path(tempfile.mkdtemp(prefix="rift-wallpaper-"))
print(q, flush=True)
run = q / "run"
run.mkdir(mode=0o700)
cfg = q / "config" / "rift"
cfg.mkdir(parents=True)
env = dict(PATH="/usr/bin", LANG="C.UTF-8", HOME=str(q), XDG_RUNTIME_DIR=str(run),
           XDG_CONFIG_HOME=str(cfg.parent), XDG_CACHE_HOME=str(q / "cache"),
           XDG_DATA_HOME=str(q / "data"), XDG_DATA_DIRS=str(q / "empty"), RIFT_RENDERER="pixman",
           DBUS_SESSION_BUS_ADDRESS="unix:path="+str(run / "absent-session"),
           DBUS_SYSTEM_BUS_ADDRESS="unix:path="+str(run / "absent-system"))
if "LD_LIBRARY_PATH" in os.environ:
    env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
if args.render_node:
    env.update(RIFT_RENDERER="vulkan", RIFT_QA_RENDER_NODE=args.render_node)
    if args.icd:
        # The isolated XDG data directories can hide installed manifests.
        env["VK_DRIVER_FILES"] = str(args.icd.resolve())

size = (1920, 1080)
center = (960, 540)
band = [(160, 45, 80), (54, 100, 146), (112, 147, 168), (161, 120, 157), (52, 94, 77)]
rgb = Image.new("RGB", size)
brush = ImageDraw.Draw(rgb)
bounds = (0, 400, 800, 1120, 1520, 1920)
for i, color in enumerate(band):
    brush.rectangle((bounds[i], 0, bounds[i + 1] - 1, 1079), fill=color)
rgb.save(cfg / "crop.png")
(cfg / "widgets.lua").write_text(
    "return {{icon='wifi'}, {icon='bluetooth'}, {icon='mute'}, {icon='bell'}, "
    "{icon='keyboard', text='ru'}}\n"
)
style_base = "height=30, open_duration_ms=0, layout_duration_ms=0, panel={radius=9}"
def style(extra="", base=style_base):
    (cfg / "style.lua").write_text("return {" + base + "," + extra + "}\n")

style()
ps = []
def start(name, cmd, e):
    with (q / (name + ".log")).open("wb") as target:
        p = sp.Popen(cmd, stdin=sp.PIPE, stdout=target, stderr=target, env=e)
    ps.append(p)
    return p

def stop(p):
    if p.poll() is None:
        p.terminate()
        try:
            p.wait(2)
        except sp.TimeoutExpired:
            p.kill()
            p.wait(2)
    ps.remove(p)

def log(name):
    return (q / (name + ".log")).read_text(errors="replace")

def wait(check, why):
    end = time.monotonic() + 8
    while time.monotonic() < end:
        assert all(p.poll() is None for p in ps), why+" / a process exited"
        if check():
            return
        time.sleep(.035)
    raise RuntimeError(why)

def send(p, data):
    p.stdin.write(data)
    p.stdin.flush()

def chord():
    send(host, bytes([125 | 128, 19 | 128, 19, 125]))  # Mod+R

def capture():
    data = sp.check_output(["grim", "-o", "HEADLESS-1", "-t", "ppm", "-"], env=outer, timeout=3)
    return Image.open(io.BytesIO(data)).convert("RGB")

def samples(*points):
    shot = capture()
    return tuple(shot.getpixel(point) for point in points)

def memory(pid):
    fields = ("Rss", "Pss", "Private_Dirty", "Private_Clean")
    vectors = []
    for _ in range(5):
        row = dict((line.split(":")[0], line.split()[1]) for line in
                   Path(f"/proc/{pid}/smaps_rollup").read_text().splitlines() if ":" in line)
        vectors.append({key: int(row[key]) for key in fields})
        time.sleep(.05)
    return {key: statistics.median(v[key] for v in vectors) for key in fields}

def wrapper_buffers():
    return sum(line.startswith("B ") for line in log("parent").splitlines())

def read_count(name):
    n = 0
    while True:
        try:
            data = os.read(watch, 64 * 1024)
        except BlockingIOError:
            return n
        i = 0
        while i < len(data):
            _, _, _, length = struct.unpack_from("iIII", data, i)
            i += 16
            n += data[i:i+length].rstrip(b"\0") == name.encode()
            i += length

libc = ctypes.CDLL(None, use_errno=True)
watch = libc.inotify_init1(os.O_CLOEXEC | os.O_NONBLOCK)
assert watch >= 0
assert libc.inotify_add_watch(watch, os.fsencode(cfg), 0x20) >= 0  # IN_OPEN only
try:
    host = start("parent", [parent, "1920x1080"], env)
    wait(lambda: (run / "qa-outer").is_socket(), "private parent socket")
    outer = dict(env, WAYLAND_DISPLAY=str(run / "qa-outer"))
    wm = start("rift", [rift], outer)
    wait(lambda: "1920x1080" in log("parent") and "MAPPED" in log("parent"), "1080p wrapper")
    panel_bg = (23, 26, 33)
    wait(lambda: samples(center, (40, 0)) == ((0, 0, 0), panel_bg), "unchanged black default and panel")
    before = memory(wm.pid)

    style("wallpaper={path='crop.png'}")
    chord()
    wait(lambda: samples((40, 300), center, (1880, 800), (40, 0)) ==
         (band[0], band[2], band[4], panel_bg), "full-size opaque wallpaper with unchanged panel")
    assert read_count("crop.png") == 1
    loaded = memory(wm.pid)

    # The different panel pixels prove Mod+R really applied on every attempt.
    # The same checked PNG must never be opened just to recolor the rest of the theme.
    for i, bg in enumerate(("573653", "214755", "503229", "171a21")):
        style("wallpaper={path='crop.png'},background='#" + bg + "'")
        chord()
        wait(lambda: samples(center, (40, 0)) == (band[2], tuple(bytes.fromhex(bg))),
             f"unchanged wallpaper with panel reload {i}")
        assert read_count("crop.png") == 0, "unchanged PNG reopened"

    send(host, struct.pack("<BHH", 255, 860, 950))
    wait(lambda: any(line.startswith("B ") and line.endswith("860x950") for line in log("parent").splitlines()),
         "real nested 860x950 configure")
    wait(lambda: samples((25, 300), (430, 250), (835, 800), (900, 400)) ==
         (band[1], band[2], band[3], (0, 0, 0)), "centered cover cuts sides, not stretches")
    capture().crop((0, 0, 860, 950)).save(q / "wallpaper-cover-860x950.png")
    assert read_count("crop.png") == 0, "resize must not reread wallpaper"
    send(host, struct.pack("<BHH", 255, *size))
    wait(lambda: samples((40, 300), (1880, 800)) == (band[0], band[4]), "landscape cover restored")
    time.sleep(.35)
    frames = wrapper_buffers()
    time.sleep(2.0)
    assert wrapper_buffers() == frames and read_count("crop.png") == 0, "idle wallpaper must not schedule frames or reread"

    # Replace the same file atomically and deliberately corrupt a later reload.
    changed = (36, 110, 93)
    Image.new("RGB", size, changed).save(cfg / "new.png")
    (cfg / "new.png").replace(cfg / "crop.png")
    assert capture().getpixel(center) == band[2], "no implicit wallpaper watch"
    chord()
    wait(lambda: capture().getpixel(center) == changed, "same path reload updates the texture")
    assert read_count("crop.png") == 1
    # Keep a valid PNG signature, IHDR and chunk CRCs. The decoder must reach
    # the invalid IDAT stream, rather than only testing the pre-decode check.
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    header = (cfg / "crop.png").read_bytes()[:33]
    read_count("crop.png")  # The fixture read also generates IN_OPEN.
    (cfg / "bad.png").write_bytes(header + chunk(b"IDAT", b"not a zlib stream") + chunk(b"IEND", b""))
    (cfg / "bad.png").replace(cfg / "crop.png")
    style("wallpaper={path='crop.png'}", "height=70, foreground='#ff0000'")
    def fds():
        out = set()
        for entry in Path(f"/proc/{wm.pid}/fd").iterdir():
            try:
                out.add((entry.name, os.readlink(entry)))
            except FileNotFoundError:
                pass
        return out
    initial_fds = fds()
    rejects = log("rift").count("theme unchanged: wallpaper:")
    for i in range(32):
        chord()
        wait(lambda: log("rift").count("theme unchanged: wallpaper:") == rejects + i + 1,
             f"reject corrupt file {i}")
        assert read_count("crop.png") == 1, "same corrupt inode must be checked each time"
        assert fds() == initial_fds, "a failed reload changed the open FD set"
    assert samples(center, (40, 0), (40, 55)) == (changed, panel_bg, changed), "no partial theme applied"

    # A configured solid is independent of panel color and shows through alpha.
    solid = (20, 40, 60)
    rgba = Image.new("RGBA", size, (0, 0, 0, 0))
    ImageDraw.Draw(rgba).rectangle((800, 400, 1120, 680), fill=(220, 100, 0, 128))
    rgba.save(cfg / "alpha.png")
    read_count("alpha.png")  # The fixture write also generates IN_OPEN.
    style("wallpaper={path='alpha.png',color='#14283c'}")
    chord()
    wait(lambda: samples((40, 300), (40, 0)) == (solid, panel_bg), "alpha reveals solid fill")
    assert all(abs(a - b) <= 1 for a, b in zip(capture().getpixel(center), (120, 70, 30)))
    assert read_count("alpha.png") == 1
    style("wallpaper={path='alpha.png',color='#335577'}")
    chord()
    wait(lambda: capture().getpixel((40, 300)) == (51, 85, 119), "color change invalidates alpha texture")
    assert read_count("alpha.png") == 1
    style("wallpaper={color='#14283c'}")
    chord()
    wait(lambda: capture().getpixel(center) == solid, "solid-only wallpaper")
    style()
    chord()
    wait(lambda: capture().getpixel(center) == (0, 0, 0), "remove wallpaper and restore default")

    # Actual Wayland fullscreen must still hide the panel, including blank
    # letterbox space from deliberately keeping the native client very small.
    protocols = Path(sp.check_output(["pkg-config", "--variable=pkgdatadir", "wayland-protocols"],
                                     text=True).strip())
    sources = []
    for code, xml, header in [("xdg", "stable/xdg-shell/xdg-shell.xml", "xdg-shell-client-protocol.h"),
                              ("rel", "unstable/relative-pointer/relative-pointer-unstable-v1.xml",
                               "relative-pointer-client.h")]:
        sources.append(q / (code+".c"))
        for mode, dest in [("client-header", q / header), ("private-code", sources[-1])]:
            sp.run(["wayland-scanner", mode, protocols / xml, dest], check=True)
    sp.run(["cc", "-std=c11", Path(__file__).resolve().parents[1] / "pointer" / "probe.c",
            *sources, "-I", q, "-lwayland-client", "-lxkbcommon", "-o", q / "probe"], check=True)
    sock = run / f"rift-{wm.pid}"
    client = start("client", [q / "probe", "WallpaperFixture", "ff496277", "small"],
                   dict(env, WAYLAND_DISPLAY=str(sock)))
    wait(lambda: "TOP " in log("client"), "real Wayland client")
    style("wallpaper={color='#14283c'}")
    chord()
    wait(lambda: capture().getpixel((0, 250)) == solid, "wallpaper behind the window and gutter")
    send(client, b"full\n")
    wait(lambda: samples((40, 0), (0, 250), center) == ((0, 0, 0), (0, 0, 0), (73, 98, 119)),
         "fullscreen letterbox stays black with no panel")
    send(client, b"normal\n")
    wait(lambda: samples((40, 0), (0, 250)) == (panel_bg, solid), "leave fullscreen, restore both layers")
    stop(client)

    # Real screenshot with a synthetic local wallpaper and matching glyphs.
    art = Image.new("RGB", size)
    draw = ImageDraw.Draw(art)
    for y in range(size[1]):
        t = y / size[1]
        draw.line((0, y, 1919, y), fill=(int(15+61*t), int(18+53*t), int(32+70*t)))
    draw.ellipse((1370, 192, 1542, 364), fill=(199, 186, 211))
    draw.polygon([(-100, 758), (270, 460), (457, 627), (647, 473), (1020, 755), (1410, 395),
                  (1875, 691), (2050, 470), (2050, 1080), (-100, 1080)], fill=(37, 45, 72))
    draw.polygon([(-100, 892), (216, 647), (398, 784), (560, 719), (866, 887), (1109, 605),
                  (1367, 796), (1607, 628), (2050, 995), (2050, 1080), (-100, 1080)], fill=(27, 38, 59))
    draw.polygon([(-100, 922), (330, 1000), (668, 870), (1025, 1008), (1375, 911), (2050, 990),
                  (2050, 1080), (-100, 1080)], fill=(18, 30, 43))
    art.save(cfg / "ridgeline.png")
    style("wallpaper={path='ridgeline.png'}")
    chord()
    wait(lambda: capture().getpixel((1100, 450)) == art.getpixel((1100, 450)), "synthetic wallpaper")
    shot = capture()
    shot.save(q / "wallpaper-eidos.png")
    shot.crop((1720, 0, 1920, 30)).resize((800, 120), Image.Resampling.NEAREST).save(q / "eidos-icons-detail.png")
    send(host, struct.pack("<BHH", 0, 1860, 15))
    wait(lambda: capture().getpixel((1810, 95)) != art.getpixel((1810, 95)), "status click still opens quick settings")

    # A bad startup asset falls back to the existing black default.
    stop(wm)
    wait(lambda: "GONE" in log("parent"), "old private wrapper gone")
    style("wallpaper={path='absent.png'}", "height=75")
    start("invalid-start", [rift], outer)
    wait(lambda: "theme unchanged: wallpaper:" in log("invalid-start") and
         samples((40, 0), center) == (panel_bg, (0, 0, 0)), "bad startup keeps default theme")

    stats = dict(renderer=env["RIFT_RENDERER"], without_wallpaper_KiB=before, with_1080p_wallpaper_KiB=loaded,
                 delta_KiB={key: loaded[key]-before[key] for key in before}, idle_seconds=2,
                 wrapper_buffer_commits_in_idle=0, original_file_opens_in_idle_or_resize=0)
    (q / "report.json").write_text(json.dumps(stats, indent=2)+"\n")
    print(f"PASS ({env['RIFT_RENDERER']}): 1080p PNG, two cover resizes, metadata-only unchanged reload, idle, 32 FD-stable corrupt reloads and startup fallback, "
          "transparent/solid/remove, fullscreen, status click")
    print(json.dumps(stats))
finally:
    os.close(watch)
    for proc in reversed(ps[:]):
        stop(proc)
