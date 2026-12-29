"""XTest on a private outer Xvfb display, driving only nested Wayland clients."""
import os
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path
from time import monotonic, sleep
from PIL import ImageGrab

if not (Path('/.dockerenv').exists() and os.environ.get('PAPERPEEK_TEST_DISPLAY') == 'nested' and
        os.environ.get('DISPLAY') == ':97' and os.environ.get('WAYLAND_DISPLAY') == 'paperpeek' and
        Path('/tmp/run-peek/paperpeek').is_socket() and __debug__):
    raise SystemExit('Run inside the disposable container via tests/gnome/run.sh')

uuid = 'paperpeek@tudouxiang.github.io'
schema = 'org.gnome.shell.extensions.paperpeek'
tests = ET.Element('testsuite', name='GNOME 48 nested Wayland', failures='0', errors='0')


def passed(name):
    print(name, 'OK', flush=True)
    ET.SubElement(tests, 'testcase', classname='Wayland', name=name)


def drive(*actions):
    subprocess.run(['xdotool', *map(str, actions)], check=True)
    sleep(.08)


def pixel(point):
    x, y = point
    return ImageGrab.grab((x, y, x+1, y+1), xdisplay=':97').getpixel((0, 0))[:3]


def check(point, expected, label, seconds=2):
    deadline = monotonic() + seconds
    while monotonic() < deadline:
        value = pixel(point)
        if all(abs(a-b) < 8 for a, b in zip(expected, value)):
            passed(label)
            return
        sleep(.06)
    raise RuntimeError(f'{label} at {point} was {value}, expected {expected}')


def hold(x, y, letter='p'):
    drive('mousemove', x, y)
    drive('keydown', 'ctrl', 'keydown', 'alt', 'keydown', letter)


def release(letter='p'):
    drive('keyup', letter, 'keyup', 'alt', 'keyup', 'ctrl')


def setting(name, value):
    subprocess.run(['gsettings', '--schemadir', os.environ['PAPERPEEK_SCHEMAS'],
                    'set', schema, name, value], check=True)
    sleep(.45)


def expect_setting(name, expected):
    end = monotonic() + 3
    while monotonic() < end:
        value = subprocess.check_output(['gsettings', '--schemadir', os.environ['PAPERPEEK_SCHEMAS'],
                                         'get', schema, name], text=True).strip()
        if value == expected:
            return
        sleep(.08)
    raise RuntimeError(f'{name} was {value}, expected {expected}')


def recorded():
    return Path('input.txt').read_text().splitlines()


def expect_clicks(count):
    clicks = [s for s in recorded() if s.startswith(('button ', 'release '))]
    assert clicks == ['button 1 Document', 'release 1 Document'] * count, clicks


red, blue, gold, green = (209, 68, 55), (36, 112, 209), (252, 190, 10), (31, 175, 101)
point = (1058, 420)
check(point, red, 'foreground')
hold(1030, 420)
check(point, blue, 'quick open')
release()
sleep(.4)
check(point, red, 'hotkey release')
hold(1030, 420)
check(point, blue, 'held before releasing one modifier')
drive('keyup', 'alt')
check(point, red, 'releasing a required modifier restores the window')
drive('keyup', 'p', 'keyup', 'ctrl')
sleep(.35)
hold(1030, 420)
check(point, blue, 'nearest edge')
check((40, 510), red, 'unmodified side')
Path('change').touch()
check(point, gold, 'live update')
check((730, 420), red, 'outside the initial curl')
drive('mousedown', 1)
drive('mousemove', 510, 420)
check((730, 420), gold, 'expand from the revealed area')
drive('mousemove', 1030, 420, 'mouseup', 1)
check((730, 420), red, 'shrink and release the mouse')
check(point, gold, 'keep the new size until shortcut release')
drive('click', 2)
release()
sleep(.4)
check(point, gold, 'pin')
drive('mousemove', 932, 420, 'mousedown', 1)
drive('mousemove', 455, 420, 'mouseup', 1)
check((730, 420), gold, 'drag the pinned paper')
expect_clicks(0)
drive('keydown', 'Shift_L', 'keyup', 'Shift_L')
sleep(.25)
check(point, gold, 'pin survives modifier changes')
drive('mousemove', 180, 405, 'click', 1)
sleep(.2)
expect_clicks(1)
check(point, gold, 'unfolded area remains interactive')
drive('mousemove', 1030, 420)
drive('key', 'a')
assert 'a Document' in recorded(), 'lost original keyboard focus'
passed('typed in the original document')
drive('click', 5)
check(point, green, 'third layer')
drive('click', 4)
check(point, gold, 'previous layer')
drive('key', 'Escape')
check(point, red, 'escape')
sleep(.3)
Path('small-message').touch()
sleep(.65)
# A fully obscured Wayland client can defer its resize until first shown.
# Reopen after that configure event so all three frames are stable.
hold(620, 393)
sleep(.3)
release()
sleep(.4)
hold(620, 393)
sleep(.25)
drive('mousedown', 1)
drive('mousemove', 620, 790)
drive('mouseup', 1)
sleep(.4)
# Mutter chooses where the small client is placed. At full extension the
# middle window and the layer beneath it must both contribute pixels.
preview = ImageGrab.grab((0, 0, 1280, 840), xdisplay=':97')
grid = [(x, y) for x in range(40, 1240, 20) for y in range(75, 705, 20)]
middle = [p for p in grid if preview.getpixel(p)[:3] == gold]
deeper = [p for p in grid if preview.getpixel(p)[:3] == green]
assert middle and deeper, (len(middle), len(deeper), sorted(preview.getcolors(1000000), reverse=True)[:8])
passed('simultaneous windows in the reveal')
probe = middle[len(middle) // 2]
drive('mousemove', 610, 380, 'click', 5)
check(probe, green, 'peel the small window')
drive('click', 4)
check(probe, gold, 'restore the small window')
release()
sleep(.35)
check(probe, red, 'dismiss the whole stack')
expect_clicks(1)
Path('large-message').touch()
sleep(.65)
hold(1030, 420)
sleep(.3)
release()
sleep(.4)
hold(1030, 420)
check(point, gold, 'show again')
drive('click', 1)
release()
check(point, red, 'single click')
sleep(.3)
expect_clicks(1)
hold(1030, 420)
check(point, gold, 'open before long click')
drive('click', 2)
release()
drive('mousedown', 1)
sleep(.5)
check(point, red, 'preview closed while button is still down')
expect_clicks(1)
drive('mouseup', 1)
check(point, red, 'long press and release')
expect_clicks(1)
drive('click', 1)
expect_clicks(2)
passed('long press absorbed and normal click delivered exactly once')
sleep(.35)
hold(1030, 420)
check(point, gold, 'open before held middle button')
drive('mousedown', 2)
release()
drive('mousemove', 180, 405, 'mouseup', 2)
check(point, gold, 'middle release outside the pinned fold')
drive('key', 'Escape')
check(point, red, 'pinned fold dismissed after held middle button')
expect_clicks(2)
sleep(.35)
hold(10, 45)
drive('mousedown', 1)
drive('mousemove', 625, 460)
check((185, 142), gold, 'drag before shortcut release')
release()
sleep(.45)
drive('mouseup', 1)
check((185, 142), red, 'released the button after the shortcut and animation')
expect_clicks(2)
sleep(.3)
hold(1030, 420)
check(point, gold, 'open for horizontal scrolling')
sleep(.2)
drive('click', 6, 'click', 6)
release()
sleep(.55)
check(point, gold, 'one horizontal gesture pins once')
drive('key', 'b')
assert 'b Document' in recorded(), 'horizontal pin lost original keyboard focus'
passed('horizontal pin and type')
drive('mousemove', 180, 405, 'click', 7)
sleep(.4)
check(point, gold, 'horizontal scroll outside preview does not close it')
drive('mousemove', 1030, 420, 'click', 7)
check(point, red, 'new horizontal gesture dismisses the preview')
sleep(.3)
for x, y, name in [(10, 45, 'NW'), (1269, 45, 'NE'), (10, 829, 'SW'), (1269, 829, 'SE')]:
    hold(x, y)
    check((x + (20 if x < 640 else -20), y), gold, f'{name} corner open')
    drive('mousedown', 1)
    drive('mousemove', 625, 460)
    check((185 if x < 640 else 1090, 142 if y < 400 else 735), gold, f'{name} corner drag')
    drive('mouseup', 1)
    release()
    sleep(.3)
    check((x + (20 if x < 640 else -20), y), red, f'{name} corner restored')
keys = recorded()
expect_clicks(2)
assert not any(s.startswith('Escape ') for s in keys), 'Escape reached the GTK client'
passed('preview absorbed clicks and Escape')
setting('hotkey', '<Control><Alt>j')
hold(1030, 420, 'j')
check(point, gold, 'shortcut changed')
drive('keydown', 'Shift_L', 'keyup', 'Shift_L')
sleep(.35)
check(point, gold, 'unrelated modifier does not dismiss the preview')
release('j')
sleep(.35)
setting('hotkey', '<Alt>F4')
expect_setting('hotkey', "'<Control><Alt>j'")
hold(1030, 420, 'j')
check(point, gold, 'invalid shortcut preserved old binding')
release('j')
sleep(.35)
subprocess.run(['gsettings', 'set', 'org.gnome.desktop.wm.keybindings', 'toggle-maximized',
                "['<Control><Alt>k']"], check=True)
sleep(.4)
setting('hotkey', '<Control><Alt>k')
expect_setting('hotkey', "'<Control><Alt>j'")
hold(1030, 420, 'j')
check(point, gold, 'conflicting shortcut preserved old binding')
release('j')
sleep(.35)
setting('exclude', 'paperpeek-fixture,PaperPeekFixture')
hold(1030, 420, 'j')
sleep(.25)
check(point, red, 'excluded application')
release('j')
setting('exclude', '')
hold(1030, 420, 'j')
check(point, gold, 'exclusion removed')
drive('click', 2)
release('j')
sleep(.35)
Path('close-message').touch()
check(point, red, 'closing the source dismisses the fold')
sleep(.35)
hold(1030, 420, 'j')
check(point, green, 'reopened on the remaining layer')
drive('click', 2)
release('j')
Path('lower-document').touch()
check((160, 400), green, 'foreground minimized')
Path('restore-document').touch()
check(point, red, 'no residual preview after focus loss')
sleep(.35)
hold(1030, 420, 'j')
check(point, green, 'opened before disabling')
drive('click', 2)
release('j')
subprocess.run(['gnome-extensions', 'disable', uuid], check=True)
check(point, red, 'extension disable removes pinned overlay')
sleep(.35)
drive('key', 'Escape')
assert 'Escape Document' in recorded(), 'Escape was not released'
passed('Escape returned to the application')
subprocess.run(['gnome-extensions', 'enable', uuid], check=True)
sleep(.65)
hold(1030, 420, 'j')
check(point, green, 'extension re-enabled')
release('j')
sleep(.4)
Path('windowed').touch()
sleep(.65)
# Mutter chooses the restored size and location of initially maximized clients.
screen = ImageGrab.grab((0, 0, 1280, 840), xdisplay=':97')
points = [(x, y) for y in range(60, 820, 10) for x in range(20, 1260, 10)]
paper = [p for p in points if screen.getpixel(p)[:3] == red]
uncovered = [p for p in points if screen.getpixel(p)[:3] == green]
assert paper and uncovered
xs, ys = zip(*paper)
cursor = (max(xs) - 75, (min(ys) + max(ys)) // 2)
# Mutter composites its pointer into the outer Xvfb image.
center = (cursor[0] + 30, cursor[1])
check(center, red, 'ordinary window visible')
check(uncovered[0], green, 'ordinary window smaller than its source')
hold(*cursor, 'j')
check(center, green, 'ordinary window preview')
release('j')
check(center, red, 'ordinary window restored')
sleep(.4)
hold(*cursor, 'j')
check(center, green, 'ordinary window open before long right click')
drive('mousedown', 3)
release('j')
sleep(.45)
check(center, red, 'ordinary window restored with right button down')
drive('mousemove', *uncovered[len(uncovered) // 2], 'mouseup', 3)
expect_clicks(2)
drive('mousemove', *cursor, 'click', 1)
expect_clicks(3)
passed('release outside window absorbed and next click intact')
sleep(.35)
subprocess.run(['gnome-extensions', 'prefs', uuid], check=True, timeout=10)
sleep(2)
drive('key', 'Return')
sleep(.35)
drive('key', 'ctrl+alt+u')
expect_setting('hotkey', "'<Control><Alt>u'")
passed('preferences updated the shortcut')
drive('key', 'alt+F4')
sleep(.6)
hold(*cursor, 'u')
check(center, green, 'preferences shortcut effective immediately')
release('u')
check(center, red, 'restored after editing shortcut')
tests.set('tests', str(len(tests)))
ET.ElementTree(tests).write('results.xml', encoding='utf-8', xml_declaration=True)
print('Nested Wayland desktop OK')
