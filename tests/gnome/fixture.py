"""Three synthetic GTK windows for a disposable nested Wayland display."""
import os
import sys
from pathlib import Path

import gi

gi.require_version('Gtk', '3.0')
gi.require_version('Gdk', '3.0')
from gi.repository import Gdk, GLib, Gtk

if os.environ.get('PAPERPEEK_TEST_DISPLAY') != 'nested' or os.environ.get('WAYLAND_DISPLAY') != 'paperpeek':
    sys.exit('Use an isolated, nested GNOME Shell instance')

windows = []
GLib.set_prgname('paperpeek-fixture')
colors = ['#1faf65', '#2470d1', '#d14437']
provider = Gtk.CssProvider()
Gtk.StyleContext.add_provider_for_screen(Gdk.Screen.get_default(), provider, 700)


def update():
    provider.load_from_data(''.join(f'#paper{i} {{ background: {color}; }}' for i, color in enumerate(colors)).encode())


def pressed(_window, event):
    action = 'release' if event.type == Gdk.EventType.BUTTON_RELEASE else 'button'
    with open('input.txt', 'a', encoding='ascii') as file:
        file.write(f'{action} {event.button} {_window.get_title()}\n')
    return True


def typed(_window, event):
    with open('input.txt', 'a', encoding='ascii') as file:
        file.write(f'{Gdk.keyval_name(event.keyval)} {_window.get_title()}\n')
    return False


def show():
    i = len(windows)
    win = Gtk.Window(title=['Notes', 'Message', 'Document'][i])
    windows.append(win)
    win.set_name('paper' + str(i))
    win.set_default_size(810, 562)
    win.set_decorated(False)
    win.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK | Gdk.EventMask.KEY_PRESS_MASK)
    win.connect('button-press-event', pressed)
    win.connect('button-release-event', pressed)
    win.connect('key-press-event', typed)
    win.maximize()
    win.show_all()
    win.present()
    if i == 2:
        Path('ready').touch()
        return False
    return True


def check():
    if Path('change').is_file():
        Path('change').unlink()
        colors[1] = '#fcbe0a'
        update()
        windows[1].queue_draw()
    if Path('close-message').is_file():
        Path('close-message').unlink()
        windows[1].destroy()
    if Path('lower-document').is_file():
        Path('lower-document').unlink()
        windows[2].iconify()
    if Path('restore-document').is_file():
        Path('restore-document').unlink()
        windows[2].present()
    if Path('windowed').is_file():
        Path('windowed').unlink()
        windows[2].unmaximize()
    if Path('small-message').is_file():
        Path('small-message').unlink()
        windows[1].unmaximize()
        windows[1].resize(510, 290)
    if Path('large-message').is_file():
        Path('large-message').unlink()
        windows[1].maximize()
    return True


update()
GLib.timeout_add(500, show)
GLib.timeout_add(100, check)
Gtk.main()
