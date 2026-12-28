"""Measure a moving fold's edge in Xvfb. No screen frames are saved."""

import ctypes as c
import itertools
import os
from pathlib import Path
from time import monotonic, sleep


class XImage(c.Structure):
    _fields_ = [
        ('width', c.c_int),
        ('height', c.c_int),
        ('xoffset', c.c_int),
        ('format', c.c_int),
        ('data', c.c_void_p),
        ('byte_order', c.c_int),
        ('bitmap_unit', c.c_int),
        ('bitmap_bit_order', c.c_int),
        ('bitmap_pad', c.c_int),
        ('depth', c.c_int),
        ('bytes_per_line', c.c_int),
        ('bits_per_pixel', c.c_int),
    ]


def bind(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype = result
    fn.argtypes = args
    return fn


class Screen:
    def __init__(self):
        assert Path('/.dockerenv').exists() and os.environ['DISPLAY'] == ':92'
        assert os.environ['PAPERPEEK_TEST_DISPLAY'] == 'applications'
        assert Path.cwd() == Path('/tmp/peek-apps') and __debug__
        x = c.CDLL('libX11.so.6')
        xt = c.CDLL('libXtst.so.6')
        handle, number, xid = c.c_void_p, c.c_int, c.c_ulong
        image = c.POINTER(XImage)
        self.d = bind(x, 'XOpenDisplay', handle, c.c_char_p)(b':92')
        assert self.d
        self.root = bind(x, 'XDefaultRootWindow', xid, handle)(self.d)
        self.motion = bind(xt, 'XTestFakeMotionEvent', number, handle, number, number, number, xid)
        self.flush = bind(x, 'XFlush', number, handle)
        self.close = bind(x, 'XCloseDisplay', number, handle)
        self.grab = bind(
            x, 'XGetImage', image, handle, xid, number, number, c.c_uint, c.c_uint, xid, number
        )
        self.destroy = bind(x, 'XDestroyImage', number, image)

    def move(self, x, y):
        assert self.motion(self.d, 0, x, y, 0)
        self.flush(self.d)

    def edge(self, row):
        # A horizontal scanline crosses the plain blue source and white curl.
        # Find the first pixel in the pale paper. A uniformly red or blue row
        # is invalid; do not count a flash or a blank frame as an update.
        image = self.grab(self.d, self.root, 0, row, 1920, 1, 0xFFFFFF, 2)
        assert image
        try:
            assert image.contents.bits_per_pixel == 32 and image.contents.byte_order == 0
            line = c.string_at(image.contents.data, 1920 * 4)
        finally:
            self.destroy(image)
        if line[:3] != bytes((209, 112, 36)) or line[-4:-1] != bytes((55, 68, 209)):
            return None
        # Red channel is < 40 on blue, >= 150 on the paper, 209 on red.
        reds = line[2::4]
        x = reds.translate(THRESHOLD).find(b'1')
        if x < 1 or line[x * 4 + 1] < 120:
            return None
        return x


THRESHOLD = bytes(48 if n < 130 else 49 for n in range(256))


def sample(front, drive):
    screen = Screen()
    x, y, w, h = front
    assert x == 0 and w == 1920 and h >= 1000
    drive('mousemove', x + 10, y + 10, 'keydown', 'ctrl', 'keydown', 'alt', 'keydown', 'p')
    sleep(0.35)
    drive('mousedown', 1)
    sleep(0.12)
    rate, seconds = 60, 6
    rows = []
    try:
        # Warm up the image allocator and the view with the same drag angle.
        for j in range(25):
            screen.move(300 + j * 4, y + 165 + round(j * 2.2))
            sleep(0.02)
        sleep(0.1)
        assert screen.edge(y + 60) is not None
        start = monotonic()
        issued = 0
        next_input = 0
        while True:
            elapsed = monotonic() - start
            if elapsed >= seconds:
                break
            # Use a higher observation rate so an early and a late render
            # within the same input interval can both be observed.
            current_slot = int(elapsed * rate)
            if current_slot >= next_input:
                px = 400 + min(current_slot, rate * seconds - current_slot) * 6
                screen.move(px, y + round(px * 0.55))
                issued += 1
                next_input = current_slot + 1
            edge = screen.edge(y + 60)
            rows.append((elapsed, edge))
            until_move = start + next_input / rate - monotonic()
            if until_move > 0:
                sleep(min(0.003, until_move))
        elapsed = monotonic() - start
    finally:
        drive('mouseup', 1, 'keyup', 'p', 'keyup', 'alt', 'keyup', 'ctrl')
        screen.close(screen.d)
    valid = [(i, edge) for i, edge in rows if edge is not None]
    assert valid and max(e for i, e in valid) - min(e for i, e in valid) > 500
    changes = sum(e != prev for (_, prev), (_, e) in itertools.pairwise(valid))
    result = {
        'duration': seconds,
        'targetRate': rate,
        'elapsed': round(elapsed, 4),
        'sent': issued,
        'missed': rate * seconds - issued,
        'samples': len(rows),
        'unrecognized': len(rows) - len(valid),
        'changes': changes,
        'observedChangesPerSecond': round(changes / elapsed, 2),
    }
    print('Fold motion on a virtual X11 desktop', result)
    return result
