"""Private MPRIS method recorder. Launch only on the test bus, never on a desktop bus."""
import ctypes
import os
import pathlib
import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
run = pathlib.Path(os.environ['XDG_RUNTIME_DIR'])
assert os.environ['DBUS_SESSION_BUS_ADDRESS'] == 'unix:path=' + str(run/'qa-bus')
DBusGMainLoop(set_as_default=True)
p = 'org.mpris.MediaPlayer2.Player'
class Demo(dbus.service.Object):
    playing = True
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='s', out_signature='a{sv}')
    def GetAll(self, iface):
        return {'PlaybackStatus': 'Playing' if self.playing else 'Paused',
                'CanControl': True, 'CanPlay': True, 'CanPause': True, 'CanGoNext': True,
                'CanGoPrevious': True, 'Metadata': dbus.Dictionary({'xesam:title':'Night train'},signature='sv')}
    @dbus.service.method('org.freedesktop.DBus.Properties', in_signature='ss', out_signature='v')
    def Get(self, iface, prop):
        return self.GetAll(iface)[prop]
    @dbus.service.method(p)
    def PlayPause(self):
        self.playing = not self.playing
        with (run/'actions').open('a') as f: print('PlayPause',file=f)
    @dbus.service.method(p)
    def Next(self):
        with (run/'actions').open('a') as f: print('Next',file=f)
    @dbus.service.method(p)
    def Previous(self):
        with (run/'actions').open('a') as f: print('Previous',file=f)
bus=dbus.SessionBus()
name=dbus.service.BusName('org.mpris.MediaPlayer2.eidos_qa',bus=bus)
obj=Demo(name,'/org/mpris/MediaPlayer2')
glib=ctypes.CDLL('libglib-2.0.so.0')
while True: glib.g_main_context_iteration(None,True)
