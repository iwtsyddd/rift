"""Nested GUI acceptance with a private bus, virtual sink graph and a mock MPRIS player.
Usage: python3 quick.py /absolute/qa-parent /absolute/rift [baseline|lua].
No system bus, host runtime or audio device. Writes evidence to one private /tmp folder.
"""
import json
import os
import pathlib
import statistics
import struct
import subprocess as sp
import sys
import tempfile
import time
from PIL import Image, ImageChops
assert __debug__
P=pathlib.Path
here=P(__file__).resolve().parent
parent, binary=map(lambda a:P(a).resolve(),sys.argv[1:3])
assert sys.argv[3:] in ([], ['baseline'], ['lua'])
baseline=sys.argv[3:]==['baseline']
lua_layout=sys.argv[3:]==['lua']
q=P(tempfile.mkdtemp(prefix='eidos-quick-smoke-')); print(q,flush=True)
run=q/'run';run.mkdir(mode=0o700);cfg=q/'cfg'/'rift';cfg.mkdir(parents=True)
env=dict(PATH='/usr/bin',LANG='C.UTF-8',HOME=str(q),XDG_RUNTIME_DIR=str(run),
         XDG_CONFIG_HOME=str(cfg.parent),XDG_DATA_HOME=str(q/'data'),XDG_DATA_DIRS=str(q/'empty'),
         XDG_CACHE_HOME=str(q/'cache'),MESA_SHADER_CACHE_DISABLE='true',LIBGL_ALWAYS_SOFTWARE='1',
         PULSE_SERVER='unix:'+str(run/'pulse'/'native'),PIPEWIRE_RUNTIME_DIR=str(run),
         DBUS_SYSTEM_BUS_ADDRESS='unix:path='+str(run/'absent-system'),
         DBUS_SESSION_BUS_ADDRESS='unix:path='+str(run/'qa-bus'))
if 'LD_LIBRARY_PATH' in os.environ: env['LD_LIBRARY_PATH']=os.environ['LD_LIBRARY_PATH']
widgets=cfg/'widgets.lua'
strip="'wifi','bluetooth',{text='12:30'}"
malformed="return {"+strip+",quick={width=900}}"
lua_custom="""return {""" + strip + """,quick={
    title='Studio deck', width=460, row_height=44, cards={
      {kind='music', title='Night radio', layout='stacked', show_icon=false,
       controls={{id='next',label='Skip'},'play_pause'}},
      {kind='audio', title='Monitor', show_value=false,
       controls={'mute','outputs',{id='increase',label='Louder'}}},
    }
}}"""
# Baseline can also be the old release. Lua mode begins with a malformed layout.
widgets.write_text(malformed if lua_layout else "return {"+strip+("" if baseline else ",quick={'audio','music'}")+"}")
(cfg/'style.lua').write_text("return {launcher={radius=12,item_radius=6,duration_ms=100},border_active='#8bc7c3'}")
procs=[]
def start(name,argv,environment=env):
    with (q/(name+'.log')).open('wb') as log:
        proc=sp.Popen(argv,stdin=sp.PIPE,stdout=log,stderr=log,env=environment)
    procs.append(proc);return proc
def wait(check,why):
    end=time.monotonic()+7
    while time.monotonic()<end:
        assert all(p.poll() is None for p in procs),why+' / process exited'
        if check():return
        time.sleep(.04)
    raise RuntimeError(why)
def call(*args,check=True):
    return sp.run(args,env=env,capture_output=True,timeout=2,check=check,text=True).stdout.strip()
def click(x,y):a.stdin.write(struct.pack('<BHH',0,x,y));a.stdin.flush()
def keys(*values):a.stdin.write(bytes(values));a.stdin.flush()
def snap(name):
    f=q/(name+'.png');sp.run(['grim','-o','HEADLESS-1',str(f)],check=True,env=desktop,timeout=3)
    with Image.open(f) as im:return im.convert('RGB')
def mem():
    v=[]
    for _ in range(5):
        d=(P('/proc')/str(r.pid)/'smaps_rollup').read_text()
        v.append(int(next(x for x in d.splitlines() if x.startswith('Pss:')).split()[1])); time.sleep(.04)
    return int(statistics.median(v))
def status(*cmd):return call('pactl',*cmd,check=False)
result={}
try:
    start('bus',['dbus-daemon','--session','--nofork','--address='+env['DBUS_SESSION_BUS_ADDRESS']])
    wait(lambda:(run/'qa-bus').is_socket(),'private bus')
    start('pulse',['pipewire','-c',str(here/'quick-pipewire.conf')])
    wait(lambda:(run/'pulse'/'native').is_socket() and 'studio' in status('list','short','sinks'),'private Pulse graph')
    assert set(line.split()[1] for line in status('list','short','sinks').splitlines())=={'studio','phones'}
    call('pactl','set-sink-volume','studio','50%');assert '50%' in status('get-sink-volume','studio')
    start('player',[sys.executable,'-I',str(here/'quick-player.py')])
    wait(lambda:call('playerctl','--list-all',check=False)=='eidos_qa','private MPRIS player')
    assert call('playerctl','metadata','xesam:title')=='Night train'
    a=start('parent',[parent]);wait(lambda:(run/'qa-outer').is_socket(),'private parent')
    desktop=dict(env,WAYLAND_DISPLAY=str(run/'qa-outer'))
    r=start('rift',[binary],desktop);wait(lambda:'MAPPED' in (q/'parent.log').read_text(),'private Rift map')
    time.sleep(.65);idle=snap('closed');result['closed_pss_kib']=mem()
    if lua_layout:
        def changed(before,after,region):
            return bool(ImageChops.difference(before.crop(region),after.crop(region)).getbbox())
        widened=(810,36,870,270) # outside the built-in panel; inside the Lua-width panel
        normal=(872,36,1272,250)
        click(1260,14);time.sleep(.85)
        native=snap('invalid-start-native')
        assert changed(idle,native,normal) and not changed(idle,native,widened)
        widgets.write_text(lua_custom)
        keys(125|128,19|128,19,125);time.sleep(.85)
        opened=snap('lua-layout')
        assert changed(idle,opened,widened), 'Lua width / stacked layout did not reach nested Rift'
        result['open_pss_kib']=mem()

        click(870,138) # the reordered, renamed first control on the stacked music row
        wait(lambda:(run/'actions').is_file() and (run/'actions').read_text()=='Next\n','Lua Skip control')
        time.sleep(.25);click(951,138)
        wait(lambda:(run/'actions').read_text()=='Next\nPlayPause\n','Lua Play/Pause control')
        time.sleep(.25);click(1160,138) # old inline previous position is now empty
        time.sleep(.15);assert (run/'actions').read_text()=='Next\nPlayPause\n'
        click(1212,175);wait(lambda:'55%' in status('get-sink-volume','studio'),'Lua Louder control')
        time.sleep(.25);click(1128,175);wait(lambda:status('get-sink-mute','studio')=='Mute: yes','Lua Mute control')
        time.sleep(.25);click(1173,175);time.sleep(.15);snap('lua-output-chooser')
        click(1020,150);time.sleep(.35)
        assert 'phones' in call('pw-metadata','-n','default','0','default.configured.audio.sink')
        result['private_audio_and_mpris']=True

        widgets.write_text("return {"+strip+",quick={cards={{kind='audio',controls={'next'}}}}}")
        keys(125|128,19|128,19,125);time.sleep(.85)
        fallback=snap('malformed-reload-native')
        assert changed(idle,fallback,normal) and not changed(idle,fallback,widened)
        widgets.write_text(lua_custom)
        keys(125|128,19|128,19,125);time.sleep(.85)
        assert changed(idle,snap('repaired-reload-lua'),widened)
        widgets.unlink()
        keys(125|128,19|128,19,125);time.sleep(.85)
        missing=snap('missing-config-native')
        assert changed(idle,missing,normal) and not changed(idle,missing,widened)
        click(400,350);time.sleep(.2)
        assert not changed(idle,snap('dismissed'),normal)
        result['invalid_start_reload_repair_and_missing']=True
        result['after_close_pss_kib']=mem()
    if not baseline and not lua_layout:
        click(1260,14);time.sleep(.9)
        opened=snap('quick-settings')
        region=(870,36,1272,250)
        assert ImageChops.difference(idle.crop(region),opened.crop(region)).getbbox(),'status click did not open card'
        result['open_pss_kib']=mem()
        click(1158,105)
        wait(lambda:'55%' in status('get-sink-volume','studio'),'plus on private sink')
        time.sleep(.25);click(1198,105);wait(lambda:status('get-sink-mute','studio')=='Mute: yes','mute private sink')
        time.sleep(.25);click(1244,105);time.sleep(.15);snap('sound-outputs')
        click(1020,150);time.sleep(.35)
        # Without a real session manager, Pulse records the configured default; the fixture
        # deliberately does not move running streams or drive physical devices.
        assert 'phones' in call('pw-metadata','-n','default','0','default.configured.audio.sink'), 'selected output'
        for x,method in [(1160,'Previous'),(1200,'PlayPause'),(1250,'Next')]:
            click(x,154)
            wait(lambda:method in ((run/'actions').read_text() if (run/'actions').exists() else ''),'MPRIS '+method)
            time.sleep(.25)
        click(400,350);time.sleep(.2)
        assert not ImageChops.difference(idle.crop(region),snap('dismissed').crop(region)).getbbox()
        keys(125|128,31|128,31,125);time.sleep(.45)
        assert ImageChops.difference(idle.crop(region),snap('shortcut-open').crop(region)).getbbox()
        keys(15|128,15);time.sleep(.06);keys(28|128,28);time.sleep(.2)
        assert not ImageChops.difference(idle.crop(region),snap('keyboard-closed').crop(region)).getbbox()
        result['after_close_pss_kib']=mem()
        if os.environ.get('EIDOS_QA_REPEATS')=='1':
            samples=[]
            for cycle in range(12):
                click(1260,14);time.sleep(.45);click(400,350);time.sleep(.2)
                if cycle in (3,7,11):samples.append(mem())
            result['closed_after_4_8_12_cycles_kib']=samples
    result['pass']=True; print(json.dumps(result),flush=True)
finally:
    for p in reversed(procs):
        if p.poll() is None:
            p.terminate()
            try:p.wait(2)
            except sp.TimeoutExpired:p.kill();p.wait(2)
    (q/'report.json').write_text(json.dumps(result))
