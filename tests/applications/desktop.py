"""Check an overlapping GTK editor and real applications in the offline Xvfb test container."""

import itertools
import json
import os
import re
import subprocess as sp
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from time import monotonic, sleep

if not (
    Path('/.dockerenv').exists()
    and os.environ.get('PAPERPEEK_TEST_DISPLAY') == 'applications'
    and os.environ.get('DISPLAY') == ':92'
    and Path.cwd() == Path('/tmp/peek-apps')
    and __debug__
):
    sys.exit('Run inside the disposable container via run.sh')


def editor():
    import gi

    gi.require_version('Gtk', '3.0')
    from gi.repository import Gtk

    source = '--source' in sys.argv
    win = Gtk.Window(title='PeekBackground' if source else 'PeekEditor')
    win.set_default_size(1400, 900)
    provider = Gtk.CssProvider()
    provider.load_from_data(
        b'window {background: #2470d1;}' if source else b'window {background: #d14437;}'
    )
    win.get_style_context().add_provider(provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
    layout = Gtk.Fixed()
    box = Gtk.Entry()
    box.set_size_request(280, 45)
    box.connect('changed', lambda field: Path('typed').write_text(field.get_text()))
    layout.put(box, 38, 410)
    win.add(layout)
    win.maximize()
    win.show_all()
    win.present()
    box.grab_focus()
    Gtk.main()


if '--editor' in sys.argv:
    editor()
    sys.exit(0)

from PIL import ImageChops, ImageGrab, ImageStat


def run(*args):
    return sp.check_output(list(map(str, args)), text=True, timeout=8).strip()


def drive(*args):
    return run('xdotool', *args)


def window(name):
    deadline = monotonic() + 20
    while monotonic() < deadline:
        try:
            visible = drive('search', '--onlyvisible', '--name', name).splitlines()
            if visible:
                return visible[-1]
        except sp.CalledProcessError:
            pass
        sleep(0.1)
    raise RuntimeError('Cannot find test window ' + name)


def order():
    return [
        str(int(identifier, 16))
        for identifier in re.findall(
            '0x[0-9a-fA-F]+', run('xprop', '-root', '_NET_CLIENT_LIST_STACKING')
        )
    ]


def rect(w):
    desc = run('xwininfo', '-id', w)
    return tuple(
        int(re.search(k + r':\s+(-?\d+)', desc).group(1))
        for k in ('Absolute upper-left X', 'Absolute upper-left Y', 'Width', 'Height')
    )


def icons(x, y):
    # A strip below the cursor lies entirely inside the reveal, away from the curl.
    return ImageGrab.grab((x - 178, y + 15, x + 96, y + 135), xdisplay=':92').convert('RGB')


def color(x, y):
    patch = ImageGrab.grab((x - 9, y - 9, x + 9, y + 9), xdisplay=':92')
    r, g, b = [int(v) for v in ImageStat.Stat(patch).mean[:3]]
    if abs(r - 209) < 4 and abs(g - 68) < 4 and abs(b - 55) < 4:
        return 'red'
    if g > r + 55 and g > b + 55:
        return 'green'
    if b > r + 55 and b > g + 55:
        return 'blue'
    if min(r, g, b) > 190:
        return 'white'
    return str((r, g, b))


def active():
    return drive('getactivewindow'), drive('getwindowfocus', '-f')


def launch(tag, *args):
    with open(tag + '.log', 'w') as out:
        return sp.Popen(args, stdout=out, stderr=sp.STDOUT)


def stop(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(5)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait(5)


apps = {
    'xterm': (
        'PeekTerminal',
        [
            'xterm',
            '-title',
            'PeekTerminal',
            '-fa',
            'DejaVu Sans Mono',
            '-fs',
            '14',
            '-geometry',
            '90x28',
            '-e',
            'bash',
            '-c',
            r"""while true; do for b in 44 42; do printf '\033[%sm\033[2J\033[H' "$b"; date +%T; sleep .5; done; done""",
        ],
    ),
    'video': (
        'PeekVideo',
        [
            'ffplay',
            '-hide_banner',
            '-loglevel',
            'error',
            '-an',
            '-threads',
            '1',
            '-loop',
            '0',
            '-window_title',
            'PeekVideo',
            '-x',
            '960',
            '-y',
            '540',
            'sample.mp4',
        ],
    ),
    'firefox': (
        'PeekBrowser',
        [
            'firefox-esr',
            '--no-remote',
            '--profile',
            str(Path('browser').absolute()),
            Path('page.html').absolute().as_uri(),
        ],
    ),
    'files': ('PeekFiles', ['pcmanfm', '--no-desktop', str(Path('PeekFiles').absolute())]),
}

observations = {}
suite = ET.Element('testsuite', name='X11 applications', failures='0', errors='0')


def passed(name):
    ET.SubElement(suite, 'testcase', classname='X11', name=name)
    print(name, 'OK')


def observe(tag, x, y, duration, front=None):
    deadline = monotonic() + duration
    history = []
    changed = [monotonic()]
    while monotonic() < deadline:
        if front:
            assert active() == front, (front, active())
        state = color(x, y)
        if not history or state != history[-1]:
            history.append(state)
            changed.append(monotonic())
        sleep(0.12)
    print(tag, 'sample', history[:8], 'transitions', len(history) - 1)
    if tag == 'files':
        assert 'red' not in history and 'white' in history, history
    else:
        assert set(history) == {'blue', 'green'}, history
        changed.append(monotonic())
        longest = max(b - a for a, b in itertools.pairwise(changed))
        assert len(history) >= duration and longest < 2.25, (history, longest)
        if front:
            observations[tag] = {
                'seconds': duration,
                'changes': len(history) - 1,
                'maxGapSeconds': round(longest, 3),
            }


def exercise(tag):
    name, cmd = apps[tag]
    app = launch(tag, *cmd)
    try:
        source = window(name)
        drive('windowactivate', '--sync', source)
        sleep(1.5)
        x0, y0, w, h = rect(source)
        print(tag, 'source', source, x0, y0, w, h)
        x, y = x0 + int(w * 0.7), y0 + int(h * 0.66)
        # Keep hover tooltips and selection highlights out of the reference.
        drive('mousemove', 50, 50)
        sleep(0.3)
        observe(tag, x, y, 2.5 if tag != 'files' else 1.0)
        if tag == 'files':
            reference = icons(x, y)
            assert min(ImageStat.Stat(reference).stddev) > 8, 'Test area needs file icons'
        passed(tag + ' before covering')
        Path('typed').unlink(missing_ok=True)
        top = launch('editor', sys.executable, __file__, '--editor')
        try:
            doc = window('^PeekEditor$')
            drive('windowactivate', '--sync', doc)
            sleep(0.8)
            bounds = [rect(doc), rect(source)]
            print(tag, 'editor', bounds[0])
            assert bounds[0][2] >= 1900 and bounds[0][3] >= 1000
            assert color(x, y) == 'red', color(x, y)
            assert order()[-2:] == [source, doc], order()
            focus = active()
            assert focus[0] == doc
            drive('type', '--delay', 30, 'abc')
            sleep(0.2)
            assert Path('typed').read_text() == 'abc'
            drive('mousemove', x + 15, y, 'keydown', 'ctrl', 'keydown', 'alt', 'keydown', 'p')
            sleep(0.4)
            drive('click', 2, 'keyup', 'p', 'keyup', 'alt', 'keyup', 'ctrl')
            sleep(0.5)
            assert active() == focus and color(x, y) != 'red', (focus, active(), color(x, y))
            passed(tag + ' pinned with editor focus')
            drive('type', '--delay', 30, '123')
            sleep(0.2)
            assert Path('typed').read_text() == 'abc123'
            passed(tag + ' continued typing')
            secs = 1 if tag == 'files' else 30
            observe(tag, x, y, secs, focus)
            if tag == 'files':
                diff = ImageChops.difference(reference, icons(x, y))
                error = max(ImageStat.Stat(diff).mean)
                print('PCManFM mean channel difference', error)
                assert error < 5, 'File icons differ substantially after covering'
                observations[tag] = {'meanChannelDifference': round(error, 3)}
            passed(tag + (' preview' if tag == 'files' else f' {secs}s live preview'))
            drive('key', 'Escape')
            sleep(0.5)
            assert color(x, y) == 'red' and active() == focus
            assert [rect(doc), rect(source)] == bounds and order()[-2:] == [source, doc]
            passed(tag + ' restored')
        finally:
            stop(top)
    finally:
        stop(app)
    sleep(0.6)


def measure_motion():
    from motion import sample

    background = launch('source', sys.executable, __file__, '--editor', '--source')
    try:
        source = window('^PeekBackground$')
        drive('windowactivate', '--sync', source)
        sleep(0.5)
        top = launch('editor', sys.executable, __file__, '--editor')
        try:
            front = window('^PeekEditor$')
            drive('windowactivate', '--sync', front)
            sleep(0.5)
            assert order()[-2:] == [source, front]
            bounds = [rect(front), rect(source)]
            assert bounds[0] == bounds[1]
            focus = active()
            readings = []
            for i in range(3):
                readings.append(sample(bounds[0], drive))
                sleep(0.6)
                assert order()[-2:] == [source, front] and active() == focus
                assert bounds == [rect(front), rect(source)]
                passed('fold moved and restored focus and geometry, run ' + str(i + 1))
            observations['motion'] = readings
        finally:
            stop(top)
    finally:
        stop(background)


peek = launch('paperpeek', './PaperPeek/bin/paperpeek')
sleep(0.6)
assert peek.poll() is None
try:
    if os.environ.get('PAPERPEEK_MOTION_ONLY') == '1':
        measure_motion()
    else:
        for tag in ['files', 'xterm', 'video', 'firefox']:
            try:
                exercise(tag)
            except Exception:
                for log in [tag, 'editor', 'paperpeek', 'openbox', 'compositor']:
                    path = Path(log + '.log')
                    if path.exists():
                        print(log, path.read_text(errors='replace')[-600:])
                raise
finally:
    stop(peek)
suite.set('tests', str(len(suite)))
ET.ElementTree(suite).write('results.xml', encoding='utf-8', xml_declaration=True)
Path('observations.json').write_text(json.dumps(observations, indent=2))
