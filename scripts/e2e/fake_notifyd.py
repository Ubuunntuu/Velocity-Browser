#!/usr/bin/env python3
"""A stand-in desktop notification service for hidden test sessions.

Implements org.freedesktop.Notifications on the session bus, appends every
Notify / CloseNotification call to a JSON-lines file, and adds a test-only
method (com.velocity.Test.Click) that emits ActionInvoked("default") as if
the user clicked the notification. Usage: fake_notifyd.py <log file>
"""
import json
import sys

import gi
gi.require_version('Gio', '2.0')
from gi.repository import Gio, GLib  # noqa: E402

LOG = sys.argv[1]
XML = '''<node>
 <interface name="org.freedesktop.Notifications">
  <method name="Notify">
   <arg type="s" direction="in"/><arg type="u" direction="in"/>
   <arg type="s" direction="in"/><arg type="s" direction="in"/>
   <arg type="s" direction="in"/><arg type="as" direction="in"/>
   <arg type="a{sv}" direction="in"/><arg type="i" direction="in"/>
   <arg type="u" direction="out"/>
  </method>
  <method name="CloseNotification"><arg type="u" direction="in"/></method>
  <method name="GetCapabilities"><arg type="as" direction="out"/></method>
  <method name="GetServerInformation">
   <arg type="s" direction="out"/><arg type="s" direction="out"/>
   <arg type="s" direction="out"/><arg type="s" direction="out"/>
  </method>
  <signal name="ActionInvoked"><arg type="u"/><arg type="s"/></signal>
  <signal name="NotificationClosed"><arg type="u"/><arg type="u"/></signal>
 </interface>
 <interface name="com.velocity.Test">
  <method name="Click"><arg type="u" direction="in"/></method>
 </interface>
</node>'''
PATH = '/org/freedesktop/Notifications'
next_id = [0]
conn = [None]


def log(entry):
    with open(LOG, 'a') as f:
        f.write(json.dumps(entry) + '\n')


def call(connection, sender, path, iface, method, params, invocation):
    if method == 'Notify':
        app, replaces, icon, summary, body, actions, hints, timeout = params.unpack()
        nid = replaces or next_id[0] + 1
        next_id[0] = max(next_id[0], nid)
        image = hints.get('image-data')
        log({'call': 'Notify', 'id': nid, 'app': app, 'summary': summary,
             'body': body, 'actions': list(actions), 'timeout': timeout,
             'image': [image[0], image[1], image[5], len(image[6])] if image else None})
        invocation.return_value(GLib.Variant('(u)', (nid,)))
    elif method == 'CloseNotification':
        (nid,) = params.unpack()
        log({'call': 'CloseNotification', 'id': nid})
        invocation.return_value(None)
        connection.emit_signal(None, PATH, 'org.freedesktop.Notifications',
                               'NotificationClosed', GLib.Variant('(uu)', (nid, 3)))
    elif method == 'GetCapabilities':
        invocation.return_value(GLib.Variant('(as)', (['body', 'actions'],)))
    elif method == 'GetServerInformation':
        invocation.return_value(GLib.Variant('(ssss)', ('fake', 'velocity', '1', '1.2')))
    elif method == 'Click':
        (nid,) = params.unpack()
        connection.emit_signal(None, PATH, 'org.freedesktop.Notifications',
                               'ActionInvoked', GLib.Variant('(us)', (nid, 'default')))
        invocation.return_value(None)


def acquired(connection, name):
    node = Gio.DBusNodeInfo.new_for_xml(XML)
    for iface in node.interfaces:
        connection.register_object(PATH, iface, call, None, None)
    log({'call': 'ready'})


Gio.bus_own_name(Gio.BusType.SESSION, 'org.freedesktop.Notifications',
                 Gio.BusNameOwnerFlags.NONE, acquired, None, None)
GLib.MainLoop().run()
